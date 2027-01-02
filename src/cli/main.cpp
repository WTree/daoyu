#include "daoyu/interpreter.hpp"
#ifdef DAOYU_HTTP_SERVER
#include "http_server.hpp"
#endif

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

daoyu::Value argument(const daoyu::Call& call, const std::vector<std::string>& args) {
    if (!call.options.empty() || call.arguments.empty() || call.arguments.size() > 2) {
        call.pos.fail("用法：参(序号) 或 参(序号, 默认值)");
    }
    const auto* index = std::get_if<daoyu::Integer>(&call.arguments.front());
    if (!index || *index < 1) call.pos.fail("参数序号必须是从 1 开始的整数");
    if (*index > args.size()) {
        if (call.arguments.size() == 2) return call.arguments[1];
        call.pos.fail("缺少第 " + index->str() + " 个命令行参数");
    }

    const auto& text = args[index->convert_to<std::size_t>() - 1];
    if (auto parsed = daoyu::parseInteger(text)) return *parsed;
    if (call.arguments.size() == 2 && std::holds_alternative<daoyu::Integer>(call.arguments[1])) {
        call.pos.fail("第 " + index->str() + " 个命令行参数需要是整数");
    }
    return text;
}

void printTree(const daoyu::Node& node, std::size_t depth = 0) {
    std::cout << std::string(depth * 2, ' ') << node.pos.line << ':' << node.pos.column
              << ' ' << node.kind;
    if (node.kind == "字符串") {
        std::cout << " \"";
        for (const char ch : node.text) {
            switch (ch) {
                case '\n': std::cout << "\\n"; break;
                case '\r': std::cout << "\\r"; break;
                case '\t': std::cout << "\\t"; break;
                case '\\': case '"': std::cout << '\\' << ch; break;
                default: std::cout << ch;
            }
        }
        std::cout << '"';
    } else if (!node.text.empty() && node.text != node.kind) {
        std::cout << ' ' << node.text;
    }
    std::cout << '\n';
    for (const auto& child : node.children) printTree(child, depth + 1);
}

} // namespace

int main(int argc, char** argv) {
#ifdef DAOYU_HTTP_SERVER
    if (argc > 1 && std::string_view(argv[1]) == "-m") {
        return runModule(argc - 2, argv + 2);
    }
#endif
    const bool showTree = argc > 1 && std::string_view(argv[1]) == "--ast";
    const bool allowCommands = argc > 1 && std::string_view(argv[1]) == "--allow-http-commands";
    if (argc < 2 || (showTree && argc != 3) || (allowCommands && argc < 3)) {
        std::cerr << "用法：daoyu 文件.法 [参数 ...]\n"
                  << "      daoyu --ast 文件.法\n";
#ifdef DAOYU_HTTP_SERVER
        std::cerr << "      daoyu -m http.server [端口] [--bind 地址] [--directory 目录]\n";
        std::cerr << "      daoyu --allow-http-commands 文件.法 [参数 ...]\n";
#endif
        return 2;
    }
    const int scriptIndex = showTree || allowCommands ? 2 : 1;
    const char* path = argv[scriptIndex];
    std::string source;
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("无法打开源文件");
        source.assign(std::istreambuf_iterator<char>(file), {});
        const auto program = daoyu::parse(source);
        if (showTree) {
            printTree(program);
        } else {
            const std::vector<std::string> args(argv + scriptIndex + 1, argv + argc);
            auto functions = daoyu::standardBuiltins();
#ifdef DAOYU_HTTP_SERVER
            addHttpBuiltins(functions);
            if (allowCommands) functions.at("监听").restrictCommands = false;
#endif
            functions.emplace("参", daoyu::Builtin{[&args](const daoyu::Call& call) {
                return argument(call, args);
            }, {"序号", "默认值"}});
            std::error_code error;
            const auto executable = std::filesystem::canonical(argv[0], error);
            const auto plugins = error ? std::filesystem::path{} : executable.parent_path() / "库";
            daoyu::execute(program, std::cout, functions, path, plugins);
        }
    } catch (const daoyu::Diagnostic& error) {
        std::cerr << path << "：" << error.render(source) << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << path << "：" << error.what() << '\n';
        return 1;
    }
}
