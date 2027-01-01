#include "daoyu/interpreter.hpp"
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

Value fetch(const Call& call) {
    if (call.arguments.size() != 1) call.pos.fail("「取」需要一个地址");
    const auto* address = std::get_if<std::string>(&call.arguments.front());
    if (!address) call.pos.fail("「取」的地址需要是字符串");

    std::vector<Header> headers;
    for (const auto& option : call.options) {
        if (option.name != "首" && option.name != "请求头" && option.name != "header") {
            option.pos.fail("「取」的选项应为「首」「请求头」或「header」");
        }
        if (call.options.size() > 1) call.options[1].pos.fail("请求头只能指定一次");
        for (const auto& field : option.fields) {
            if (std::holds_alternative<std::monostate>(field.value)) field.pos.fail("请求头的值不能是「无」");
            headers.push_back({field.name, display(field.value), field.pos});
        }
    }
    return readContent(*address, call.pos, headers);
}

} // namespace

Builtins standardBuiltins() {
    return standardBuiltins(std::cin, std::cout);
}

Builtins standardBuiltins(std::istream& input, std::ostream& output) {
    const auto read = [&input, &output](const Call& call) { return readLine(call, input, output); };
    return {
        {"取", fetch},
        {"纳", read},
        {"入", read},
        {"输入", read},
        {"intput", read},
        {"input", read}
    };
}

void execute(const Node& program, std::ostream& output) {
    execute(program, output, standardBuiltins(std::cin, output));
}

} // namespace daoyu
