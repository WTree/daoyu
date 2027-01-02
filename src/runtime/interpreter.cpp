#include "value.hpp"
#include "integer_program.hpp"
#include "module.hpp"
#include "tasks.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <ostream>
#include <utility>

namespace daoyu {

struct Binding {
    Value value;
    bool constant;
    bool arrayOnly = false;
};

namespace {

class Slot {
    std::optional<Binding> local;
    std::shared_ptr<Binding> shared;

public:
    explicit Slot(Binding&& value) : local(std::move(value)) {}

    Binding& get() { return local ? *local : *shared; }

    Reference reference() {
        if (local) {
            shared = std::make_shared<Binding>(std::move(*local));
            local.reset();
        }
        return Reference{shared};
    }
};

class Scope {
    // Names refer to the immutable program tree, which outlives every frame.
    using Entry = std::pair<std::string_view, std::optional<Slot>>;
    std::array<Entry, 4> entries;
    std::size_t count = 0;
    std::unordered_map<std::string, Slot> overflow;

public:
    Slot* find(const std::string& name) {
        for (std::size_t i = 0; i < count; ++i) {
            if (entries[i].first == name) return &*entries[i].second;
        }
        if (overflow.empty()) return nullptr;
        const auto found = overflow.find(name);
        return found == overflow.end() ? nullptr : &found->second;
    }

    void emplace(const std::string& name, Binding&& value) {
        if (count < entries.size()) {
            auto& entry = entries[count++];
            entry.first = name;
            entry.second.emplace(std::move(value));
        } else {
            overflow.try_emplace(name, std::move(value));
        }
    }
};
namespace fs = std::filesystem;

class Interpreter;

struct ImportedFunction {
    Interpreter* module;
    std::string name;
};

struct Session {
    std::ostream& output;
    const Builtins& builtins;
    fs::path library;
    fs::path pluginDirectory;
    // A null entry marks a module whose top-level statements are still running.
    std::unordered_map<fs::path, std::unique_ptr<Interpreter>> modules{};
    // Queued script calls may still refer to a module whose initialization failed.
    std::vector<std::unique_ptr<Interpreter>> failedModules{};
    unsigned depth = 0;
    bool commandsRestricted = false;
    Scheduler scheduler{output};
    std::shared_ptr<ThreadPool> pool{};
};

struct CommandGuard {
    bool& restricted;
    bool previous;
    CommandGuard(bool& state, bool block) : restricted(state), previous(state) {
        restricted = previous || block;
    }
    ~CommandGuard() { restricted = previous; }
};

struct DepthGuard {
    unsigned& depth;
    explicit DepthGuard(unsigned& depth) : depth(depth) { ++depth; }
    ~DepthGuard() { --depth; }
};

enum class Flow { normal, returned, stop, next };
struct Result {
    Flow flow = Flow::normal;
    Value value{};
};

class Interpreter {
    Session& session;
    fs::path directory;
    fs::path modulePath;
    std::string sourceText;
    Node source;
    Scope globals;
    std::unordered_map<std::string, const Node*> functions;
    IntegerProgram::Functions integerFunctions;
    std::unordered_map<const Node*, std::unique_ptr<IntegerProgram>> integerLoops;
    Builtins native;
    std::unordered_map<std::string, Interpreter*> modules;
    std::unordered_map<std::string, ImportedFunction> imported;
    bool mainCalled = false;
    std::shared_ptr<int> lifetime = std::make_shared<int>(0);

    Interpreter& load(const Node& request) {
        const auto path = findModule(directory, session.library, session.pluginDirectory, request);
        if (session.depth >= 256) request.pos.fail("引入层数过深");
        auto [entry, fresh] = session.modules.try_emplace(path);
        if (!fresh) {
            if (!entry->second) request.pos.fail("循环引入模块「" + request.text + "」");
            return *entry->second;
        }
        DepthGuard guard(session.depth);
        auto module = std::make_unique<Interpreter>(session, path.parent_path());
        module->modulePath = path;
        try {
            if (path.extension() == ".法") {
                std::ifstream input(path, std::ios::binary);
                if (!input) request.pos.fail("无法打开模块");
                module->sourceText.assign(std::istreambuf_iterator<char>(input), {});
                module->source = parse(module->sourceText);
                module->block(module->source, module->globals);
            } else {
                module->native = loadPlugin(path, request.pos);
            }
        } catch (const Diagnostic& error) {
            session.modules.erase(path);
            const auto message = error.render(module->sourceText);
            session.failedModules.push_back(std::move(module));
            request.pos.fail("引入模块「" + request.text + "」失败\n" + path.string() + "：" + message);
        } catch (const std::exception& error) {
            session.modules.erase(path);
            session.failedModules.push_back(std::move(module));
            request.pos.fail(path.string() + "：" + error.what());
        }
        // Nested imports may have rehashed the cache.
        auto& cached = session.modules.at(path);
        cached = std::move(module);
        return *cached;
    }

