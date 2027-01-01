#include "value.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace daoyu {

bool truth(const Value& value) {
    if (std::holds_alternative<std::shared_ptr<PluginHandle>>(value)) return true;
    if (std::holds_alternative<std::shared_ptr<Task>>(value) ||
        std::holds_alternative<std::shared_ptr<ThreadPool>>(value) ||
        std::holds_alternative<std::shared_ptr<const ScriptFunction>>(value)) return true;
    if (const auto* ref = std::get_if<Reference>(&value)) return !ref->target.expired();
    if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&value)) return !(*object)->fields.empty();
    if (const auto* array = std::get_if<std::shared_ptr<const Array>>(&value)) return !(*array)->elements.empty();
    if (const auto* text = std::get_if<std::string>(&value)) return !text->empty();
    if (const auto* integer = std::get_if<Integer>(&value)) return *integer != 0;
    if (const auto* real = std::get_if<double>(&value)) return *real != 0;
    if (const auto* flag = std::get_if<bool>(&value)) return *flag;
    return false;
}

std::string display(const Value& value) {
    if (std::holds_alternative<std::shared_ptr<PluginHandle>>(value)) return "插件句柄";
    if (std::holds_alternative<std::shared_ptr<Task>>(value)) return "任务";
    if (std::holds_alternative<std::shared_ptr<ThreadPool>>(value)) return "线程池";
    if (std::holds_alternative<std::shared_ptr<const ScriptFunction>>(value)) return "函数";
    if (const auto* ref = std::get_if<Reference>(&value)) {
        const auto target = ref->target.lock();
        if (!target) return "失效引用";
        std::ostringstream address;
        address << static_cast<const void*>(target.get());
        return address.str();
    }
    if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&value)) {
        std::ostringstream result;
        result << '{';
        bool first = true;
        for (const auto& [name, item] : (*object)->fields) {
            if (!first) result << ", ";
            first = false;
            result << std::quoted(name) << ": ";
            if (const auto* text = std::get_if<std::string>(&item)) result << std::quoted(*text);
            else result << display(item);
        }
        result << '}';
        return result.str();
    }
    if (const auto* array = std::get_if<std::shared_ptr<const Array>>(&value)) {
        std::ostringstream result;
        result << '[';
        bool first = true;
        for (const auto& item : (*array)->elements) {
            if (!first) result << ", ";
            first = false;
            if (const auto* text = std::get_if<std::string>(&item)) result << std::quoted(*text);
            else result << display(item);
        }
        result << ']';
        return result.str();
    }
    if (const auto* text = std::get_if<std::string>(&value)) return *text;
    if (const auto* integer = std::get_if<Integer>(&value)) return integer->str();
    if (const auto* real = std::get_if<double>(&value)) {
        if (std::isnan(*real)) return "nan";
        if (std::isinf(*real)) return *real < 0 ? "-inf" : "inf";
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), *real, std::chars_format::general);
        std::string text(buffer, result.ptr);
        if (text.find_first_of(".eE") == std::string::npos) text += ".0";
        return text;
    }
    if (const auto* flag = std::get_if<bool>(&value)) return *flag ? "阳" : "阴";
    return "无";
}

std::optional<Integer> parseInteger(std::string_view text) {
    const std::size_t start = !text.empty() && (text.front() == '+' || text.front() == '-') ? 1 : 0;
    if (start == text.size() || text.find_first_not_of("0123456789", start) != std::string_view::npos) {
        return std::nullopt;
    }
    // Boost interprets a leading zero as octal, but 道语 always uses decimal.
    const auto first = text.find_first_not_of('0', start);
    if (first == std::string_view::npos) return Integer(0);
    Integer value(std::string(text.substr(first)));
    if (text.front() == '-') value = -value;
    return value;
}

std::vector<std::size_t> textOffsets(std::string_view text, Position pos) {
    std::vector<std::size_t> offsets;
    for (std::size_t i = 0; i < text.size();) {
        offsets.push_back(i);
        const unsigned char lead = text[i];
        if (lead < 0x80) {
            ++i;
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) pos.fail("字符串不是有效的 UTF-8 编码");
        const std::size_t width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (width > text.size() - i) pos.fail("字符串末尾的 UTF-8 字符不完整");
        const unsigned char second = text[i + 1];
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
            (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90)) {
            pos.fail("字符串不是有效的 UTF-8 编码");
        }
        for (std::size_t j = 1; j < width; ++j) {
            if ((text[i + j] & 0xc0) != 0x80) pos.fail("字符串不是有效的 UTF-8 编码");
        }
        i += width;
    }
    offsets.push_back(text.size());
    return offsets;
}

