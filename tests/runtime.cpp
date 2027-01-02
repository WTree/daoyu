#include "check.hpp"
#include "daoyu/runtime.hpp"

#include <sstream>

int main() {
    daoyu::Builtins functions;
    functions.emplace("选项值", [](const daoyu::Call& call) {
        return call.options.at(0).value.value();
    });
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
    显 试("结果", 参数: {a -> 阶乘(数)}), 是 或 未定义
令 主()
)");
    std::ostringstream out;
    daoyu::execute(daoyu::parse(R"(敕 标记(数):
    输出 数
    归 数
敕 减(甲, 乙):
    归 甲 - 乙
输出 减(乙 = 标记(2), 甲 = 标记(8)), 减(8, 乙 = 2)
输出 试(参数1 = "值", 参数: {a -> 3})
)"), out, functions);
    check(out.str() == "2\n8\n6 6\n值3\n", "named arguments and source order");
    out.str("");
    const std::string subtract = "敕 减(甲, 乙):\n    归 甲 - 乙\n";
    expectError([&] { daoyu::execute(daoyu::parse(subtract + "输出 减(乙 = 2)"), out, {}); }, "缺少参数「甲」");
    expectError([&] { daoyu::execute(daoyu::parse(subtract + "输出 减(1, 甲 = 2)"), out, {}); }, "重复传入");
    expectError([&] { daoyu::execute(daoyu::parse(subtract + "输出 减(错误 = 3)"), out, {}); }, "没有参数");
    daoyu::execute(daoyu::parse("输出 选项值(值: 1 + 2)"), out, functions);
    check(out.str() == "3\n", "scalar option expression");
    out.str("");
    daoyu::execute(program, out, functions);
    daoyu::execute(program, out, functions);
    check(out.str() == "结果6 是\n结果6 是\n", "independent scopes and builtin calls");
    std::ostringstream entry;
    daoyu::execute(daoyu::parse("敕 主():\n    显 数\n气 数 = 5"), entry, {});
    daoyu::execute(daoyu::parse("敕 主():\n    显 6\n令 主()"), entry, {});
    daoyu::execute(daoyu::parse("敕 主():\n    显 7\n敕 启():\n    令 主()\n令 启()"), entry, {});
    daoyu::execute(daoyu::parse("敕 主(n):\n    显 n"), entry, {});
    check(entry.str() == "5\n6\n7\n", "automatic entry after initialization, without duplicate calls");
    std::ostringstream definitions;
    daoyu::execute(daoyu::parse(R"(令 甲 = 1
敕 数 = 甲 + 1
显 数
甲 = 4
输出 数
令 加(甲, 乙):
    敕 和 = 甲 + 乙
    归 和
敕 结果 = 加(数, 甲)
输出 结果
)"), definitions, {});
    check(definitions.str() == "2\n2\n6\n", "equivalent definitions and eager assignment");
    std::ostringstream aliases;
    daoyu::execute(daoyu::parse(R"(val base = 3
var value = 2
def add(a, b):
    return a + b
func double(n):
    return add(n, n)
async def get(n):
    return double(n)
value = add(value, base)
var task = get(value)
print(value, wait(task), base)
)"), aliases, {});
    check(aliases.str() == "5 10 3\n", "English declarations, calls and return");
    expectError([&] { daoyu::execute(daoyu::parse("val x = 1\nx = 2"), out, {}); }, "常量");
    std::ostringstream tasks;
    daoyu::execute(daoyu::parse(R"(async 敕 加(甲, 乙):
    归 甲 + 乙
衍 敕 倍增(数):
    归 加(数, 数)
异步 敕 报数(数):
    输出 数
令 甲 = 倍增(21)
令 乙 = async 加(乙 = 2, 甲 = 3)
输出 待 甲, 候 甲, 等待 乙, wait(乙)
令 报数(8)
)"), tasks, {});
    check(tasks.str() == "42 42 5 5\n8\n", "async declarations, nested task and aliases");
    expectError([&] { daoyu::execute(daoyu::parse("输出 待 1"), out, {}); }, "需要异步任务");
    expectError([&] { daoyu::execute(daoyu::parse("衍 敕 循环():\n    归 待 任务\n令 任务 = 循环()\n待 任务"), out, {}); },
                "任务循环等待");
    std::ostringstream received;
    daoyu::execute(daoyu::parse(R"(敕 加一(n):
    归 n + 1
敕 计算(n):
    令 结果 = 加一(n)
    归 令 加一(结果)
令 数 = 3
令 数 = 计算(数)
输出 数, 令 加一(数)
令 加一(数)
)"), received, {});
    check(received.str() == "5 6\n", "binding, expression calls and unused results");
    std::ostringstream boundaries;
    daoyu::execute(daoyu::parse(R"(敕 求和(a, b, c, d, e):
    令 p = &e
    *p = e + 1
    归 a + b + c + d + e
输出 求和(1, 2, 3, 4, 5), 求和(e = 5, a = 1, b = 2, c = 3, d = 4)
令 文本 = "甲"
令 副本 = 文本
令 地址 = &文本
文本 = 文本 + "乙"
输出 副本, *地址
输出 0 / -2, 9007199254740993 / 3 == 3002399751580331, 18446744073709551616
)"), boundaries, {});
    check(boundaries.str() == "16 16\n甲 甲乙\n0.0 是 18446744073709551616\n",
          "frame overflow, string aliasing and integer precision");
    std::ostringstream slots;
    daoyu::execute(daoyu::parse(R"(敕 修改(数):
    令 地址 = &数
    数 = 数 + 1
    *地址 = *地址 + 1
    归 [数, 地址 == &数]
衍 敕 延后(数):
    归 修改(数)
令 数 = 5
令 任务 = 延后(数)
输出 修改(数), 待 任务, 数
)"), slots, {});
    check(slots.str() == "[7, 是] [7, 是] 5\n", "addressed parameters and independent async frames");
    std::ostringstream integers;
    daoyu::execute(daoyu::parse(R"(敕 乘(数):
    归 数 * 2
敕 选择(数):
    判 数 < 0:
        归 乘(数)
    否:
        归 数 + 1
输出 选择(-2), 选择(2), 选择(9223372036854775807)
令 i = 0
令 大 = 9223372036854775806
周天 i < 3:
    i = i + 1
    大 = 大 + 1
输出 i, 大
敕 比较(数):
    归 数 < 2
输出 比较(1), 选择(1.5)
)"), integers, {});
    check(integers.str() == "-4 3 9223372036854775808\n3 9223372036854775809\n是 2.5\n",
          "integer program overflow, replay and dynamic types");
    expectError([&] { daoyu::execute(daoyu::parse("敕 函(n):\n    归 &n\n输出 *函(1)"), out, {}); },
                "引用已失效");
    std::ostringstream flow;
    daoyu::execute(daoyu::parse(R"(输出 [true, false, 阳, 阴]
判 否:
    输出 "错误"
否:
    输出 true
)"), flow, {});
    check(flow.str() == "[是, 否, 是, 否]\n是\n", "boolean aliases and else branch");
    flow.str("");
    daoyu::execute(daoyu::parse(R"(敕 中间():
    输出 "一次"
    归 2
输出 1 < 中间() <= 2, 3 < 2 < 未定义, 1 == 1 != 3
令 i = 0
周天 i < 3:
    i = i + 1
    周天 是:
        判 i == 2:
            断
        输出 i
        断
    渡:
        判 i == 2:
            劫 "跳过"
    劫 错误:
        续
    输出 "完成"
敕 取空():
    渡:
        归 无
    劫:
        归 1
输出 取空()
)"), flow, {});
    check(flow.str() == "一次\n是 否 是\n1\n完成\n3\n完成\n无\n", "comparison chains and nested control flow");
    daoyu::execute(daoyu::parse(R"(敕 失败():
    劫 "自定义错误"
令 i = 0
周天 i < 300:
    i = i + 1
    渡:
        令 失败()
    劫 错误:
        续
输出 i, 错误
)"), flow, {});
    check(flow.str().find("300 第 2 行，第 5 列：自定义错误") != std::string::npos, "recovered call depth");
    std::ostringstream catches;
    daoyu::execute(daoyu::parse(R"(try:
    劫 "英文错误"
catch error:
    print(error)
渡:
    劫 "混用"
catch:
    print("已捕获")
try:
    print(1)
劫 错误:
    print(错误)
)"), catches, {});
    check(catches.str() == "第 2 行，第 5 列：英文错误\n已捕获\n1\n", "English and mixed try/catch");
    std::ostringstream arrays;
    daoyu::execute(daoyu::parse(R"(令 数组 = [
    1, [2, 3], "小明",
]
敕 副本 = 数组
数组[1][0] = 9
输出 数组, 副本[1][0], [], 逆 [], 数组 == [1, [9, 3], "小明"]
输出 [1, 2][1] * 3, [1] != [2]
)"), arrays, {});
    check(arrays.str() == "[1, [9, 3], \"小明\"] 2 [] 是 是\n6 是\n", "arrays and indexed assignments");
    expectError([&] { daoyu::execute(daoyu::parse("输出 [1][5]"), out, {}); }, "下标为 5，数组长度为 1");
    expectError([&] { daoyu::execute(daoyu::parse("输出 [1][1.5]"), out, {}); }, "下标需要整数");
    expectError([&] { daoyu::execute(daoyu::parse("炁 数组 = [1]\n数组[0] = 2"), out, {}); }, "常量");
    std::ostringstream references;
    daoyu::execute(daoyu::parse(R"(数组 a = []
令 p = &a
令 b = [1, 2]
输出 &a == p, &b == p, *p
*p = b
(*p)[-1] = 9
输出 a, b, a[-1], -a[0], 5 - 2
令 a = [[3, 4]]
(*p)[0][-2] = 8
输出 *p
)"), references, {});
    check(references.str() == "是 否 []\n[1, 9] [1, 2] 9 -1 3\n[[8, 4]]\n", "reference identity and updates");
    expectError([&] { daoyu::execute(daoyu::parse("数组 a = []\n令 p = &a\n*p = 1"), out, {}); }, "需要数组值");
    expectError([&] { daoyu::execute(daoyu::parse("炁 a = [1]\n令 p = &a\n(*p)[0] = 2"), out, {}); }, "常量");
    expectError([&] { daoyu::execute(daoyu::parse("敕 函():\n    令 a = []\n    归 &a\n输出 *函()"), out, {}); }, "引用已失效");
    expectError([&] { daoyu::execute(daoyu::parse("输出 [1][-2]"), out, {}); }, "下标为 -2");
    expectError([&] { daoyu::execute(daoyu::parse("炁 数 = 1\n令 数 = 2"), out, {}); }, "常量");
    expectError([&] { daoyu::execute(daoyu::parse("炁 数 = 1\n敕 数 = 2"), out, {}); }, "常量");
    expectError([&] { daoyu::execute(daoyu::parse("敕 数 = 数"), out, {}); }, "未定义变量");
    expectError([&] { daoyu::execute(program, out, {}); }, "未定义函数「试」");
    expectError([&] { daoyu::execute(daoyu::parse("敕 试():\n    归 无"), out, functions); }, "已定义");
    expectError([&] { daoyu::execute(daoyu::parse("炁 数 = 1\n数 = 2"), out, functions); }, "常量");
}
