#include "daoyu/interpreter.hpp"
#include "command.hpp"
#include "data.hpp"
#include "read_content.hpp"

#include <iostream>

namespace daoyu {
namespace {

Value readLine(const Call& call, std::istream& input, std::ostream& output) {
    if (!call.options.empty() || call.arguments.size() > 1) {
        call.pos.fail("用法：纳() 或 纳(提示)");
    }
    if (!call.arguments.empty()) {
        const auto* prompt = std::get_if<std::string>(&call.arguments.front());
        if (!prompt) call.pos.fail("「纳」的提示需要是字符串");
        output << *prompt << std::flush;
    }
    std::string line;
    if (!std::getline(input, line)) {
        if (input.eof() && !input.bad()) return {};
        call.pos.fail("「纳」读取输入失败");
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return line;
}

} // namespace

Builtins standardBuiltins() {
    return standardBuiltins(std::cin, std::cout);
}

Builtins standardBuiltins(std::istream& input, std::ostream& output) {
    const Builtin read{[&input, &output](const Call& call) { return readLine(call, input, output); }, {"提示"}};
    Builtins functions{
        {"取", Builtin{fetch, {"地址"}, true}},
        {"执行", Builtin{[&output](const Call& call) { return runCommand(call, &output); }, {"命令", "参数"}}},
        {"取输出", Builtin{[](const Call& call) { return runCommand(call, nullptr); }, {"命令", "参数"}}},
        {"纳", read},
        {"入", read},
        {"输入", read},
        {"intput", read},
        {"input", read}
    };
    registerDataFunctions(functions);
    return functions;
}

void execute(const Node& program, std::ostream& output) {
    execute(program, output, standardBuiltins(std::cin, output));
}

} // namespace daoyu