    void import(const Node& request) {
        Interpreter& module = load(request);
        const auto& parts = request.children;
        const bool selective = !parts.empty() && parts.front().kind == "函数名";
        const auto& original = selective ? parts.front() : request;
        const auto& binding = !parts.empty() && parts.back().kind == "别名" ? parts.back() : original;
        const auto& name = binding.text;
        if (!selective) {
            const auto [entry, inserted] = modules.emplace(name, &module);
            if (!inserted && entry->second != &module) binding.pos.fail("模块名「" + name + "」已占用");
            return;
        }
        if (!module.functions.count(original.text) && !module.native.count(original.text)) {
            original.pos.fail("模块「" + request.text + "」没有函数「" + original.text + "」");
        }
        const auto previous = imported.find(name);
        if (functions.count(name) || session.builtins.count(name) ||
            (previous != imported.end() &&
             (previous->second.module != &module || previous->second.name != original.text))) {
            binding.pos.fail("函数「" + name + "」已定义");
        }
        imported.emplace(name, ImportedFunction{&module, original.text});
    }

    Option evaluateOption(const Node& arg, Scope& caller) {
        Option option{arg.pos, arg.text, {}};
        for (const auto& field : arg.children) {
            if (field.kind == "字段") {
                option.fields.push_back({field.pos, field.text, evaluate(field.children[0], caller)});
            } else {
                option.value = evaluate(field, caller);
            }
        }
        return option;
    }

    Call bindArguments(const Node& node, Scope& caller, const std::vector<std::string>& names,
                       const Builtin* builtin) {
        // Validate the binding before evaluation, then evaluate once in source order.
        const auto option = std::max(names.size(), node.children.size());
        std::vector<std::size_t> slots;
        std::vector<bool> used(option);
        std::size_t count = 0;
        for (const auto& arg : node.children) {
            if (arg.kind == "选项") {
                if (!builtin) arg.pos.fail("自定义函数请用「参数名 = 值」传参");
                slots.push_back(option);
                continue;
            }
            std::size_t slot = count;
            if (arg.kind == "命名参数") {
                const std::string* label = &arg.text;
                if (builtin) {
                    const auto alias = builtin->parameterAliases.find(arg.text);
                    if (alias != builtin->parameterAliases.end()) label = &alias->second;
                }
                const auto it = std::find(names.begin(), names.end(), *label);
                if (it != names.end()) {
                    slot = static_cast<std::size_t>(it - names.begin());
                } else if (builtin && builtin->namedOptions) {
                    slots.push_back(option);
                    continue;
                } else if (builtin && names.empty() && arg.text.rfind("参数", 0) == 0) {
                    const auto ordinal = parseInteger(arg.text.substr(std::string_view("参数").size()));
                    if (!ordinal || *ordinal < 1 || *ordinal > node.children.size()) {
                        arg.pos.fail("参数序号超出范围，请从「参数1」开始");
                    }
                    slot = ordinal->convert_to<std::size_t>() - 1;
                } else {
                    arg.pos.fail("函数「" + node.text + "」没有参数「" + arg.text + "」");
                }
                if (arg.children.size() != 1 || arg.children[0].kind == "字段") {
                    arg.pos.fail("参数「" + arg.text + "」需要表达式");
                }
            }
            if (used[slot]) arg.pos.fail("参数「" + arg.text + "」重复传入");
            used[slot] = true;
            slots.push_back(slot);
            ++count;
        }
        if (!builtin && count > names.size()) {
            node.pos.fail("「" + node.text + "」需要 " + std::to_string(names.size()) +
                          " 个参数，实际传入 " + std::to_string(count) + " 个");
        }
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (!used[i] && (!builtin || i < count)) {
                node.pos.fail("函数「" + node.text + "」缺少参数「" + names[i] + "」");
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (!used[i]) node.pos.fail("函数「" + node.text + "」缺少「参数" + std::to_string(i + 1) + "」");
        }
        Call result{node.pos, std::vector<Value>(count), {}};
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            const auto& arg = node.children[i];
            if (slots[i] == option) {
                result.options.push_back(evaluateOption(arg, caller));
            } else {
                const auto& expr = arg.kind == "命名参数" ? arg.children.front() : arg;
                result.arguments[slots[i]] = evaluate(expr, caller);
            }
        }
        return result;
    }

