#include "value.hpp"

#include <optional>
#include <ostream>
#include <utility>

namespace daoyu {
namespace {

struct Binding {
    Value value;
    bool constant;
};
using Scope = std::unordered_map<std::string, Binding>;

class Interpreter {
    std::ostream& output;
    const Builtins& builtins;
    Scope globals;
    std::unordered_map<std::string, const Node*> functions;
    unsigned depth = 0;
    bool mainCalled = false;

    Value call(const Node& node, Scope& caller) {
        const auto builtin = builtins.find(node.text);
        if (builtin != builtins.end()) {
            Call call{node.pos, {}, {}};
            for (const auto& arg : node.children) {
                if (arg.kind != "选项") {
                    call.arguments.push_back(evaluate(arg, caller));
                    continue;
                }
                Option option{arg.pos, arg.text, {}};
                for (const auto& field : arg.children) {
                    option.fields.push_back({field.pos, field.text, evaluate(field.children[0], caller)});
                }
                call.options.push_back(std::move(option));
            }
            return builtin->second(call);
        }
        const auto found = functions.find(node.text);
        if (found == functions.end()) node.pos.fail("未定义函数「" + node.text + "」");
        const auto& function = *found->second;
        const auto& params = function.children[0].children;
        for (const auto& arg : node.children) {
            if (arg.kind == "选项") arg.pos.fail("自定义函数只接受位置参数");
        }
        if (params.size() != node.children.size()) {
            node.pos.fail("「" + node.text + "」需要 " + std::to_string(params.size()) + " 个参数");
        }
        if (depth >= 256) node.pos.fail("递归层数过深");
        Scope frame;
        for (std::size_t i = 0; i < params.size(); ++i) {
            frame.emplace(params[i].text, Binding{evaluate(node.children[i], caller), false});
        }
        if (node.text == "主") mainCalled = true;
        ++depth;
        const auto& body = function.children[1];
        auto result = block(body, frame);
        --depth;
        return result ? std::move(*result) : Value{};
    }

    Value evaluate(const Node& node, Scope& scope) {
        const auto& kind = node.kind;
        if (kind == "数字") return number(node);
        if (kind == "字符串") return node.text;
        if (kind == "阳" || kind == "阴") return kind == "阳";
        if (kind == "无") return {};
        if (kind == "读取") {
            const auto local = scope.find(node.text);
            if (local != scope.end()) return local->second.value;
            const auto global = globals.find(node.text);
            if (global != globals.end()) return global->second.value;
            const auto function = functions.find(node.text);
            if (function != functions.end() && function->second->children[1].kind == "表达式") {
                return call(node, scope);
            }
            node.pos.fail("未定义变量「" + node.text + "」");
        }
        if (kind == "调用") return call(node, scope);
        const auto left = evaluate(node.children[0], scope);
        if (kind == "一元") return unary(node, left);
        if (node.text == "合") return truth(left) && truth(evaluate(node.children[1], scope));
        if (node.text == "或") return truth(left) || truth(evaluate(node.children[1], scope));
        return binary(node, left, evaluate(node.children[1], scope));
    }

    void bind(const Node& node, Scope& scope) {
        const auto found = scope.find(node.text);
        if (found != scope.end() && found->second.constant) {
            node.pos.fail("常量「" + node.text + "」不能改写");
        }
        if (found == scope.end() && node.kind == "赋值") {
            node.pos.fail("请先在当前作用域用「气」声明「" + node.text + "」");
        }
        auto value = evaluate(node.children[0], scope);
        scope.insert_or_assign(node.text, Binding{std::move(value), node.kind == "炁"});
    }

    // An engaged optional also represents an explicit return of 无.
    std::optional<Value> block(const Node& body, Scope& scope) {
        if (body.kind == "表达式") return evaluate(body.children[0], scope);
        for (const auto& node : body.children) {
            const auto& args = node.children;
            if (node.kind == "敕") {
                if (builtins.count(node.text) || !functions.emplace(node.text, &node).second) {
                    node.pos.fail("函数「" + node.text + "」已定义");
                }
            } else if (node.kind == "气" || node.kind == "炁" || node.kind == "赋值") {
                bind(node, scope);
            } else if (node.kind == "显") {
                std::string line;
                for (std::size_t i = 0; i < args.size(); ++i) {
                    if (i != 0) line += ' ';
                    line += display(evaluate(args[i], scope));
                }
                output << line << '\n';
            } else if (node.kind == "令") {
                call(args[0], scope);
            } else if (node.kind == "归") {
                return evaluate(args[0], scope);
            } else if (node.kind == "判") {
                const std::size_t branch = truth(evaluate(args[0], scope)) ? 1 : 2;
                if (branch < args.size()) {
                    if (auto result = block(args[branch], scope)) return result;
                }
            } else if (node.kind == "周天") {
                while (truth(evaluate(args[0], scope))) {
                    if (auto result = block(args[1], scope)) return result;
                }
            }
        }
        return std::nullopt;
    }

public:
    Interpreter(std::ostream& output, const Builtins& builtins)
        : output(output), builtins(builtins) {}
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
    Interpreter(output, builtins).run(program);
}

} // namespace daoyu
