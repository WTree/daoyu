#include "check.hpp"
#include "daoyu/runtime.hpp"

#include <sstream>

int main(int argc, char** argv) {
    check(argc == 3, "expected source and plugin directories");
    std::ostringstream out;
    const auto run = [&](const std::string& source, const std::filesystem::path& directory) {
        daoyu::execute(daoyu::parse(source), out, {}, directory / "入口.法");
    };
    run(R"(请 计数
从 计数 请 加
炁 基数 = 10
敕 主():
    输出 计数.加(基数), 加(2)
)", argv[1]);
    check(out.str() == "初始化\n13 5\n", "module isolation, caching and entry point");
    out.str("");
    run(R"(import 计数 as counter
from 计数 import 加 as add
请 计数 为 计算
从 计数 请 加 为 求和
输出 counter.加(数 = 1), add(2), 计算.加(3), 求和(数 = 4)
)", argv[1]);
    check(out.str() == "初始化\n4 5 6 7\n", "aliases share one module instance");
    expectError([&] { run("import 计数 as counter\n输出 计数.加(1)", argv[1]); }, "未引入模块");
    expectError([&] { run("from 计数 import 加 as f\n从 计数 请 主 为 f", argv[1]); }, "已定义");
    expectError([&] { run("请 甲", argv[1]); }, "循环引入");
    expectError([&] { run("从 计数 请 无此函数", argv[1]); }, "没有函数");
    expectError([&] { run("请 无此库", argv[1]); }, "找不到模块");
    expectError([&] { run("输出 未引入.加(1)", argv[1]); }, "未引入模块");
    out.str("");
    run(R"(import 示例 as lib
from 示例 import 倍增 as twice
输出 twice(数 = 21), lib.回声(参数1 = "中文"), lib.回声(阳), lib.回声(无)
)", argv[2]);
    check(out.str() == "42 中文 阳 无\n", "plugin exports and value conversion");
    out.str("");
    daoyu::execute(daoyu::parse("import 示例\n输出 示例.倍增(21)\n"), out, {},
                   std::filesystem::path(argv[1]) / "入口.法", argv[2]);
    check(out.str() == "42\n", "native plugin directory fallback");
    expectError([&] { run("请 示例\n输出 示例.倍增(1.2)", argv[2]); }, "错误码 1");
    expectError([&] { run("请 示例\n输出 示例.倍增(9223372036854775808)", argv[2]); }, "64 位整数");
}