    Value call(const Node& node, Scope& caller, bool asynchronous = false,
               std::shared_ptr<ThreadPool> pool = {}, const Value* destination = nullptr) {
        if (!pool) pool = session.pool;
        // Local function names cannot collide with built-ins or imported names.
        const auto local = functions.find(node.text);
        if (local != functions.end()) {
            return callScript(*this, *local->second, node, caller, asynchronous, std::move(pool));
        }
        Interpreter* target = this;
        std::string name = node.text;
        const auto dot = name.find('.');
        if (dot != std::string::npos) {
            const auto module = modules.find(name.substr(0, dot));
            if (module == modules.end()) node.pos.fail("未引入模块「" + name.substr(0, dot) + "」");
            target = module->second;
            name.erase(0, dot + 1);
        } else if (const auto member = imported.find(name); member != imported.end()) {
            target = member->second.module;
            name = member->second.name;
        }
        const auto& builtins = target == this ? session.builtins : target->native;
        const auto builtin = builtins.find(name);
        if (builtin != builtins.end()) {
            const auto& function = builtin->second;
            if (session.commandsRestricted && function.systemCommand) {
                node.pos.fail("HTTP 服务禁止调用「" + name + "」");
            }
            auto args = bindArguments(node, caller, function.parameters, &function);
            if (!asynchronous && destination && function.update) return function.update(args, *destination);
            if (!asynchronous) {
                CommandGuard guard(session.commandsRestricted, function.restrictCommands);
                return function(args);
            }
            if (function.worker) return session.scheduler.submitWorker(node.pos, pool, function, std::move(args));
            return session.scheduler.submit(node.pos, [this, function, args = std::move(args)] {
                CommandGuard guard(session.commandsRestricted, function.restrictCommands);
                return function(args);
            });
        }
        const auto found = target->functions.find(name);
        if (found == target->functions.end()) node.pos.fail("未定义函数「" + node.text + "」");
        return callScript(*target, *found->second, node, caller, asynchronous, std::move(pool));
    }

    Value callScript(Interpreter& target, const Node& function, const Node& node, Scope& caller,
                     bool asynchronous, std::shared_ptr<ThreadPool> pool) {
        const auto& params = function.children[0].children;
        Scope frame;
        // Positional calls can bind directly, preserving left-to-right evaluation.
        // Named and invalid calls still use the full validation path.
        if (params.size() == node.children.size() &&
            std::none_of(node.children.begin(), node.children.end(), [](const Node& arg) {
                return arg.kind == "命名参数" || arg.kind == "选项";
            })) {
            for (std::size_t i = 0; i < params.size(); ++i) {
                frame.emplace(params[i].text, Binding{evaluate(node.children[i], caller), false});
            }
        } else {
            std::vector<std::string> names;
            names.reserve(params.size());
            for (const auto& param : params) names.push_back(param.text);
            auto args = bindArguments(node, caller, names, nullptr);
            bindParameters(frame, params, std::move(args.arguments));
        }
        return invokeFunction(target, function, node, std::move(frame), asynchronous, std::move(pool));
    }

    static void bindParameters(Scope& frame, const std::vector<Node>& params, std::vector<Value> arguments) {
        for (std::size_t i = 0; i < params.size(); ++i) {
            frame.emplace(params[i].text, Binding{std::move(arguments[i]), false});
        }
    }

