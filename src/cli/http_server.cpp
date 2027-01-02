#include "http_server.hpp"
#include "http_files.hpp"

#include <boost/asio.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <atomic>
#include <charconv>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <optional>
#include <algorithm>
#include <fcntl.h>

namespace {
namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace fs = std::filesystem;
using tcp = net::ip::tcp;
using daoyu::http_server::Resource;
using Handler = std::shared_ptr<const daoyu::ScriptFunction>;
using namespace std::chrono_literals;

struct Options {
    std::string address = "127.0.0.1";
    unsigned short port = 8000;
    fs::path directory = ".";
    Handler handler;
};

Resource scriptResponse(const Handler& handler, const std::string& path) {
    std::vector<daoyu::Value> args;
    if (handler->arity == 1) args.emplace_back(path);
    const auto value = handler->invoke(std::move(args));
    if (const auto* text = std::get_if<std::string>(&value)) return Resource(http::status::ok, *text);
    const auto* array = std::get_if<std::shared_ptr<const daoyu::Array>>(&value);
    if (array && (*array)->elements.size() == 3) {
        const auto& fields = (*array)->elements;
        const auto* code = std::get_if<daoyu::Integer>(&fields[0]);
        const auto* type = std::get_if<std::string>(&fields[1]);
        const auto* text = std::get_if<std::string>(&fields[2]);
        if (code && *code >= 200 && *code <= 599 && *code != 204 && *code != 205 && *code != 304 &&
            type && !type->empty() && type->size() <= 1024 && text &&
            std::all_of(type->begin(), type->end(), [](unsigned char c) { return c >= 32 && c < 127; })) {
            Resource result(static_cast<http::status>(code->convert_to<unsigned>()), *text);
            result.type = *type;
            return result;
        }
    }
    throw std::runtime_error("处理函数需要返回字符串或响应(状态, 类型, 正文)");
}

struct Server {
    // Pending callbacks can outlive run() until the contexts are destroyed.
    std::atomic<unsigned> active{0};
    net::io_context network;
    net::io_context scripts;
    tcp::acceptor acceptor{network};
    beast::file_posix root;
    Handler handler;
    net::thread_pool files{4};

    void accept();
};

class Connection : public std::enable_shared_from_this<Connection> {
    Server& server;
    beast::tcp_stream stream;
    beast::flat_buffer input{32 * 1024};
    std::optional<http::request_parser<http::empty_body>> parser;
    http::response<http::empty_body> header;
    std::optional<http::response_serializer<http::empty_body>> serializer;
    Resource resource{http::status::ok};
    bool head = false;

    void request() {
        const auto& req = parser->get();
        head = req.method() == http::verb::head;
        if (req.method() != http::verb::get && !head) {
            respond(Resource(http::status::method_not_allowed, "仅支持 GET 和 HEAD\n"), false);
            return;
        }
        if (req.chunked() || parser->content_length().value_or(0) != 0 ||
            req.target().empty() || req.target().front() != '/') {
            respond(Resource(http::status::bad_request, "无效请求\n"), false);
            return;
        }
        std::string target(req.target());
        auto self = shared_from_this();
        auto work = [self, target = std::move(target)] {
            auto& server = self->server;
            try {
                if (server.handler) {
                    self->resource = scriptResponse(server.handler, target.substr(0, target.find('?')));
                } else {
                    self->resource = daoyu::http_server::resolve(server.root.native_handle(), target);
                }
            } catch (const std::exception& e) {
                std::cerr << "http.server：" << e.what() << '\n';
                self->resource = Resource(http::status::internal_server_error, "请求处理失败\n");
            }
            net::post(self->stream.get_executor(), [self] {
                self->sendHeader(self->parser->get().keep_alive());
            });
        };
        if (server.handler) net::post(server.scripts, std::move(work));
        else net::post(server.files, std::move(work));
    }

    void respond(Resource result, bool keepAlive) {
        resource = std::move(result);
        sendHeader(keepAlive);
    }

    void sendHeader(bool keepAlive) {
        header = {};
        header.version(parser->is_header_done() ? parser->get().version() : 11);
        header.result(resource.status);
        header.set(http::field::content_type, resource.type);
        header.set(http::field::server, "daoyu");
        if (!resource.location.empty()) header.set(http::field::location, resource.location);
        if (resource.status == http::status::method_not_allowed) header.set(http::field::allow, "GET, HEAD");
        header.keep_alive(keepAlive);
        header.content_length(resource.file.is_open() ? resource.size : resource.body.size());
        serializer.emplace(header);
        stream.expires_after(30s);
        http::async_write_header(stream, *serializer, [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (ec) return;
            self->serializer.reset();
            if (self->head) self->finish();
            else if (self->resource.file.is_open()) self->readChunk();
            else self->sendBody();
        });
    }

    void readChunk() {
        if (resource.size == 0) return finish();
        net::post(server.files, [self = shared_from_this()] {
            auto& file = self->resource;
            file.body.resize(std::min<std::uint64_t>(file.size, 64 * 1024));
            beast::error_code ec;
            const auto n = file.file.read(file.body.data(), file.body.size(), ec);
            if (ec || n == 0) return;
            file.body.resize(n);
            file.size -= n;
            net::post(self->stream.get_executor(), [self] { self->sendBody(); });
        });
    }

