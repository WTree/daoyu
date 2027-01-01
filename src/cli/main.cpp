#include "daoyu/interpreter.hpp"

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
    const std::size_t start = !text.empty() && (text[0] == '+' || text[0] == '-') ? 1 : 0;
    if (start == text.size() || text.find_first_not_of("0123456789", start) != std::string::npos) {
        if (call.arguments.size() == 2 && std::holds_alternative<daoyu::Integer>(call.arguments[1])) {
            call.pos.fail("第 " + index->str() + " 个命令行参数需要是整数");
        }
        return text;
    }
    // Boost treats leading zeroes as octal. Command-line integers are decimal.
    const auto first = text.find_first_not_of('0', start);
    if (first == std::string::npos) return daoyu::Integer(0);
    daoyu::Integer value(text.substr(first));
    if (text[0] == '-') value = -value;
    return value;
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
    const bool showTree = argc > 1 && std::string_view(argv[1]) == "--ast";
    if (argc < 2 || (showTree && argc != 3)) {
        std::cerr << "用法：daoyu 文件.法 [参数 ...]\n"
                  << "      daoyu --ast 文件.法\n";
        return 2;
    }
    const char* path = argv[showTree ? 2 : 1];
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("无法打开源文件");
        const std::string source{std::istreambuf_iterator<char>(file), {}};
        const auto program = daoyu::parse(source);
        if (showTree) {
            printTree(program);
        } else {
            const std::vector<std::string> args(argv + 2, argv + argc);
            auto functions = daoyu::standardBuiltins();
            functions.emplace("参", [&args](const daoyu::Call& call) {
                return argument(call, args);
            });
            daoyu::execute(program, std::cout, functions);
        }
    } catch (const std::exception& error) {
        std::cerr << path << "：" << error.what() << '\n';
        return 1;
    }
}