    Value invokeFunction(Interpreter& owner, const Node& function, const Node& node,
                         Scope&& frame, bool asynchronous, std::shared_ptr<ThreadPool> pool) {
        auto* target = &owner;
        if (function.text == "主") target->mainCalled = true;
        const bool deferred = asynchronous || function.kind == "异步函数";
        if (!deferred) return runBody(owner, function, frame, node.pos, node.text, std::move(pool), false);
        return session.scheduler.submit(node.pos,
            [this, target, &function, frame = std::move(frame), pos = node.pos,
             label = node.text, pool = std::move(pool), restricted = session.commandsRestricted]() mutable {
                CommandGuard guard(session.commandsRestricted, restricted);
                return runBody(*target, function, frame, pos, label, std::move(pool), true);
            });
    }

    Value runBody(Interpreter& target, const Node& function, Scope& frame, Position pos,
                  const std::string& label, std::shared_ptr<ThreadPool> pool, bool deferred) {
        if (session.depth >= 256) pos.fail("递归层数过深");
        if (!deferred) {
            const auto compiled = target.integerFunctions.find(function.text);
            if (compiled != target.integerFunctions.end()) {
                if (auto result = executeIntegers(*compiled->second, frame, false)) return Integer(*result);
            }
        }
        DepthGuard guard(session.depth);
        const auto previous = std::exchange(session.pool, std::move(pool));
        try {
            auto result = target.block(function.children[1], frame).value;
            if (deferred && std::holds_alternative<std::shared_ptr<Task>>(result)) {
                result = session.scheduler.wait(result, pos);
            }
            session.pool = previous;
            return result;
        } catch (const Diagnostic& error) {
            session.pool = previous;
            if (&target == this) throw;
            pos.fail("调用「" + label + "」失败\n" + target.modulePath.string() +
                     "：" + error.render(target.sourceText));
        }
    }

    std::optional<std::int64_t> executeIntegers(const IntegerProgram& program, Scope& scope, bool loop) {
        IntegerProgram::Variables values;
        std::array<Binding*, IntegerProgram::maxVariables> bindings;
        const auto& names = program.names();
        for (std::size_t i = 0; i < names.size(); ++i) {
            auto* slot = scope.find(names[i]);
            if (!slot || slot->get().constant || !IntegerProgram::read(slot->get().value, values[i])) return {};
            bindings[i] = &slot->get();
        }
        const auto result = program.run(values, session.depth);
        // On overflow, keep completed iterations and resume at the loop condition.
        if (loop) {
            for (std::size_t i = 0; i < names.size(); ++i) bindings[i]->value = Integer(values[i]);
        }
        return result;
    }

    Value readName(const Node& node, Scope& scope) {
        if (auto* binding = lookup(node.text, scope)) return binding->get().value;
        Interpreter* target = this;
        std::string name = node.text;
        if (const auto member = imported.find(name); member != imported.end()) {
            target = member->second.module;
            name = member->second.name;
        }
        const auto found = target->functions.find(name);
        if (found == target->functions.end()) node.pos.fail("未定义变量「" + node.text + "」");
        const auto* function = found->second;
        auto callback = std::make_shared<ScriptFunction>();
        callback->arity = function->children[0].children.size();
        callback->invoke = [this, target, function, node, alive = std::weak_ptr<int>(lifetime)]
                           (std::vector<Value> args) {
            if (alive.expired()) node.pos.fail("函数所属的程序已结束");
            const auto& params = function->children[0].children;
            if (args.size() != params.size()) {
                node.pos.fail("「" + node.text + "」需要 " + std::to_string(params.size()) + " 个参数");
            }
            Scope frame;
            bindParameters(frame, params, std::move(args));
            auto result = invokeFunction(*target, *function, node, std::move(frame), false, session.pool);
            if (std::holds_alternative<std::shared_ptr<Task>>(result)) {
                return session.scheduler.wait(result, node.pos);
            }
            return result;
        };
        return callback;
    }

