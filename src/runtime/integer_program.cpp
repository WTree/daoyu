#include "integer_program.hpp"

#include <algorithm>
#include <charconv>
#include <limits>

namespace daoyu {

bool IntegerProgram::read(const Value& value, std::int64_t& result) {
    const auto* number = std::get_if<Integer>(&value);
    if (!number || *number < std::numeric_limits<std::int64_t>::min() ||
        *number > std::numeric_limits<std::int64_t>::max()) return false;
    result = number->convert_to<std::int64_t>();
    return true;
}

int IntegerProgram::variable(const std::string& key) {
    const auto found = std::find(variables.begin(), variables.end(), key);
    if (found != variables.end()) return static_cast<int>(found - variables.begin());
    if (!isLoop || variables.size() == maxVariables) return -1;
    variables.push_back(key);
    return static_cast<int>(variables.size() - 1);
}

bool IntegerProgram::expression(const Node& node, const Functions& functions,
                                std::size_t stack, bool condition) {
    if (stack >= maxStack) return false;
    if (node.kind == "数字") {
        std::int64_t number;
        const auto* end = node.text.data() + node.text.size();
        const auto parsed = std::from_chars(node.text.data(), end, number);
        if (parsed.ec != std::errc{} || parsed.ptr != end) return false;
        code.push_back({Op::literal, number});
        return true;
    }
    if (node.kind == "读取") {
        const int index = variable(node.text);
        if (index < 0) return false;
        code.push_back({Op::load, index});
        return true;
    }
    if (node.kind == "调用") {
        const IntegerProgram* callee = this;
        if (isLoop || node.text != name) {
            const auto found = functions.find(node.text);
            if (found == functions.end()) return false;
            callee = found->second.get();
        }
        if (node.children.size() != callee->variables.size()) return false;
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            if (!expression(node.children[i], functions, stack + i)) return false;
        }
        code.push_back({Op::call, 0, callee});
        return true;
    }
    if (node.kind != "二元") return false;
    const auto& op = node.text;
    Op instruction;
    if (op == "+") instruction = Op::add;
    else if (op == "-") instruction = Op::subtract;
    else if (op == "*") instruction = Op::multiply;
    else if (!condition) return false;
    else if (op == "<") instruction = Op::less;
    else if (op == "<=") instruction = Op::lessEqual;
    else if (op == ">") instruction = Op::greater;
    else if (op == ">=") instruction = Op::greaterEqual;
    else if (op == "==") instruction = Op::equal;
    else if (op == "!=") instruction = Op::unequal;
    else return false;
    if (!expression(node.children[0], functions, stack) ||
        !expression(node.children[1], functions, stack + 1)) return false;
    code.push_back({instruction});
    return true;
}

bool IntegerProgram::statements(const Node& body, const Functions& functions) {
    for (const auto& node : body.children) {
        if (node.kind == "归" && !isLoop) {
            if (!expression(node.children[0], functions, 0)) return false;
            code.push_back({Op::result});
        } else if (node.kind == "赋值") {
            const int index = variable(node.text);
            if (index < 0 || !expression(node.children[0], functions, 0)) return false;
            code.push_back({Op::store, index});
        } else if (node.kind == "判") {
            if (!expression(node.children[0], functions, 0, true)) return false;
            const auto branch = code.size();
            code.push_back({Op::jumpIfFalse});
            if (!statements(node.children[1], functions)) return false;
            if (node.children.size() == 3) {
                const auto skip = code.size();
                code.push_back({Op::jump});
                code[branch].operand = code.size();
                if (!statements(node.children[2], functions)) return false;
                code[skip].operand = code.size();
            } else {
                code[branch].operand = code.size();
            }
        } else return false;
    }
    return true;
}

std::unique_ptr<IntegerProgram> IntegerProgram::function(const Node& node, const Functions& functions) {
    if (node.kind != "敕" || node.children[0].children.size() > maxVariables) return {};
    auto program = std::make_unique<IntegerProgram>();
    program->name = node.text;
    for (const auto& param : node.children[0].children) program->variables.push_back(param.text);
    if (!program->statements(node.children[1], functions)) return {};
    return program;
}

std::unique_ptr<IntegerProgram> IntegerProgram::loop(const Node& node, const Functions& functions) {
    auto program = std::make_unique<IntegerProgram>();
    program->isLoop = true;
    if (!program->expression(node.children[0], functions, 0, true)) return {};
    const auto branch = program->code.size();
    program->code.push_back({Op::jumpIfFalse});
    if (!program->statements(node.children[1], functions)) return {};
    program->code.push_back({Op::jump, 0});
    program->code[branch].operand = program->code.size();
    return program;
}

std::optional<std::int64_t> IntegerProgram::run(Variables& values, unsigned depth) const {
    if (depth >= 256) return {};
    std::array<std::int64_t, maxStack> stack;
    // A failed iteration must be replayed from its original state, even if
    // several assignments preceded the overflowing operation.
    Variables working;
    if (isLoop) std::copy_n(values.begin(), variables.size(), working.begin());
    auto& locals = isLoop ? working : values;
    std::size_t top = 0, pc = 0;
    while (pc < code.size()) {
        const auto& instruction = code[pc++];
        const auto index = static_cast<std::size_t>(instruction.operand);
        switch (instruction.op) {
        case Op::literal: stack[top++] = instruction.operand; break;
        case Op::load: stack[top++] = locals[index]; break;
        case Op::store: locals[index] = stack[--top]; break;
        case Op::jump:
            if (isLoop && index == 0) std::copy_n(working.begin(), variables.size(), values.begin());
            pc = index;
            break;
        case Op::jumpIfFalse: if (!stack[--top]) pc = index; break;
        case Op::result: return stack[--top];
        case Op::call: {
            Variables args;
            const auto count = instruction.callee->variables.size();
            top -= count;
            std::copy_n(stack.begin() + top, count, args.begin());
            const auto result = instruction.callee->run(args, depth + 1);
            if (!result) return {};
            stack[top++] = *result;
            break;
        }
        default: {
            const auto b = stack[--top];
            auto& a = stack[top - 1];
            switch (instruction.op) {
            case Op::add: if (__builtin_add_overflow(a, b, &a)) return {}; break;
            case Op::subtract: if (__builtin_sub_overflow(a, b, &a)) return {}; break;
            case Op::multiply: if (__builtin_mul_overflow(a, b, &a)) return {}; break;
            case Op::less: a = a < b; break;
            case Op::lessEqual: a = a <= b; break;
            case Op::greater: a = a > b; break;
            case Op::greaterEqual: a = a >= b; break;
            case Op::equal: a = a == b; break;
            case Op::unequal: a = a != b; break;
            default: return {};
            }
        }
        }
    }
    if (isLoop) return 0;
    return {};
}

} // namespace daoyu
