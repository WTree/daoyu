#include "module.hpp"

#include <cmath>
#include <limits>
#include <memory>
#include <unordered_set>

#if defined(__unix__) || defined(__APPLE__)
#include "daoyu/plugin.h"
#include <dlfcn.h>
#endif

namespace daoyu {
namespace fs = std::filesystem;

fs::path findModule(const fs::path& directory, const fs::path& library,
                    const fs::path& pluginDirectory, const Node& request) {
    const auto dynamicLibrary = [&](const fs::path& root) -> fs::path {
        for (const char* suffix : {".dylib", ".so"}) {
            const auto path = root / (request.text + suffix);
            if (fs::is_regular_file(path)) return fs::canonical(path);
        }
        return {};
    };
    for (const auto& root : {directory, library}) {
        const auto source = root / (request.text + ".法");
        if (fs::is_regular_file(source)) return fs::canonical(source);
        if (auto path = dynamicLibrary(root); !path.empty()) return path;
    }
    if (!pluginDirectory.empty()) {
        if (auto path = dynamicLibrary(pluginDirectory); !path.empty()) return path;
    }
    std::string message = "找不到模块「" + request.text + "」，已查找 " + directory.string() + " 和 " + library.string();
    if (!pluginDirectory.empty()) message += "，动态库还查找了 " + pluginDirectory.string();
    request.pos.fail(message);
}

#if defined(__unix__) || defined(__APPLE__)
namespace {

daoyu_value_v1 toNative(const Value& value, Position pos) {
    daoyu_value_v1 result{};
    if (const auto* flag = std::get_if<bool>(&value)) {
        result.type = DAOYU_BOOL;
        result.integer = *flag;
    } else if (const auto* number = std::get_if<Integer>(&value)) {
        if (*number < std::numeric_limits<int64_t>::min() || *number > std::numeric_limits<int64_t>::max()) {
            pos.fail("动态库只接受 64 位整数");
        }
        result.type = DAOYU_INTEGER;
        result.integer = number->convert_to<int64_t>();
    } else if (const auto* real = std::get_if<double>(&value)) {
        result.type = DAOYU_REAL;
        result.real = *real;
    } else if (const auto* text = std::get_if<std::string>(&value)) {
        result.type = DAOYU_STRING;
        result.data = text->data();
        result.size = text->size();
    } else if (std::holds_alternative<std::shared_ptr<const Array>>(value)) {
        pos.fail("动态库接口 v1 不支持数组参数");
    } else if (std::holds_alternative<std::shared_ptr<const Object>>(value)) {
        pos.fail("动态库接口 v1 不支持对象参数");
    } else if (std::holds_alternative<std::shared_ptr<PluginHandle>>(value)) {
        pos.fail("动态库接口 v1 不支持插件句柄");
    } else if (std::holds_alternative<Reference>(value)) {
        pos.fail("动态库接口 v1 不支持引用参数");
    } else if (std::holds_alternative<std::shared_ptr<const ScriptFunction>>(value)) {
        pos.fail("动态库接口 v1 不支持函数参数");
    } else if (!std::holds_alternative<std::monostate>(value)) {
        pos.fail("动态库接口 v1 不支持任务或线程池参数");
    }
    return result;
}

Value invoke(daoyu_callback_v1 callback, const Call& call) {
    if (!call.options.empty()) call.pos.fail("动态库函数只接受位置参数");
    std::vector<daoyu_value_v1> args;
    args.reserve(call.arguments.size());
    for (const auto& value : call.arguments) args.push_back(toNative(value, call.pos));
    daoyu_value_v1 result{};
    const int status = callback(args.size(), args.data(), &result);
    if (status) call.pos.fail("动态库函数失败，错误码 " + std::to_string(status));
    switch (result.type) {
        case DAOYU_NONE: return {};
        case DAOYU_BOOL: return result.integer != 0;
        case DAOYU_INTEGER: return Integer(result.integer);
        case DAOYU_REAL:
            if (std::isfinite(result.real)) return result.real;
            break;
        case DAOYU_STRING:
            if (result.data) return std::string(result.data, result.size);
            if (result.size == 0) return std::string{};
            break;
    }
    call.pos.fail("动态库返回值无效");
}

} // namespace
#endif

Builtins loadPlugin(const fs::path& path, Position pos) {
#if defined(__unix__) || defined(__APPLE__)
    std::shared_ptr<void> handle(dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL), dlclose);
    if (!handle) pos.fail(std::string("无法加载动态库：") + dlerror());
    const auto v2 = reinterpret_cast<decltype(&daoyu_module_v2)>(dlsym(handle.get(), "daoyu_module_v2"));
    if (v2) return loadPluginV2(handle, v2, pos);
    const auto entry = reinterpret_cast<decltype(&daoyu_module_v1)>(dlsym(handle.get(), "daoyu_module_v1"));
    if (!entry) pos.fail("动态库缺少 daoyu_module_v1 入口");
    const auto parameters = reinterpret_cast<decltype(&daoyu_parameters_v1)>(
        dlsym(handle.get(), "daoyu_parameters_v1"));
    std::size_t count = 0;
    const auto* exports = entry(&count);
    if (!exports || !count) pos.fail("动态库没有导出函数");
    Builtins functions;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& item = exports[i];
        if (!item.name || !*item.name || !item.call) pos.fail("动态库导出无效");
        const auto callback = [handle, fn = item.call](const Call& call) {
            return invoke(fn, call);
        };
        std::vector<std::string> names;
        if (parameters) {
            std::size_t length = 0;
            const auto* labels = parameters(item.name, &length);
            if (length && !labels) pos.fail("动态库参数表无效");
            std::unordered_set<std::string> seen;
            for (std::size_t j = 0; j < length; ++j) {
                if (!labels[j] || !*labels[j] || !seen.insert(labels[j]).second) {
                    pos.fail("动态库「" + std::string(item.name) + "」的参数名为空或重复");
                }
                names.emplace_back(labels[j]);
            }
        }
        if (!functions.emplace(item.name, Builtin{callback, std::move(names)}).second) {
            pos.fail("动态库重复导出「" + std::string(item.name) + "」");
        }
    }
    return functions;
#else
    pos.fail("当前平台不支持动态库");
#endif
}

} // namespace daoyu