    std::size_t indexOf(const Node& access, std::size_t size, Scope& scope, const char* type) {
        const auto& index = access.children[1];
        const auto offset = evaluate(index, scope);
        const auto* integer = std::get_if<Integer>(&offset);
        if (!integer) index.pos.fail(std::string(type) + "下标需要整数，实际值为「" + display(offset) + "」");
        const Integer normalized = *integer < 0 ? Integer(size) + *integer : *integer;
        if (normalized < 0 || normalized >= size) {
            index.pos.fail(std::string(type) + "下标越界，下标为 " + integer->str() + "，" + type + "长度为 " +
                           std::to_string(size) + "，下标从 0 开始，-1 表示最后一个元素");
        }
        return normalized.convert_to<std::size_t>();
    }

    Slot* lookup(const std::string& name, Scope& scope) {
        if (auto* local = scope.find(name)) return local;
        return &scope == &globals ? nullptr : globals.find(name);
    }

    std::shared_ptr<Binding> dereference(const Node& node, Scope& scope) {
        const auto value = evaluate(node, scope);
        const auto* reference = std::get_if<Reference>(&value);
        if (!reference) node.pos.fail("「*」需要引用，请先用「&变量名」取址");
        auto target = reference->target.lock();
        if (!target) node.pos.fail("引用已失效，原变量已离开作用域");
        return target;
    }

