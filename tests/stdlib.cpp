#include "check.hpp"
#include "daoyu/interpreter.hpp"

#include <sstream>

int main() {
    std::istringstream input("小明\r\n甲\n乙\n丙\n丁\n\n");
    std::ostringstream prompts;
    const auto functions = daoyu::standardBuiltins(input, prompts);
    daoyu::execute(daoyu::parse(R"(敕 问候(名字):
    输出 "你好", 名字
令 问候(纳("姓名："))
显 输入("一："), intput("二："), input("三：")
print("名字", 入())
print "结束"
print()
显 纳() == "", 纳() == 无
)"), prompts, functions);
    check(prompts.str() == "姓名：你好 小明\n一：二：三：甲 乙 丙\n名字 丁\n结束\n\n阳 阳\n",
          "input and output aliases, empty line and EOF");
    expectError([&] { daoyu::execute(daoyu::parse("显 纳(1)"), prompts, functions); }, "提示需要是字符串");

    std::ostringstream out;
    daoyu::execute(daoyu::parse(R"(显 取("最大公约数.法") == 取("最大公约数.道"))"), out);
    check(out.str() == "阳\n", "local file reading");
    const auto run = [&](const std::string& source) {
        daoyu::execute(daoyu::parse(source), out);
    };
    for (const std::string name : {"首", "请求头", "header"}) {
        expectError([&] { run("显 取(\"最大公约数.法\", " + name + ": {a -> 2})"); }, "只适用于 HTTP");
    }
    expectError([&] { run(R"(显 取("http://localhost", 首: {a -> 2, A -> 3}))"); }, "名称重复");
    expectError([&] { run(R"(显 取("http://localhost", header: {a -> "x\ny"}))"); }, "控制字符");
    expectError([&] { run(R"(显 取("http://localhost", 首: {}, header: {}))"); }, "只能指定一次");
    expectError([&] { run(R"(显 取("http://localhost", 参数: {}))"); }, "选项应为");
}
