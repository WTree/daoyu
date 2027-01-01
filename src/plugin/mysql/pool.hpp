#pragma once

#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/asio/use_future.hpp>
#include <boost/mysql.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <future>
#include <list>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace daoyu_mysql {
namespace net = boost::asio;
namespace sql = boost::mysql;
using namespace std::chrono_literals;

struct Config {
    std::string host, user, password, database, ca;
    unsigned short port = 3306;

    explicit Config(const std::string& path) {
        std::ifstream file(path);
        if (!file) throw std::runtime_error("无法打开 MySQL 配置文件");
        std::unordered_map<std::string, std::string> values;
        std::string line;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line.front() == '#') continue;
            const auto split = line.find('=');
            if (split == std::string::npos || !values.emplace(line.substr(0, split), line.substr(split + 1)).second) {
                throw std::runtime_error("MySQL 配置格式错误或字段重复");
            }
        }
        if (file.bad()) throw std::runtime_error("读取 MySQL 配置失败");
        host = values["HOST"];
        user = values["USER"];
        password = values["PASSWORD"];
        database = values["DATABASE"];
        ca = values["CA"];
        if (host.empty() || user.empty() || !values.count("PASSWORD") || database.empty()) {
            throw std::runtime_error("MySQL 配置需要 HOST、USER、PASSWORD 和 DATABASE");
        }
        if (values.count("PORT")) {
            const auto& text = values["PORT"];
            const auto end = text.data() + text.size();
            const auto parsed = std::from_chars(text.data(), end, port);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !port) {
                throw std::runtime_error("MySQL 端口需要 1 到 65535 之间的整数");
            }
        }
    }
};

class ParameterCountError : public std::runtime_error {
public:
    ParameterCountError() : std::runtime_error("SQL 占位符与参数数量不符") {}
};

class Connection {
    net::io_context io;
    sql::tcp_ssl_connection connection;
    // A statement ID is valid only on the connection that prepared it.
    static constexpr std::size_t cacheLimit = 32;
    std::list<std::pair<std::string, sql::statement>> statements;

    template<class T>
    T complete(std::future<T> operation, const char* phase) {
        io.restart();
        io.run_for(10s);
        if (operation.wait_for(0s) != std::future_status::ready) {
            boost::system::error_code ignored;
            connection.stream().lowest_layer().close(ignored);
            io.run();
            throw std::runtime_error(std::string("MySQL ") + phase + "超时");
        }
        return operation.get();
    }

    sql::statement prepare(const std::string& text) {
        const auto found = std::find_if(statements.begin(), statements.end(),
            [&](const auto& entry) { return entry.first == text; });
        if (found != statements.end()) {
            statements.splice(statements.begin(), statements, found);
            return statements.front().second;
        }
        if (statements.size() == cacheLimit) {
            complete(connection.async_close_statement(statements.back().second, net::use_future), "关闭语句");
            statements.pop_back();
        }
        auto statement = complete(connection.async_prepare_statement(text, net::use_future), "准备语句");
        statements.emplace_front(text, statement);
        return statement;
    }

public:
    Connection(const Config& config, net::ssl::context& tls) : connection(io, tls) {
        auto& stream = connection.stream();
        stream.set_verify_callback(net::ssl::host_name_verification(config.host));
        if (!SSL_set_tlsext_host_name(stream.native_handle(), config.host.c_str())) {
            throw std::runtime_error("无法设置 MySQL TLS 主机名");
        }
        net::ip::tcp::resolver resolver(io);
        const auto endpoints = resolver.resolve(config.host, std::to_string(config.port));
        const sql::handshake_params params(config.user, config.password, config.database,
                                           sql::handshake_params::default_collation, sql::ssl_mode::require);
        complete(connection.async_connect(endpoints.begin()->endpoint(), params, net::use_future), "连接");
        connection.set_meta_mode(sql::metadata_mode::full);
    }

    sql::results execute(const std::string& statement, const std::vector<sql::field_view>& args) {
        sql::results results;
        if (args.empty() && statement.find('?') == std::string::npos) {
            complete(connection.async_execute(sql::string_view(statement), results, net::use_future), "执行语句");
        } else {
            const auto prepared = prepare(statement);
            if (prepared.num_params() != args.size()) throw ParameterCountError();
            complete(connection.async_execute(prepared.bind(args.begin(), args.end()), results, net::use_future),
                     "执行语句");
        }
        if (results.size() != 1) throw std::runtime_error("MySQL 插件只支持单个结果集");
        return results;
    }
};

class Pool {
    Config config;
    net::ssl::context tls{net::ssl::context::tls_client};
    const std::size_t limit;
    std::mutex mutex;
    std::condition_variable available;
    std::vector<std::unique_ptr<Connection>> idle;
    std::size_t active = 0;
    bool closed = false;

    std::unique_ptr<Connection> acquire() {
        std::unique_lock lock(mutex);
        if (!available.wait_for(lock, 10s, [this] { return closed || active < limit; })) {
            throw std::runtime_error("等待 MySQL 连接超时");
        }
        if (closed) throw std::runtime_error("MySQL 连接池已关闭");
        ++active;
        if (!idle.empty()) {
            auto connection = std::move(idle.back());
            idle.pop_back();
            return connection;
        }
        lock.unlock();
        try {
            return std::make_unique<Connection>(config, tls);
        } catch (...) {
            release(nullptr);
            throw;
        }
    }

    void release(std::unique_ptr<Connection> connection) {
        std::lock_guard lock(mutex);
        --active;
        if (!closed && connection) idle.push_back(std::move(connection));
        available.notify_one();
    }

public:
    Pool(const std::string& path, std::size_t size, std::size_t warmup) : config(path), limit(size) {
        tls.set_verify_mode(net::ssl::verify_peer);
        if (config.ca.empty()) tls.set_default_verify_paths();
        else tls.load_verify_file(config.ca);
        idle.reserve(limit);
        // Open only the requested initial connections, in parallel. Futures
        // join before config and tls can be destroyed if one connection fails.
        std::vector<std::future<std::unique_ptr<Connection>>> pending;
        pending.reserve(warmup - 1);
        for (std::size_t i = 1; i < warmup; ++i) {
            pending.push_back(std::async(std::launch::async, [this] {
                return std::make_unique<Connection>(config, tls);
            }));
        }
        idle.push_back(std::make_unique<Connection>(config, tls));
        for (auto& future : pending) idle.push_back(future.get());
    }

    sql::results execute(const std::string& statement, const std::vector<sql::field_view>& args) {
        auto connection = acquire();
        try {
            auto result = connection->execute(statement, args);
            release(std::move(connection));
            return result;
        } catch (const ParameterCountError&) {
            // Nothing was sent to the server after preparing the statement.
            release(std::move(connection));
            throw;
        } catch (...) {
            // Never replay a statement after an ambiguous network failure.
            release(nullptr);
            throw;
        }
    }

    void close() {
        std::lock_guard lock(mutex);
        closed = true;
        idle.clear();
        available.notify_all();
    }
};
}