    Value evaluate(const Node& node, Scope& scope) {
        const std::string_view kind = node.kind;
        if (kind == "读取") return readName(node, scope);
        if (kind == "数字") return number(node);
        if (kind == "二元") {
            auto left = evaluate(node.children[0], scope);
            if (node.text == "合") return truth(left) && truth(evaluate(node.children[1], scope));
            if (node.text == "或") return truth(left) || truth(evaluate(node.children[1], scope));
            return binary(node, left, evaluate(node.children[1], scope));
        }
        if (kind == "字符串") return node.text;
        if (kind == "是" || kind == "否") return kind == "是";
        if (kind == "无") return {};
        if (kind == "数组") {
            auto array = Array::create();
            array->elements.reserve(node.children.size());
            for (const auto& element : node.children) array->elements.push_back(evaluate(element, scope));
            return array;
        }
        if (kind == "下标") {
            const auto base = evaluate(node.children[0], scope);
            if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&base)) {
                const auto key = evaluate(node.children[1], scope);
                const auto* name = std::get_if<std::string>(&key);
                if (!name) node.pos.fail("对象下标需要字符串字段名");
                for (const auto& field : (*object)->fields) {
                    if (field.first == *name) return field.second;
                }
                node.pos.fail("对象没有字段「" + *name + "」");
            }
            if (const auto* array = std::get_if<std::shared_ptr<const Array>>(&base)) {
                return (*array)->elements[indexOf(node, (*array)->elements.size(), scope, "数组")];
            }
            if (const auto* text = std::get_if<std::string>(&base)) {
                const auto offsets = textOffsets(*text, node.pos);
                const auto index = indexOf(node, offsets.size() - 1, scope, "字符串");
                return text->substr(offsets[index], offsets[index + 1] - offsets[index]);
            }
            node.pos.fail("只有数组、对象和字符串可以用下标访问，实际值为「" + display(base) + "」");
        }
        if (kind == "取址") {
            if (auto* binding = lookup(node.text, scope)) return binding->reference();
            node.pos.fail("未定义变量「" + node.text + "」");
        }
        if (kind == "解引用") return dereference(node.children[0], scope)->value;
        if (kind == "调用") return call(node, scope);
        if (kind == "衍") {
            std::shared_ptr<ThreadPool> pool;
            if (node.children.size() == 2) {
                const auto value = evaluate(node.children[0], scope);
                const auto* chosen = std::get_if<std::shared_ptr<ThreadPool>>(&value);
                if (!chosen) node.children[0].pos.fail("「衍(池)」需要线程池，例如「线程池(丝 = 4)」");
                pool = *chosen;
            }
            return call(node.children.back(), scope, true, pool);
        }
        if (kind == "待") return session.scheduler.wait(evaluate(node.children[0], scope), node.pos);
        auto left = evaluate(node.children[0], scope);
        if (kind == "比较链") {
            for (std::size_t i = 1; i < node.children.size(); ++i) {
                const auto& comparison = node.children[i];
                auto right = evaluate(comparison.children[0], scope);
                if (!std::get<bool>(binary(comparison, left, right))) return false;
                left = std::move(right);
            }
            return true;
        }
        return unary(node, left);
    }

    void assignElement(const Node& node, Scope& scope, Binding& binding) {
        const auto& access = node.children.front();
        // Evaluate both expressions against the original snapshot. A callback
        // can replace the binding or expose another reference during evaluation.
        if (access.children[0].kind != "下标") {
            auto* source = std::get_if<std::shared_ptr<const Array>>(&binding.value);
            if (!source) access.pos.fail("只有数组可以修改下标元素");
            auto snapshot = *source;
            const auto index = indexOf(access, snapshot->elements.size(), scope, "数组");
            auto value = evaluate(node.children.back(), scope);
            const auto* current = std::get_if<std::shared_ptr<const Array>>(&binding.value);
            auto output = current && *current == snapshot && snapshot.use_count() == 2
                        ? snapshot->writable() : nullptr;
            if (!output) {
                output = Array::create();
                output->elements = snapshot->elements;
            }
            output->elements[index] = std::move(value);
            binding.value = std::move(output);
            return;
        }
        std::vector<const Node*> path;
        for (auto* access = &node.children.front(); access->kind == "下标"; access = &access->children[0]) {
            path.push_back(access);
        }
        // Copy only the arrays along the updated path, leaving other bindings intact.
        auto result = binding.value;
        Value* slot = &result;
        for (auto it = path.rbegin(); it != path.rend(); ++it) {
            const auto* array = std::get_if<std::shared_ptr<const Array>>(slot);
            if (!array) (*it)->pos.fail("只有数组可以修改下标元素");
            const auto index = indexOf(**it, (*array)->elements.size(), scope, "数组");
            auto copy = Array::create();
            copy->elements = (*array)->elements;
            *slot = copy;
            slot = &copy->elements[index];
        }
        *slot = evaluate(node.children.back(), scope);
        binding.value = std::move(result);
    }

    void bind(const Node& node, Scope& scope) {
        const auto found = scope.find(node.text);
        std::shared_ptr<Binding> reference;
        auto* binding = found ? &found->get() : nullptr;
        if (node.kind == "引用赋值") reference = dereference(node.children[0], scope);
        if (node.kind == "引用下标赋值") {
            const Node* base = &node.children.front();
            while (base->kind == "下标") base = &base->children[0];
            reference = dereference(base->children[0], scope);
        }
        if (reference) binding = reference.get();
        if (binding && binding->constant) {
            node.pos.fail(node.text.empty() ? "不能通过引用改写常量" : "常量「" + node.text + "」不能改写");
        }
        if (!found && (node.kind == "赋值" || node.kind == "下标赋值")) {
            node.pos.fail("请先在当前作用域用「令」「敕」或「气」声明「" + node.text + "」");
        }
        if (node.kind == "下标赋值" || node.kind == "引用下标赋值") {
            assignElement(node, scope, *binding);
            return;
        }
        const auto& rhs = node.children.back();
        // A literal has no side effects, so s = s + "..." can reuse s's buffer.
        if (binding && (node.kind == "赋值" || node.kind == "气") &&
            rhs.kind == "二元" && rhs.text == "+" &&
            rhs.children[0].kind == "读取" && rhs.children[0].text == node.text &&
            rhs.children[1].kind == "字符串") {
            if (auto* text = std::get_if<std::string>(&binding->value)) {
                text->append(rhs.children[1].text);
                return;
            }
        }
        auto value = binding && rhs.kind == "调用"
                   ? call(rhs, scope, false, {}, &binding->value) : evaluate(rhs, scope);
        const bool arrayOnly = node.kind == "数组声明" || (binding && binding->arrayOnly);
        if (arrayOnly && !std::holds_alternative<std::shared_ptr<const Array>>(value)) {
            node.pos.fail("数组变量需要数组值，例如「[]」或「[1, 2]」");
        }
        Binding updated{std::move(value), node.kind == "炁", arrayOnly};
        if (binding) *binding = std::move(updated);
        else scope.emplace(node.text, std::move(updated));
    }

    Result block(const Node& body, Scope& scope) {
        for (const auto& node : body.children) {
            const auto& args = node.children;
            const std::string_view kind = node.kind;
            if (kind == "归") {
                return {Flow::returned, evaluate(args[0], scope)};
            } else if (kind == "赋值") {
                bind(node, scope);
            } else if (kind == "判") {
                const std::size_t branch = truth(evaluate(args[0], scope)) ? 1 : 2;
                if (branch < args.size()) {
                    auto result = block(args[branch], scope);
                    if (result.flow != Flow::normal) return result;
                }
            } else if (node.kind == "请") {
                import(node);
            } else if (node.kind == "敕" || node.kind == "异步函数") {
                if (session.builtins.count(node.text) || imported.count(node.text) ||
                    !functions.emplace(node.text, &node).second) {
                    node.pos.fail("函数「" + node.text + "」已定义");
                }
                if (auto program = IntegerProgram::function(node, integerFunctions)) {
                    integerFunctions.emplace(node.text, std::move(program));
                }
            } else if (node.kind == "气" || node.kind == "炁" ||
                       node.kind == "下标赋值" || node.kind == "引用赋值" ||
                       node.kind == "引用下标赋值" || node.kind == "数组声明") {
                bind(node, scope);
            } else if (node.kind == "显") {
                std::string line;
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (i != 0) line += ' ';
                    line += display(evaluate(args[i], scope));
                }
                session.output << line << '\n';
            } else if (node.kind == "令") {
                call(args[0], scope);
            } else if (node.kind == "衍") {
                evaluate(args[0], scope);
            } else if (node.kind == "待") {
                session.scheduler.wait(evaluate(args[0], scope), node.pos);
            } else if (node.kind == "断") {
                return {Flow::stop};
            } else if (node.kind == "续") {
                return {Flow::next};
            } else if (node.kind == "劫") {
                node.pos.fail(display(evaluate(args[0], scope)));
            } else if (node.kind == "渡") {
                try {
                    auto result = block(args[0], scope);
                    if (result.flow != Flow::normal) return result;
                } catch (const Diagnostic& error) {
                    if (!node.text.empty()) {
                        auto* existing = scope.find(node.text);
                        if (!existing) {
                            scope.emplace(node.text, Binding{std::string(error.what()), false});
                        } else {
                            if (existing->get().constant || existing->get().arrayOnly) {
                                node.pos.fail("无法将错误文本写入「" + node.text + "」");
                            }
                            existing->get().value = std::string(error.what());
                        }
                    }
                    auto result = block(args[1], scope);
                    if (result.flow != Flow::normal) return result;
                }
            } else if (node.kind == "周天") {
                auto [entry, fresh] = integerLoops.try_emplace(&node);
                if (fresh) entry->second = IntegerProgram::loop(node, integerFunctions);
                if (entry->second && executeIntegers(*entry->second, scope, true)) continue;
                while (truth(evaluate(args[0], scope))) {
                    auto result = block(args[1], scope);
                    if (result.flow == Flow::stop) break;
                    if (result.flow == Flow::returned) return result;
                }
            }
        }
        return {};
    }

