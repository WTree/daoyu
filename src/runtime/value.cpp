#include "value.hpp"

#include <charconv>
#include <cmath>

namespace daoyu {

bool truth(const Value& value) {
    if (const auto* text = std::get_if<std::string>(&value)) return !text->empty();
    if (const auto* integer = std::get_if<Integer>(&value)) return *integer != 0;
    if (const auto* real = std::get_if<double>(&value)) return *real != 0;
    if (const auto* flag = std::get_if<bool>(&value)) return *flag;
    return false;
}

std::string display(const Value& value) {
    if (const auto* text = std::get_if<std::string>(&value)) return *text;
    if (const auto* integer = std::get_if<Integer>(&value)) return integer->str();
    if (const auto* real = std::get_if<double>(&value)) {
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), *real, std::chars_format::general);
        std::string text(buffer, result.ptr);
        if (text.find_first_of(".eE") == std::string::npos) text += ".0";
        return text;
    }
    if (const auto* flag = std::get_if<bool>(&value)) return *flag ? "阳" : "阴";
    return "无";
}

Value number(const Node& node) {
    if (node.text.find('.') == std::string::npos) {
        // Strip leading zeroes so the integer constructor always reads decimal.
        const auto first = node.text.find_first_not_of('0');
        return first == std::string::npos ? Integer(0) : Integer(node.text.substr(first));
    }
    double value{};
    const char* start = node.text.data();
    const auto result = std::from_chars(start, start + node.text.size(), value);
    if (result.ec != std::errc{}) node.pos.fail("小数超出范围");
    return value;
}

namespace {

using Rational = boost::multiprecision::cpp_rational;

bool numeric(const Value& value) {
    return std::holds_alternative<Integer>(value) || std::holds_alternative<double>(value);
}

double real(const Value& value) {
    if (const auto* integer = std::get_if<Integer>(&value)) return integer->convert_to<double>();
    return std::get<double>(value);
}

Rational comparable(const Value& value) {
    if (const auto* flag = std::get_if<bool>(&value)) return Rational(*flag ? 1 : 0);
    if (const auto* integer = std::get_if<Integer>(&value)) return Rational(*integer);
    return Rational(std::get<double>(value));
}

Value compare(const Node& node, const Value& left, const Value& right) {
    const auto& op = node.text;
    int order = 0;
    if (const auto* a = std::get_if<std::string>(&left); a && std::holds_alternative<std::string>(right)) {
        order = a->compare(std::get<std::string>(right));
    } else if ((numeric(left) || std::holds_alternative<bool>(left)) &&
               (numeric(right) || std::holds_alternative<bool>(right))) {
        if (const auto* a = std::get_if<Integer>(&left); a && std::holds_alternative<Integer>(right)) {
            order = a->compare(std::get<Integer>(right));
        } else {
            order = comparable(left).compare(comparable(right));
        }
    } else {
        if (op == "==") return left == right;
        if (op == "!=") return left != right;
        node.pos.fail("无法比较「" + op + "」");
    }
    if (op == "==") return order == 0;
    if (op == "!=") return order != 0;
    if (op == "<") return order < 0;
    if (op == "<=") return order <= 0;
    if (op == ">") return order > 0;
    return order >= 0;
}

Value arithmetic(const Node& node, const Value& left, const Value& right) {
    const auto& op = node.text;
    if (op == "+" && std::holds_alternative<std::string>(left) && std::holds_alternative<std::string>(right)) {
        return std::get<std::string>(left) + std::get<std::string>(right);
    }
    if (!numeric(left) || !numeric(right)) node.pos.fail("「" + op + "」需要两个数字");
    if ((op == "/" || op == "%") && !truth(right)) node.pos.fail("除数不能为零");
    if (std::holds_alternative<Integer>(left) && std::holds_alternative<Integer>(right)) {
        const auto& a = std::get<Integer>(left);
        const auto& b = std::get<Integer>(right);
        if (op == "+") return Integer(a + b);
        if (op == "-") return Integer(a - b);
        if (op == "*") return Integer(a * b);
        if (op == "%") {
            Integer remainder = a % b;
            if (remainder != 0 && (remainder < 0) != (b < 0)) remainder += b;
            return remainder;
        }
        const double quotient = (Rational(a) / b).convert_to<double>();
        if (!std::isfinite(quotient)) node.pos.fail("除法结果超出范围");
        return quotient;
    }
    const double a = real(left);
    const double b = real(right);
    double result;
    if (op == "+") result = a + b;
    else if (op == "-") result = a - b;
    else if (op == "*") result = a * b;
    else if (op == "/") result = a / b;
    else {
        result = std::fmod(a, b);
        if (result == 0) result = std::copysign(0.0, b);
        else if (std::signbit(result) != std::signbit(b)) result += b;
    }
    if (!std::isfinite(result)) node.pos.fail("运算结果超出范围");
    return result;
}

} // namespace

Value unary(const Node& node, const Value& left) {
    const auto& op = node.text;
    if (op == "逆") return !truth(left);
    if (const auto* integer = std::get_if<Integer>(&left)) return Integer(-*integer);
    if (const auto* real = std::get_if<double>(&left)) return -*real;
    node.pos.fail("负号需要数字");
}

Value binary(const Node& node, const Value& left, const Value& right) {
    const auto& op = node.text;
    if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%") {
        return arithmetic(node, left, right);
    }
    return compare(node, left, right);
}

} // namespace daoyu
