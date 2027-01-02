#pragma once

#include "syntax.hpp"

#include <boost/multiprecision/cpp_int.hpp>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>

namespace daoyu {

using Integer = boost::multiprecision::cpp_int;
struct Array;
struct Object;
struct PluginHandle;
struct Binding;
struct ScriptFunction;
struct Task;
class ThreadPool;
struct Reference {
    std::weak_ptr<Binding> target;
    bool operator==(const Reference& other) const {
        return !target.owner_before(other.target) && !other.target.owner_before(target);
    }
    bool operator!=(const Reference& other) const { return !(*this == other); }
};
using Value = std::variant<std::monostate, bool, Integer, double, std::string,
                           std::shared_ptr<const Array>, Reference,
                           std::shared_ptr<Task>, std::shared_ptr<ThreadPool>,
                           std::shared_ptr<const ScriptFunction>, std::shared_ptr<const Object>,
                           std::shared_ptr<PluginHandle>>;

struct Object {
    std::vector<std::pair<std::string, Value>> fields;
};

struct ScriptFunction {
    std::size_t arity;
    std::function<Value(std::vector<Value>)> invoke;
};

struct Array {
    std::vector<Value> elements;

    // Only arrays created by the interpreter have a mutable owner.
    static std::shared_ptr<Array> create() {
        auto array = std::make_shared<Array>();
        array->owner = array;
        return array;
    }

    std::shared_ptr<Array> writable() const {
        auto array = owner.lock();
        return array.get() == this ? array : nullptr;
    }

    std::weak_ptr<Array> owner{};
};

std::string display(const Value& value);
std::optional<Integer> parseInteger(std::string_view text);
std::vector<std::size_t> textOffsets(std::string_view text, Position pos);

struct Field {
    Position pos;
    std::string name;
    Value value;
};

struct Option {
    Position pos;
    std::string name;
    std::vector<Field> fields;
    std::optional<Value> value{};
};

struct Call {
    Position pos;
    std::vector<Value> arguments;
    std::vector<Option> options;
};

Value createThreadPool(const Call& call);

struct Builtin {
    std::function<Value(const Call&)> invoke;
    std::vector<std::string> parameters;
    std::unordered_map<std::string, std::string> parameterAliases;
    bool namedOptions = false;
    bool systemCommand = false;
    bool restrictCommands = false;
    // Only callbacks that can safely run without interpreter state opt in.
    std::function<Value(const Call&, std::ostream&)> worker;
    // Optional fast path for a synchronous call assigned back to a variable.
    std::function<Value(const Call&, const Value&)> update;

    Builtin() = default;
    template<class F, std::enable_if_t<std::is_invocable_r_v<Value, F, const Call&>, int> = 0>
    Builtin(F function, std::vector<std::string> names = {}, bool options = false)
        : invoke(std::move(function)), parameters(std::move(names)), namedOptions(options) {}

    Value operator()(const Call& call) const { return invoke(call); }
};
using Builtins = std::unordered_map<std::string, Builtin>;

// Each execution owns its scopes. The caller supplies the available functions.
void execute(const Node& program, std::ostream& output, const Builtins& builtins);
void execute(const Node& program, std::ostream& output, const Builtins& builtins,
             const std::filesystem::path& sourcePath);
void execute(const Node& program, std::ostream& output, const Builtins& builtins,
             const std::filesystem::path& sourcePath, const std::filesystem::path& pluginDirectory);

} // namespace daoyu