Value number(const Node& node) {
    if (node.text.size() == 1 && node.text[0] >= '0' && node.text[0] <= '9') {
        return Integer(node.text[0] - '0');
    }
    const char* start = node.text.data();
    const char* end = start + node.text.size();
    // The lexer has already validated decimal digits. Keep the arbitrary-precision
    // parser for literals that don't fit in a machine word.
    std::uint64_t small{};
    const auto integer = std::from_chars(start, end, small);
    if (integer.ptr == end && integer.ec == std::errc{}) return Integer(small);
    if (node.text.find('.') == std::string::npos) return parseInteger(node.text).value();
    double value{};
    const auto result = std::from_chars(start, end, value);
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
    if (const auto* a = std::get_if<std::shared_ptr<const Array>>(&left);
        a && std::holds_alternative<std::shared_ptr<const Array>>(right)) {
        if (op != "==" && op != "!=") node.pos.fail("数组只支持「==」和「!=」比较");
        const auto& lhs = (*a)->elements;
        const auto& rhs = std::get<std::shared_ptr<const Array>>(right)->elements;
        const bool equal = op == "==";
        if (lhs.size() != rhs.size()) return !equal;
        for (std::size_t i = 0; i < lhs.size(); ++i) {
            if (std::get<bool>(compare(node, lhs[i], rhs[i])) != equal) return !equal;
        }
        return equal;
    }
    int order = 0;
    if (const auto* a = std::get_if<Integer>(&left); a && std::holds_alternative<Integer>(right)) {
        order = a->compare(std::get<Integer>(right));
    } else if (const auto* a = std::get_if<std::string>(&left); a && std::holds_alternative<std::string>(right)) {
        order = a->compare(std::get<std::string>(right));
    } else if ((numeric(left) || std::holds_alternative<bool>(left)) &&
               (numeric(right) || std::holds_alternative<bool>(right))) {
        const auto* a = std::get_if<double>(&left);
        const auto* b = std::get_if<double>(&right);
        if ((a && std::isnan(*a)) || (b && std::isnan(*b))) return op == "!=";
        if (a && std::isinf(*a)) {
            order = b && *a == *b ? 0 : (*a < 0 ? -1 : 1);
        } else if (b && std::isinf(*b)) {
            order = *b < 0 ? 1 : -1;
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
    if (std::holds_alternative<Integer>(left) && std::holds_alternative<Integer>(right)) {
        const auto& a = std::get<Integer>(left);
        const auto& b = std::get<Integer>(right);
        if (op == "+") return Integer(a + b);
        if (op == "-") return Integer(a - b);
        if (op == "*") return Integer(a * b);
        if (b == 0) node.pos.fail("除数不能为零");
        if (op == "%") {
            Integer remainder = a % b;
            if (remainder != 0 && (remainder < 0) != (b < 0)) remainder += b;
            return remainder;
        }
        // Integer zero has no sign, even with a negative divisor.
        if (a == 0) return 0.0;
        // Both operands are exactly representable, so division rounds only once.
        constexpr std::int64_t exact = std::int64_t{1} << 53;
        if (a >= -exact && a <= exact && b >= -exact && b <= exact) {
            return a.convert_to<double>() / b.convert_to<double>();
        }
        const double quotient = (Rational(a) / b).convert_to<double>();
        if (!std::isfinite(quotient)) node.pos.fail("除法结果超出范围");
        return quotient;
    }
    if (op == "+" && std::holds_alternative<std::shared_ptr<const Array>>(left) &&
        std::holds_alternative<std::shared_ptr<const Array>>(right)) {
        auto result = Array::create();
        const auto& first = std::get<std::shared_ptr<const Array>>(left)->elements;
        const auto& tail = std::get<std::shared_ptr<const Array>>(right)->elements;
        result->elements.reserve(first.size() + tail.size());
        result->elements.insert(result->elements.end(), first.begin(), first.end());
        result->elements.insert(result->elements.end(), tail.begin(), tail.end());
        return result;
    }
    if (op == "+" && std::holds_alternative<std::string>(left) && std::holds_alternative<std::string>(right)) {
        return std::get<std::string>(left) + std::get<std::string>(right);
    }
    if (!numeric(left) || !numeric(right)) node.pos.fail("「" + op + "」需要两个数字");
    if ((op == "/" || op == "%") && !truth(right)) node.pos.fail("除数不能为零");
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
