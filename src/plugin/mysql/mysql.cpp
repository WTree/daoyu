#include "daoyu/plugin_v2.h"
#include "pool.hpp"

#include <deque>
#include <sstream>
#include <unordered_set>

namespace {
using namespace daoyu_mysql;
using Value = daoyu_value_v2;

struct Storage {
    sql::results result;
    std::vector<Value> rows;
    std::vector<Value> fields;
    std::deque<std::string> formatted;
    std::string error;

    Value field(sql::field_view source) {
        Value value{};
        if (source.is_null()) return value;
        if (source.is_int64()) {
            value.type = DAOYU_V2_INTEGER;
            value.integer = source.as_int64();
        } else if (source.is_uint64()) {
            value.type = DAOYU_V2_UNSIGNED;
            value.unsigned_integer = source.as_uint64();
        } else if (source.is_float() || source.is_double()) {
            value.type = DAOYU_V2_REAL;
            value.real = source.is_float() ? source.as_float() : source.as_double();
        } else {
            value.type = DAOYU_V2_STRING;
            if (source.is_string()) {
                value.data = source.as_string().data();
                value.size = source.as_string().size();
            } else if (source.is_blob()) {
                value.data = reinterpret_cast<const char*>(source.as_blob().data());
                value.size = source.as_blob().size();
            } else {
                std::ostringstream text;
                text << source;
                formatted.push_back(text.str());
                value.data = formatted.back().data();
                value.size = formatted.back().size();
            }
        }
        return value;
    }

    Value records() {
        const auto columns = result.meta();
        std::unordered_set<std::string> names;
        for (const auto& column : columns) {
            if (!names.emplace(column.column_name()).second) {
                throw std::runtime_error("查询列名重复，请使用 SQL AS 指定不同列名");
            }
        }
        rows.reserve(result.rows().size());
        fields.reserve(result.rows().size() * columns.size());
        for (const auto& row : result.rows()) {
            Value record{};
            record.type = DAOYU_V2_OBJECT;
            record.size = columns.size();
            record.elements = fields.data() + fields.size();
            for (std::size_t i = 0; i < columns.size(); ++i) {
                auto value = field(row[i]);
                value.key = columns[i].column_name().data();
                value.key_size = columns[i].column_name().size();
                fields.push_back(value);
            }
            rows.push_back(record);
        }
        Value output{};
        output.type = DAOYU_V2_ARRAY;
        output.elements = rows.data();
        output.size = rows.size();
        return output;
    }
};

std::string stringArg(const Value& value, const char* name) {
    if (value.type != DAOYU_V2_STRING) throw std::runtime_error(std::string(name) + "需要字符串");
    return std::string(value.data, value.size);
}

Pool& pool(const Value& value) {
    if (value.type != DAOYU_V2_HANDLE || !value.handle) throw std::runtime_error("需要 MySQL 连接池");
    return *static_cast<Pool*>(value.handle);
}

sql::field_view parameter(const Value& value) {
    switch (value.type) {
        case DAOYU_V2_NONE: return sql::field_view(nullptr);
        case DAOYU_V2_BOOL:
        case DAOYU_V2_INTEGER: return sql::field_view(value.integer);
        case DAOYU_V2_UNSIGNED: return sql::field_view(value.unsigned_integer);
        case DAOYU_V2_REAL: return sql::field_view(value.real);
        case DAOYU_V2_STRING: return sql::field_view(sql::string_view(value.data, value.size));
        default: throw std::runtime_error("SQL 参数只支持无、布尔、数字和字符串");
    }
}

enum class Action { connect, query, execute, close };

template<Action action>
int invoke(size_t argc, const Value* args, daoyu_reply_v2* reply) noexcept {
    try {
        auto* storage = new Storage;
        reply->storage = storage;
        reply->release = [](void* p) { delete static_cast<Storage*>(p); };
        if constexpr (action == Action::connect) {
            if (argc > 3) throw std::runtime_error("用法：mysql.连接(配置, 丝, 预热)");
            const auto config = argc ? stringArg(args[0], "配置") : ".env.mysql";
            if (argc >= 2 && (args[1].type != DAOYU_V2_INTEGER || args[1].integer < 1 || args[1].integer > 64)) {
                throw std::runtime_error("连接池大小需要 1 到 64 之间的整数");
            }
            const auto size = argc >= 2 ? args[1].integer : 4;
            if (argc == 3 && (args[2].type != DAOYU_V2_INTEGER || args[2].integer < 1 || args[2].integer > size)) {
                throw std::runtime_error("预热连接数需要在 1 和连接池大小之间");
            }
            reply->value.type = DAOYU_V2_HANDLE;
            reply->value.handle = new Pool(config, size, argc == 3 ? args[2].integer : 1);
            reply->destroy_handle = [](void* p) { delete static_cast<Pool*>(p); };
        } else if constexpr (action == Action::close) {
            if (argc != 1) throw std::runtime_error("用法：mysql.关闭(连接)");
            pool(args[0]).close();
        } else {
            if (argc < 2 || argc > 3) throw std::runtime_error("需要连接、语句和可选参数数组");
            const auto statement = stringArg(args[1], "语句");
            std::vector<sql::field_view> params;
            if (argc == 3) {
                if (args[2].type != DAOYU_V2_ARRAY) throw std::runtime_error("SQL 参数需要数组");
                params.reserve(args[2].size);
                for (size_t i = 0; i < args[2].size; ++i) params.push_back(parameter(args[2].elements[i]));
            }
            storage->result = pool(args[0]).execute(statement, params);
            if (action == Action::execute && storage->result.meta().empty()) {
                reply->value.type = DAOYU_V2_UNSIGNED;
                reply->value.unsigned_integer = storage->result.affected_rows();
            } else {
                reply->value = storage->records();
            }
        }
        return 0;
    } catch (const std::exception& error) {
        if (reply->storage) {
            try {
                auto& message = static_cast<Storage*>(reply->storage)->error;
                message = std::string("mysql：") + error.what();
                reply->error = message.c_str();
                return 1;
            } catch (...) {}
        }
    } catch (...) {}
    reply->error = "mysql：插件调用失败";
    return 1;
}
}

extern "C" const daoyu_function_v2* daoyu_module_v2(size_t* count) {
    static const char* const connect[] = {"配置", "丝", "预热"};
    static const char* const sql[] = {"连接", "语句", "参数"};
    static const char* const close[] = {"连接"};
    static const daoyu_function_v2 functions[] = {
        {"连接", invoke<Action::connect>, connect, 3, 1},
        {"查询", invoke<Action::query>, sql, 3, 1},
        {"执行", invoke<Action::execute>, sql, 3, 1},
        {"关闭", invoke<Action::close>, close, 1, 0}
    };
    *count = sizeof(functions) / sizeof(functions[0]);
    return functions;
}
