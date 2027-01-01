#include "data.hpp"

#include <boost/json/src.hpp>
#include <cmath>
#include <limits>

namespace daoyu {
namespace {
namespace js = boost::json;

Value decode(const js::value& value, Position pos) {
    if (value.is_null()) return {};
    if (value.is_bool()) return value.as_bool();
    if (value.is_int64()) return Integer(value.as_int64());
    if (value.is_uint64()) return Integer(value.as_uint64());
    if (value.is_double()) {
        if (!std::isfinite(value.as_double())) pos.fail("json：数字超出范围");
        return value.as_double();
    }
    if (value.is_string()) return std::string(value.as_string().data(), value.as_string().size());
    if (value.is_array()) {
        auto array = Array::create();
        array->elements.reserve(value.as_array().size());
        for (const auto& item : value.as_array()) array->elements.push_back(decode(item, pos));
        return array;
    }
    auto object = std::make_shared<Object>();
    object->fields.reserve(value.as_object().size());
    for (const auto& member : value.as_object()) {
        object->fields.emplace_back(std::string(member.key()), decode(member.value(), pos));
    }
    return object;
}

js::value encode(const Value& value, Position pos, unsigned depth = 0) {
    if (depth > 64) pos.fail("json：嵌套超过 64 层");
    if (std::holds_alternative<std::monostate>(value)) return nullptr;
    if (const auto* flag = std::get_if<bool>(&value)) return *flag;
    if (const auto* integer = std::get_if<Integer>(&value)) {
        if (*integer < std::numeric_limits<std::int64_t>::min() ||
            *integer > std::numeric_limits<std::uint64_t>::max()) pos.fail("json：整数超出 64 位范围");
        if (*integer < 0) return integer->convert_to<std::int64_t>();
        return integer->convert_to<std::uint64_t>();
    }
    if (const auto* number = std::get_if<double>(&value)) {
        if (!std::isfinite(*number)) pos.fail("json：需要有限数字");
        return *number;
    }
    if (const auto* text = std::get_if<std::string>(&value)) {
        textOffsets(*text, pos);
        return js::value(*text);
    }
    if (const auto* array = std::get_if<std::shared_ptr<const Array>>(&value)) {
        js::array result;
        result.reserve((*array)->elements.size());
        for (const auto& item : (*array)->elements) result.emplace_back(encode(item, pos, depth + 1));
        return result;
    }
    if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&value)) {
        js::object result;
        for (const auto& [key, item] : (*object)->fields) result.emplace(key, encode(item, pos, depth + 1));
        return result;
    }
    pos.fail("json：无法转换「" + display(value) + "」");
}

Value json(const Call& call) {
    if (call.arguments.size() == 1 && call.options.empty()) {
        const auto* text = std::get_if<std::string>(&call.arguments[0]);
        if (!text) call.pos.fail("json：解析需要字符串，生成文本请用 json(值 = 数据)");
        js::error_code error;
        js::parse_options options;
        options.max_depth = 64;
        const auto parsed = js::parse(*text, error, {}, options);
        if (error) call.pos.fail("json：解析失败，" + error.message());
        return decode(parsed, call.pos);
    }
    if (call.arguments.empty() && call.options.size() == 1) {
        const auto& option = call.options.front();
        if (option.name == "值" && option.value) return js::serialize(encode(*option.value, option.pos));
        if (option.name == "字段" && !option.value) {
            js::object fields;
            for (const auto& field : option.fields) {
                if (!fields.emplace(field.name, encode(field.value, field.pos, 1)).second) {
                    field.pos.fail("json：字段「" + field.name + "」重复");
                }
            }
            return js::serialize(fields);
        }
    }
    call.pos.fail("用法：json(文本)、json(值 = 数据) 或 json(字段 = {名字 -> 值})");
}
}

void registerJson(Builtins& functions) {
    functions.emplace("json", Builtin{json, {"文本"}, true});
}

} // namespace daoyu
