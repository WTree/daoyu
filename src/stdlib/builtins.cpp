#include "daoyu/interpreter.hpp"
#include "command.hpp"
#include "data.hpp"
#include "math.hpp"
#include "read_content.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

namespace daoyu {
namespace {

Value currentTime(const Call& call) {
    if (!call.options.empty() || call.arguments.size() > 1) call.pos.fail("用法：今() 或 今(格式 = \"yyyy-MM-dd\")");
    const auto now = std::chrono::system_clock::now();
    std::string_view pattern = "yyyy-MM-dd HH:mm:ss.SSS";
    if (!call.arguments.empty()) {
        const auto* format = std::get_if<std::string>(&call.arguments.front());
        if (!format || format->empty()) call.pos.fail("今：格式需要非空字符串，例如「yyyy-MM-dd」");
        if (*format == "毫秒") {
            return Integer(std::chrono::floor<std::chrono::milliseconds>(now.time_since_epoch()).count());
        }
        pattern = *format;
    }
    const auto seconds = std::chrono::floor<std::chrono::seconds>(now);
    const auto timestamp = std::chrono::system_clock::to_time_t(seconds);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &timestamp) != 0) call.pos.fail("今：无法读取本地时间");
#else
    if (!localtime_r(&timestamp, &local)) call.pos.fail("今：无法读取本地时间");
#endif
    const auto fraction = std::chrono::duration_cast<std::chrono::milliseconds>(now - seconds);
    std::ostringstream result;
    result << std::setfill('0');
    const std::pair<std::string_view, int> fields[] = {
        {"yyyy", local.tm_year + 1900}, {"MM", local.tm_mon + 1}, {"dd", local.tm_mday},
        {"HH", local.tm_hour}, {"mm", local.tm_min}, {"ss", local.tm_sec},
        {"SSS", static_cast<int>(fraction.count())}
    };
    while (!pattern.empty()) {
        bool matched = false;
        for (const auto& [token, value] : fields) {
            if (pattern.substr(0, token.size()) != token) continue;
            result << std::setw(static_cast<int>(token.size())) << value;
            pattern.remove_prefix(token.size());
            matched = true;
            break;
        }
        if (matched) continue;
        const char ch = pattern.front();
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
            call.pos.fail("今：不支持格式符「" + std::string(1, ch) + "」，请用 yyyy、MM、dd、HH、mm、ss 或 SSS");
        }
        result << ch;
        pattern.remove_prefix(1);
    }
    return result.str();
}

Value sleepMillis(const Call& call) {
    if (call.arguments.size() != 1 || !call.options.empty()) call.pos.fail("用法：眠(毫秒 = 500)");
    const auto* duration = std::get_if<Integer>(&call.arguments.front());
    if (!duration || *duration < 0) call.pos.fail("眠：毫秒数需要是非负整数");
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::milliseconds;
    const auto maximum = std::chrono::duration_cast<Milliseconds>(Clock::time_point::max() - Clock::now());
    if (*duration > maximum.count()) call.pos.fail("眠：毫秒数超出可计时范围");
    std::this_thread::sleep_for(Milliseconds(duration->convert_to<Milliseconds::rep>()));
    return {};
}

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
    Builtin pool{createThreadPool, {"丝"}};
    pool.parameterAliases = {{"容", "丝"}, {"大小", "丝"}, {"size", "丝"}};
    Builtin sleep{sleepMillis, {"毫秒"}};
    sleep.parameterAliases = {{"ms", "毫秒"}};
    sleep.worker = [](const Call& call, std::ostream&) { return sleepMillis(call); };
    const Builtin clock{currentTime, {"格式"}};
    Builtins functions{
        {"今", clock},
        {"此刻", clock},
        {"时", clock},
        {"now", clock},
        {"眠", sleep},
        {"蛰", sleep},
        {"息", sleep},
        {"休眠", sleep},
        {"sleep", sleep},
        {"线程池", pool},
        {"threadPool", pool},
        {"取", Builtin{fetch, {"地址"}, true}},
        {"执行", Builtin{[&output](const Call& call) { return runCommand(call, &output); }, {"命令", "参数"}}},
        {"取输出", Builtin{[](const Call& call) { return runCommand(call, nullptr); }, {"命令", "参数"}}},
        {"纳", read},
        {"入", read},
        {"输入", read},
        {"intput", read},
        {"input", read}
    };
    functions.at("取").worker = [](const Call& call, std::ostream&) { return fetch(call); };
    functions.at("执行").systemCommand = true;
    functions.at("取输出").systemCommand = true;
    functions.at("执行").worker = [](const Call& call, std::ostream& stream) { return runCommand(call, &stream); };
    functions.at("取输出").worker = [](const Call& call, std::ostream&) { return runCommand(call, nullptr); };
    registerDataFunctions(functions);
    registerMath(functions);
    registerRegex(functions);
    registerJson(functions);
    return functions;
}

void execute(const Node& program, std::ostream& output) {
    execute(program, output, standardBuiltins(std::cin, output));
}

} // namespace daoyu
