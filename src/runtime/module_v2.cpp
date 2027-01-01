#include "module.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include "daoyu/plugin_v2.h"

#include <cmath>
#include <deque>
#include <limits>
#include <unordered_set>

namespace daoyu {

struct PluginHandle {
    // Destroy the resource before releasing the code that implements its destructor.
    std::shared_ptr<void> library;
    std::shared_ptr<void> resource;
};

namespace {
struct Arguments {
    const std::shared_ptr<void>& library;
    Position pos;
    std::deque<std::vector<daoyu_value_v2>> buffers;

    daoyu_value_v2 convert(const Value& value, unsigned depth = 0) {
        if (depth > 64) pos.fail("插件参数嵌套过深");
        daoyu_value_v2 result{};
        if (const auto* flag = std::get_if<bool>(&value)) {
            result.type = DAOYU_V2_BOOL;
            result.integer = *flag;
        } else if (const auto* number = std::get_if<Integer>(&value)) {
            if (*number >= std::numeric_limits<int64_t>::min() && *number <= std::numeric_limits<int64_t>::max()) {
                result.type = DAOYU_V2_INTEGER;
                result.integer = number->convert_to<int64_t>();
            } else if (*number >= 0 && *number <= std::numeric_limits<uint64_t>::max()) {
                result.type = DAOYU_V2_UNSIGNED;
                result.unsigned_integer = number->convert_to<uint64_t>();
            } else pos.fail("插件参数整数超出 64 位范围");
        } else if (const auto* real = std::get_if<double>(&value)) {
            result.type = DAOYU_V2_REAL;
            result.real = *real;
        } else if (const auto* text = std::get_if<std::string>(&value)) {
            result.type = DAOYU_V2_STRING;
            result.data = text->data();
            result.size = text->size();
        } else if (const auto* handle = std::get_if<std::shared_ptr<PluginHandle>>(&value)) {
            if (!*handle || (*handle)->library != library) pos.fail("插件句柄属于其他模块");
            result.type = DAOYU_V2_HANDLE;
            result.handle = (*handle)->resource.get();
        } else if (const auto* array = std::get_if<std::shared_ptr<const Array>>(&value)) {
            result.type = DAOYU_V2_ARRAY;
            auto& elements = buffers.emplace_back();
            elements.reserve((*array)->elements.size());
            for (const auto& item : (*array)->elements) elements.push_back(convert(item, depth + 1));
            result.elements = elements.data();
            result.size = elements.size();
        } else if (const auto* object = std::get_if<std::shared_ptr<const Object>>(&value)) {
            result.type = DAOYU_V2_OBJECT;
            auto& fields = buffers.emplace_back();
            fields.reserve((*object)->fields.size());
            for (const auto& [name, item] : (*object)->fields) {
                auto field = convert(item, depth + 1);
                field.key = name.data();
                field.key_size = name.size();
                fields.push_back(field);
            }
            result.elements = fields.data();
            result.size = fields.size();
        } else if (!std::holds_alternative<std::monostate>(value)) {
            pos.fail("插件不接受「" + display(value) + "」参数");
        }
        return result;
    }
};

Value fromPlugin(const daoyu_value_v2& value, Position pos, unsigned depth = 0) {
    if (depth > 64) pos.fail("插件返回值嵌套过深");
    if (value.size && !value.elements && (value.type == DAOYU_V2_ARRAY || value.type == DAOYU_V2_OBJECT)) {
        pos.fail("插件返回的集合无效");
    }
    switch (value.type) {
        case DAOYU_V2_NONE: return {};
        case DAOYU_V2_BOOL: return value.integer != 0;
        case DAOYU_V2_INTEGER: return Integer(value.integer);
        case DAOYU_V2_UNSIGNED: return Integer(value.unsigned_integer);
        case DAOYU_V2_REAL:
            if (std::isfinite(value.real)) return value.real;
            break;
        case DAOYU_V2_STRING:
            if (value.data) return std::string(value.data, value.size);
            if (!value.size) return std::string{};
            break;
        case DAOYU_V2_ARRAY: {
            auto array = Array::create();
            array->elements.reserve(value.size);
            for (size_t i = 0; i < value.size; ++i) {
                array->elements.push_back(fromPlugin(value.elements[i], pos, depth + 1));
            }
            return array;
        }
        case DAOYU_V2_OBJECT: {
            auto object = std::make_shared<Object>();
            object->fields.reserve(value.size);
            for (size_t i = 0; i < value.size; ++i) {
                const auto& field = value.elements[i];
                if (!field.key) pos.fail("插件返回的对象缺少字段名");
                object->fields.emplace_back(std::string(field.key, field.key_size), fromPlugin(field, pos, depth + 1));
            }
            return object;
        }
    }
    pos.fail("插件返回值无效");
}

Value invoke(const std::shared_ptr<void>& library, daoyu_callback_v2 callback, const Call& call) {
    if (!call.options.empty()) call.pos.fail("插件不接受额外选项");
    Arguments input{library, call.pos, {}};
    std::vector<daoyu_value_v2> args;
    args.reserve(call.arguments.size());
    for (const auto& arg : call.arguments) args.push_back(input.convert(arg));
    daoyu_reply_v2 reply{};
    const int status = callback(args.size(), args.data(), &reply);
    const auto cleanup = std::unique_ptr<void, void(*)(void*)>(reply.storage, reply.release);
    if (status) call.pos.fail(reply.error ? reply.error : "插件调用失败，错误码 " + std::to_string(status));
    if (reply.value.type == DAOYU_V2_HANDLE) {
        if (!reply.value.handle || !reply.destroy_handle) call.pos.fail("插件返回的句柄无效");
        std::shared_ptr<void> resource(reply.value.handle, reply.destroy_handle);
        return std::make_shared<PluginHandle>(PluginHandle{library, std::move(resource)});
    }
    return fromPlugin(reply.value, call.pos);
}
}

Builtins loadPluginV2(const std::shared_ptr<void>& library, decltype(&daoyu_module_v2) entry, Position pos) {
    size_t count = 0;
    const auto* table = entry(&count);
    if (!table || !count) pos.fail("插件没有导出函数");
    Builtins functions;
    for (size_t i = 0; i < count; ++i) {
        const auto& item = table[i];
        if (!item.name || !*item.name || !item.call || (item.parameter_count && !item.parameters)) {
            pos.fail("插件导出无效");
        }
        std::vector<std::string> names;
        std::unordered_set<std::string> seen;
        for (size_t j = 0; j < item.parameter_count; ++j) {
            const auto* name = item.parameters[j];
            if (!name || !*name || !seen.insert(name).second) pos.fail("插件参数名为空或重复");
            names.emplace_back(name);
        }
        Builtin function{[library, fn = item.call](const Call& call) { return invoke(library, fn, call); },
                         std::move(names)};
        if (item.worker) {
            function.worker = [callback = function.invoke](const Call& call, std::ostream&) {
                return callback(call);
            };
        }
        if (!functions.emplace(item.name, std::move(function)).second) pos.fail("插件重复导出函数");
    }
    return functions;
}
}
#endif
