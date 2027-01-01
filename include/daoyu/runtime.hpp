#pragma once

#include "syntax.hpp"

#include <boost/multiprecision/cpp_int.hpp>
#include <functional>
#include <iosfwd>
#include <unordered_map>
#include <variant>

namespace daoyu {

using Integer = boost::multiprecision::cpp_int;
using Value = std::variant<std::monostate, bool, Integer, double, std::string>;

std::string display(const Value& value);

struct Field {
    Position pos;
    std::string name;
    Value value;
};

struct Option {
    Position pos;
    std::string name;
    std::vector<Field> fields;
};

struct Call {
    Position pos;
    std::vector<Value> arguments;
    std::vector<Option> options;
};

using Builtin = std::function<Value(const Call&)>;
using Builtins = std::unordered_map<std::string, Builtin>;

// Each execution owns its scopes. The caller supplies the available functions.
void execute(const Node& program, std::ostream& output, const Builtins& builtins);

} // namespace daoyu
