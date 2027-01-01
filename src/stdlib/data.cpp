#include "data.hpp"

#include <charconv>
#include <cmath>

namespace daoyu {
namespace {

using ArrayValue = std::shared_ptr<const Array>;

const std::string& text(const Call& call, std::size_t index) {
    const auto* value = std::get_if<std::string>(&call.arguments[index]);
    if (!value) call.pos.fail("第 " + std::to_string(index + 1) + " 个参数需要是字符串");
    return *value;
}

std::string_view trim(std::string_view value) {
    constexpr std::string_view spaces = " \t\r\n\v\f";
    constexpr std::string_view wide = "　";
    while (!value.empty()) {
        if (spaces.find(value.front()) != std::string_view::npos) value.remove_prefix(1);
        else if (value.substr(0, wide.size()) == wide) value.remove_prefix(wide.size());
        else break;
    }
    while (!value.empty()) {
        if (spaces.find(value.back()) != std::string_view::npos) value.remove_suffix(1);
        else if (value.size() >= wide.size() && value.substr(value.size() - wide.size()) == wide) {
            value.remove_suffix(wide.size());
        } else break;
    }
    return value;
}

Value toInteger(const Call& call) {
    const auto& value = call.arguments[0];
    if (const auto* integer = std::get_if<Integer>(&value)) return *integer;
    if (const auto* real = std::get_if<double>(&value); real && std::isfinite(*real)) return Integer(*real);
    if (const auto* string = std::get_if<std::string>(&value)) {
        if (auto result = parseInteger(trim(*string))) return *result;
    }
    call.pos.fail("整：无法将「" + display(value) + "」转换为整数");
}

Value toReal(const Call& call) {
    const auto& value = call.arguments[0];
    if (const auto* real = std::get_if<double>(&value)) return *real;
    if (const auto* integer = std::get_if<Integer>(&value)) {
        const double result = integer->convert_to<double>();
        if (std::isfinite(result)) return result;
    }
    if (const auto* string = std::get_if<std::string>(&value)) {
        auto cleaned = trim(*string);
        if (!cleaned.empty() && cleaned.front() == '+') {
            cleaned.remove_prefix(1);
            if (!cleaned.empty() && cleaned.front() == '-') cleaned = {};
        }
        if (!cleaned.empty()) {
            double result{};
            const auto end = cleaned.data() + cleaned.size();
            const auto parsed = std::from_chars(cleaned.data(), end, result);
            if (parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(result)) return result;
        }
    }
    call.pos.fail("浮：无法将「" + display(value) + "」转换为有限浮点数");
}

Value typeName(const Call& call) {
    const auto& value = call.arguments[0];
    if (std::holds_alternative<Integer>(value)) return std::string("整数");
    if (std::holds_alternative<double>(value)) return std::string("浮点数");
    if (std::holds_alternative<std::string>(value)) return std::string("字符串");
    if (std::holds_alternative<ArrayValue>(value)) return std::string("数组");
    if (std::holds_alternative<std::shared_ptr<const Object>>(value)) return std::string("对象");
    if (std::holds_alternative<std::shared_ptr<PluginHandle>>(value)) return std::string("插件句柄");
    if (std::holds_alternative<bool>(value)) return std::string("布尔");
    if (std::holds_alternative<Reference>(value)) return std::string("引用");
    if (std::holds_alternative<std::shared_ptr<Task>>(value)) return std::string("任务");
    if (std::holds_alternative<std::shared_ptr<ThreadPool>>(value)) return std::string("线程池");
    if (std::holds_alternative<std::shared_ptr<const ScriptFunction>>(value)) return std::string("函数");
    return std::string("无");
}

Value length(const Call& call) {
    const auto& value = call.arguments[0];
    if (const auto* array = std::get_if<ArrayValue>(&value)) return Integer((*array)->elements.size());
    if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&value)) return Integer((*object)->fields.size());
    if (const auto* string = std::get_if<std::string>(&value)) return Integer(textOffsets(*string, call.pos).size() - 1);
    call.pos.fail("长度：需要数组、对象或字符串");
}

Value append(const Call& call, const Value* destination = nullptr) {
    if (!call.options.empty() || call.arguments.size() != 2) call.pos.fail("「追加」需要 2 个位置参数");
    const auto* array = std::get_if<ArrayValue>(&call.arguments[0]);
    if (!array) call.pos.fail("追加：第一个参数需要是数组");
    const auto* target = destination ? std::get_if<ArrayValue>(destination) : nullptr;
    auto result = target && *target == *array && array->use_count() == 2 ? (*array)->writable() : nullptr;
    if (!result) {
        result = Array::create();
        result->elements.reserve((*array)->elements.size() + 1);
        result->elements = (*array)->elements;
    }
    result->elements.push_back(call.arguments[1]);
    return result;
}

Value split(const Call& call) {
    const auto& value = text(call, 0);
    const auto& separator = text(call, 1);
    if (separator.empty()) call.pos.fail("分割：分隔符不能为空");
    auto result = Array::create();
    std::size_t start = 0;
    while (true) {
        const auto end = value.find(separator, start);
        result->elements.emplace_back(value.substr(start, end - start));
        if (end == std::string::npos) break;
        start = end + separator.size();
    }
    return result;
}

} // namespace

void registerDataFunctions(Builtins& functions) {
    const auto add = [&](const std::string& name, std::vector<std::string> parameters, Builtin function) {
        const auto count = parameters.size();
        functions.emplace(name, Builtin{[name, count, function = std::move(function)](const Call& call) {
            if (!call.options.empty() || call.arguments.size() != count) {
                call.pos.fail("「" + name + "」需要 " + std::to_string(count) + " 个位置参数");
            }
            return function(call);
        }, std::move(parameters)});
    };
    add("整", {"值"}, toInteger);
    add("浮", {"值"}, toReal);
    add("文", {"值"}, [](const Call& call) { return display(call.arguments[0]); });
    add("类型", {"值"}, typeName);
    add("长度", {"值"}, length);
    add("追加", {"数组", "值"}, [](const Call& call) { return append(call); });
    functions.at("追加").update = [](const Call& call, const Value& destination) {
        return append(call, &destination);
    };
    add("分割", {"文本", "分隔符"}, split);
    add("去空白", {"文本"}, [](const Call& call) { return std::string(trim(text(call, 0))); });
    add("存", {"路径", "内容"}, store);
    functions.at("存").worker = [](const Call& call, std::ostream&) { return store(call); };
}

} // namespace daoyu