public:
    Interpreter(Session& session, fs::path directory)
        : session(session), directory(std::move(directory)) {}
    void run(const Node& program) {
        block(program, globals);
        const auto entry = functions.find("主");
        if (mainCalled || entry == functions.end()) return;
        const auto& definition = *entry->second;
        if (definition.children[0].children.empty()) {
            call({"调用", definition.pos, "主"}, globals);
        }
    }
};

} // namespace

void execute(const Node& program, std::ostream& output, const Builtins& builtins) {
    execute(program, output, builtins, {});
}

void execute(const Node& program, std::ostream& output, const Builtins& builtins, const fs::path& sourcePath) {
    execute(program, output, builtins, sourcePath, {});
}

void execute(const Node& program, std::ostream& output, const Builtins& builtins,
             const fs::path& sourcePath, const fs::path& pluginDirectory) {
    const auto directory = sourcePath.empty() ? fs::current_path() : fs::absolute(sourcePath).parent_path();
    Session session{output, builtins, directory / "库", pluginDirectory};
    if (!sourcePath.empty() && fs::is_regular_file(sourcePath)) {
        session.modules.try_emplace(fs::canonical(sourcePath));
    }
    Interpreter root(session, directory);
    root.run(program);
    session.scheduler.finish();
}

} // namespace daoyu
