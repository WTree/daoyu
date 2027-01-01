#pragma once

#include "daoyu/runtime.hpp"

#include <array>
#include <cstdint>

namespace daoyu {

// A small, side-effect-free subset of the syntax tree. Unsupported expressions
// and arithmetic overflow are handled by the ordinary interpreter.
class IntegerProgram {
public:
    static constexpr std::size_t maxVariables = 8;
    using Variables = std::array<std::int64_t, maxVariables>;
    using Functions = std::unordered_map<std::string, std::unique_ptr<IntegerProgram>>;

    static std::unique_ptr<IntegerProgram> function(const Node& node, const Functions& functions);
    static std::unique_ptr<IntegerProgram> loop(const Node& node, const Functions& functions);
    static bool read(const Value& value, std::int64_t& result);

    const std::vector<std::string>& names() const { return variables; }
    std::optional<std::int64_t> run(Variables& values, unsigned depth) const;

private:
    enum class Op {
        literal, load, store, add, subtract, multiply, less, lessEqual, greater,
        greaterEqual, equal, unequal, jump, jumpIfFalse, call, result
    };
    struct Instruction {
        Op op;
        std::int64_t operand = 0;
        const IntegerProgram* callee = nullptr;
    };
    static constexpr std::size_t maxStack = 16;
    std::vector<std::string> variables;
    std::vector<Instruction> code;
    std::string name;
    bool isLoop = false;

    int variable(const std::string& key);
    bool expression(const Node& node, const Functions& functions, std::size_t stack, bool condition = false);
    bool statements(const Node& body, const Functions& functions);
};

} // namespace daoyu
