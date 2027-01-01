#include "check.hpp"
#include "daoyu/runtime.hpp"

#include <sstream>

int main() {
    daoyu::Builtins functions;
    functions.emplace("试", [](const daoyu::Call& call) -> daoyu::Value {
        check(call.arguments.size() == 1 && call.options.size() == 1, "argument groups");
        const auto& option = call.options.at(0);
        check(option.name == "参数" && option.fields.at(0).name == "a", "named field");
        return daoyu::display(call.arguments.at(0)) + daoyu::display(option.fields.at(0).value);
    });
    const auto program = daoyu::parse(R"(敕 阶乘(n):
    判 n <= 1:
        归 1
    归 n * 阶乘(n - 1)
敕 主():
    气 数 = 0
    周天 数 < 3:
        数 = 数 + 1
    显 试("结果", 参数: {a -> 阶乘(数)}), 阳 或 未定义
令 主()
)");
    std::ostringstream out;
    daoyu::execute(program, out, functions);
    daoyu::execute(program, out, functions);
    check(out.str() == "结果6 阳\n结果6 阳\n", "independent scopes and builtin calls");
    std::ostringstream entry;
    daoyu::execute(daoyu::parse("敕 主():\n    显 数\n气 数 = 5"), entry, {});
    daoyu::execute(daoyu::parse("敕 主():\n    显 6\n令 主()"), entry, {});
    daoyu::execute(daoyu::parse("敕 主():\n    显 7\n敕 启():\n    令 主()\n令 启()"), entry, {});
    daoyu::execute(daoyu::parse("敕 主(n):\n    显 n"), entry, {});
    check(entry.str() == "5\n6\n7\n", "automatic entry after initialization, without duplicate calls");
    std::ostringstream shorthand;
    daoyu::execute(daoyu::parse(R"(气 甲 = 1
敕 数 = 甲 + 1
显 数
甲 = 4
显 数(), 数
令 数()
敕 未用 = 未定义
)"), shorthand, {});
    check(shorthand.str() == "2\n5 5\n", "deferred expression function");
    expectError([&] { daoyu::execute(daoyu::parse("敕 数 = 数\n显 数"), out, {}); }, "递归层数过深");
    expectError([&] { daoyu::execute(program, out, {}); }, "未定义函数「试」");
    expectError([&] { daoyu::execute(daoyu::parse("敕 试():\n    归 无"), out, functions); }, "已定义");
    expectError([&] { daoyu::execute(daoyu::parse("炁 数 = 1\n数 = 2"), out, functions); }, "常量");
}