    void sendBody() {
        if (resource.body.empty()) return finish();
        stream.expires_after(30s);
        net::async_write(stream, net::buffer(resource.body), [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (ec) return;
            if (self->resource.size) self->readChunk();
            else self->finish();
        });
    }

    void finish() {
        if (header.keep_alive()) read();
    }

public:
    Connection(Server& server, tcp::socket socket) : server(server), stream(std::move(socket)) {
        ++server.active;
    }
    ~Connection() { --server.active; }

    void read() {
        resource = Resource(http::status::ok);
        head = false;
        parser.emplace();
        parser->header_limit(16 * 1024);
        stream.expires_after(15s);
        http::async_read_header(stream, input, *parser, [self = shared_from_this()](beast::error_code ec, std::size_t) {
            if (!ec) return self->request();
            if (ec == http::error::end_of_stream || ec == beast::error::timeout || ec == net::error::operation_aborted) return;
            const auto status = ec == http::error::header_limit ? http::status::request_header_fields_too_large
                                                               : http::status::bad_request;
            self->respond(Resource(status, "请求头无效\n"), false);
        });
    }
};

void Server::accept() {
    acceptor.async_accept(net::make_strand(network), [this](beast::error_code ec, tcp::socket socket) {
        if (!ec && active < 1024) std::make_shared<Connection>(*this, std::move(socket))->read();
        if (ec != net::error::operation_aborted) accept();
    });
}

void serve(const Options& options) {
    Server server;
    server.handler = options.handler;
    if (!server.handler) {
        server.root.native_handle(open(options.directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (!server.root.is_open()) throw std::runtime_error("无法打开目录「" + options.directory.string() + "」");
    }
    const auto address = net::ip::make_address(options.address);
    const tcp::endpoint endpoint(address, options.port);
    auto& acceptor = server.acceptor;
    acceptor.open(endpoint.protocol());
    acceptor.set_option(tcp::acceptor::reuse_address(true));
    acceptor.bind(endpoint);
    acceptor.listen();
    net::signal_set signals(server.network, SIGINT, SIGTERM);
    signals.async_wait([&server](beast::error_code ec, int) {
        if (!ec) {
            server.scripts.stop();
            server.network.stop();
        }
    });
    server.accept();
    std::cout << "HTTP 服务 http://" << (address.is_v6() ? "[" + options.address + "]" : options.address)
              << ':' << acceptor.local_endpoint().port() << "/\n";
    if (!server.handler) std::cout << "目录 " << fs::absolute(options.directory).string() << '\n';
    std::cout << "按 Ctrl+C 停止" << std::endl;

    // Script callbacks run only on the thread that entered 监听.
    auto guard = net::make_work_guard(server.scripts);
    net::thread_pool io(2);
    for (int i = 0; i < 2; ++i) net::post(io, [&server] { server.network.run(); });
    server.scripts.run();
    io.join();
    server.files.join();
}

unsigned short portNumber(std::string_view text) {
    unsigned short port = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, port);
    if (parsed.ec != std::errc{} || parsed.ptr != end) throw std::runtime_error("端口需要 0 到 65535 之间的整数");
    return port;
}
}

int runModule(int argc, char** argv) {
    if (!argc || std::string_view(argv[0]) != "http.server") {
        std::cerr << "用法：daoyu -m http.server [端口] [--bind 地址] [--directory 目录]\n";
        return 2;
    }
    Options options;
    bool hasPort = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--bind" || arg == "--directory") {
                if (++i == argc) throw std::runtime_error(std::string(arg) + " 缺少参数");
                if (arg == "--bind") options.address = argv[i];
                else options.directory = argv[i];
            } else if (!hasPort && arg.substr(0, 1) != "-") {
                options.port = portNumber(arg);
                hasPort = true;
            } else {
                throw std::runtime_error("未知参数「" + std::string(arg) + "」");
            }
        }
        serve(options);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "http.server：" << e.what() << '\n';
        return 1;
    }
}

void addHttpBuiltins(daoyu::Builtins& functions) {
    functions.emplace("响应", daoyu::Builtin{[](const daoyu::Call& call) -> daoyu::Value {
        if (call.arguments.size() != 3) call.pos.fail("用法：响应(状态, 类型, 正文)");
        return std::make_shared<daoyu::Array>(daoyu::Array{call.arguments});
    }, {"状态", "类型", "正文"}});
    functions.emplace("监听", daoyu::Builtin{[](const daoyu::Call& call) -> daoyu::Value {
        if (call.arguments.size() != 3) call.pos.fail("用法：监听(地址, 端口, 处理)");
        const auto* address = std::get_if<std::string>(&call.arguments[0]);
        const auto* port = std::get_if<daoyu::Integer>(&call.arguments[1]);
        const auto* handler = std::get_if<Handler>(&call.arguments[2]);
        if (!address || !port || *port < 0 || *port > 65535) call.pos.fail("监听需要 IP 地址和 0 到 65535 之间的端口");
        if (!handler || (*handler)->arity > 1) call.pos.fail("处理需要无参函数或只接收路径的函数");
        Options options;
        options.address = *address;
        options.port = port->convert_to<unsigned short>();
        options.handler = *handler;
        try {
            serve(options);
        } catch (const std::exception& e) {
            call.pos.fail("监听失败：" + std::string(e.what()));
        }
        return {};
    }, {"地址", "端口", "处理"}});
    functions.at("监听").restrictCommands = true;
}
