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
    std::istringstream names("小明\n小红\n");
    std::ostringstream greeting;
    daoyu::execute(daoyu::parse(R"(敕 名字 = 输入(提示 = "姓名：")
输出 名字, 名字
输出 令 入()
)"), greeting, daoyu::standardBuiltins(names, greeting));
    check(greeting.str() == "姓名：小明 小明\n小红\n", "a received input is evaluated only once");
    std::ostringstream data;
    daoyu::execute(daoyu::parse(R"(输出 整(" -008 "), 整(-3.9), 浮("+1.25"), 文(阳), 类型("中文")
输出 长度("中文😀"), "中文😀"[-1], 去空白("　 你好 　")
输出 分割("甲,乙,,", ","), 追加([1], 2), [1] + [2]
渡:
    令 结果 = 取("不存在的文件.法")
劫:
    输出 "已恢复"
)"), data);
    check(data.str() == "-8 -3 1.25 阳 字符串\n3 😀 你好\n[\"甲\", \"乙\", \"\", \"\"] [1, 2] [1, 2]\n已恢复\n",
          "conversion, Unicode, arrays and recovery");

    std::ostringstream out;
    daoyu::execute(daoyu::parse(R"(输出 分割(分隔符 = ",", 文本 = "甲,乙")
输出 追加(值 = 2, 数组 = [1]), 整(值 = "12")
输出 取(地址 = "最大公约数.法") == 取("最大公约数.法")
)"), out);
    check(out.str() == "[\"甲\", \"乙\"]\n[1, 2] 12\n阳\n", "named built-ins");
    out.str("");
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
    expectError([&] { run(R"(显 取("http://localhost", 未知: {}))"); }, "选项应为");
    expectError([&] { run(R"(显 取("http://localhost", 方法: "DELETE"))"); }, "只支持 GET 和 POST");
    expectError([&] { run(R"(显 取("http://localhost", 方法: "GET", 正文: "a"))"); }, "需要指定方法");
    expectError([&] { run(R"(显 取("http://localhost", 表单: {a -> 1}))"); }, "需要指定方法");
    expectError([&] { run(R"(显 取("http://localhost", 方法: "POST", 表单: {}, 正文: ""))"); }, "只能指定一种");
    expectError([&] { run(R"(显 取("http://localhost", 方法: "POST", method: "GET"))"); }, "重复");
    expectError([&] { run(R"(显 取(方法 = "POST", 地址 = "http://localhost", 表单 = {}, 正文 = ""))"); }, "只能指定一种");
    expectError([&] { run(R"(显 取("http://localhost", 方法: "POST", 正文: 1))"); }, "正文需要字符串");
    expectError([&] { run(R"(显 取("http://localhost", 参数: "a=1"))"); }, "键 -> 值");
    expectError([&] { run(R"(显 取("最大公约数.法", 方法: "POST"))"); }, "只适用于 HTTP");
    expectError([&] { run("输出 整(\"1.5\")"); }, "转换为整数");
    expectError([&] { run("输出 浮(\"+-2\")"); }, "有限浮点数");
    expectError([&] { run("输出 浮(\"NaN\")"); }, "有限浮点数");
    expectError([&] { run("输出 分割(\"甲\", \"\")"); }, "分隔符不能为空");
    expectError([&] { run("令 存(\".\", \"内容\")"); }, "普通文件");
#if defined(__unix__) || defined(__APPLE__)
    out.str("");
    run(R"(令 执行("printf", "%s", "a b; $HOME")
输出 取输出(参数 = ["%s", "中文"], 命令 = "printf")
)");
    check(out.str() == "a b; $HOME中文\n", "argument boundaries and captured stdout");
    expectError([&] { run("令 执行(\"false\")"); }, "退出码 1");
    expectError([&] { run("令 执行(\"/不存在的命令\")"); }, "无法执行");
    expectError([&] { run("令 执行(\"printf\", 1)"); }, "命令参数");
#endif
}
