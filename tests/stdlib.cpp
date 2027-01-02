#include "check.hpp"
#include "daoyu/interpreter.hpp"

#include <chrono>
#include <cmath>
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
    check(prompts.str() == "姓名：你好 小明\n一：二：三：甲 乙 丙\n名字 丁\n结束\n\n是 是\n",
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
    daoyu::execute(daoyu::parse(R"(输出 正则("编号42", "[0-9]+"), reg("abc", "^b"), 律(模式 = "^.$", 文本 = "道")
输出 律("甲乙", "^.$"), reg("道语", "\\p{Han}+"), 正则("", "^$")
)"), data);
    check(data.str() == "是 否 是\n否 是 是\n", "regex aliases, UTF-8 and named arguments");
    data.str("");
    daoyu::execute(daoyu::parse(R"dao(输出 律("甲12乙34", "\\d+", 查 = "全"), 正则("甲12乙34", "\\d+", 查 = "首")
输出 reg("甲12乙34", "\\d+", 换 = "*"), 律("道", "x", 查 = "首"), 律("道", "x", 查 = "全")
输出 律("甲乙", "(?=.)", 查 = "全"), reg("甲乙", "(.)", 换 = "$1$1")
)dao"), data);
    check(data.str() == "[\"12\", \"34\"] 12\n甲*乙* 无 []\n[\"\", \"\"] 甲甲乙乙\n", "regex search and replacement");
    expectError([&] { daoyu::execute(daoyu::parse(R"(输出 律("a", "a", 查 = "首", 换 = "b"))"), data); }, "只能指定一项");
    expectError([&] { daoyu::execute(daoyu::parse(R"(输出 律("a", "a", 查 = "多"))"), data); }, "查只能是");
    data.str("");
    daoyu::execute(daoyu::parse(R"(令 记录 = json('{"姓名":"小明","分数":[90,88],"有效":true,"备注":null}')
输出 类型(记录), 长度(记录), 记录["姓名"], 记录["分数"][-1], 记录["有效"], 记录["备注"]
输出 json(值 = 记录)
输出 json(字段 = {名字 -> "甲", 数 -> [1, 2]})
输出 json(文本 = "18446744073709551615")
)"), data);
    check(data.str() == "对象 4 小明 88 是 无\n{\"姓名\":\"小明\",\"分数\":[90,88],\"有效\":true,\"备注\":null}\n"
                        "{\"名字\":\"甲\",\"数\":[1,2]}\n18446744073709551615\n", "JSON round trip and object indexing");
    expectError([&] { daoyu::execute(daoyu::parse(R"(输出 json("{"))"), data); }, "解析失败");
    expectError([&] { daoyu::execute(daoyu::parse(R"(输出 json("{}")["缺失"])"), data); }, "没有字段");
    expectError([&] { daoyu::execute(daoyu::parse("输出 律(\"甲\", \"[\")"), data); }, "正则模式错误");
    expectError([&] { daoyu::execute(daoyu::parse("输出 reg(1, \"a\")"), data); }, "需要字符串");
    data.str("");
    daoyu::execute(daoyu::parse(R"(输出 整(" -008 "), 整(-3.9), 浮("+1.25"), 文(是), 类型("中文")
输出 长度("中文😀"), "中文😀"[-1], 去空白("　 你好 　")
输出 分割("甲,乙,,", ","), 追加([1], 2), [1] + [2]
渡:
    令 结果 = 取("不存在的文件.法")
劫:
    输出 "已恢复"
)"), data);
    check(data.str() == "-8 -3 1.25 是 字符串\n3 😀 你好\n[\"甲\", \"乙\", \"\", \"\"] [1, 2] [1, 2]\n已恢复\n",
          "conversion, Unicode, arrays and recovery");

    std::ostringstream out;
    daoyu::execute(daoyu::parse(R"(输出 分割(分隔符 = ",", 文本 = "甲,乙")
输出 追加(值 = 2, 数组 = [1]), 整(值 = "12")
输出 取(地址 = "最大公约数.法") == 取("最大公约数.法")
)"), out);
    check(out.str() == "[\"甲\", \"乙\"]\n[1, 2] 12\n是\n", "named built-ins");
    out.str("");
    daoyu::execute(daoyu::parse(R"(数组 a = [1]
令 副本 = a
a = 追加(值 = 2, 数组 = a)
令 p = &a
(*p)[0] = 3
a = 追加(a, a)
渡:
    a[0] = 1 / 0
劫:
    输出 副本, a
)"), out);
    check(out.str() == "[1] [3, 2, [3, 2]]\n", "array snapshots, self-append and failed assignment");
    out.str("");
    daoyu::execute(daoyu::parse(R"(令 池 = 线程池(丝 = 2)
令 甲 = 衍(池) 取("最大公约数.法")
令 乙 = 异步(池) 取("最大公约数.道")
输出 类型(池), 类型(甲), (待 甲) == (候 乙)
渡:
    输出 wait(async 取("不存在的文件.法"))
劫 错误:
    输出 "已捕获"
)"), out);
    check(out.str() == "线程池 任务 是\n已捕获\n", "worker results and failure recovery");
    out.str("");
    const auto start = std::chrono::steady_clock::now();
    daoyu::execute(daoyu::parse(R"(令 眠(毫秒 = 10)
令 蛰(0)
令 息(0)
令 休眠(0)
令 任务 = 衍 sleep(ms = 1)
输出 待 任务, 候 任务
)"), out);
    check(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(10), "sleep duration");
    check(out.str() == "无 无\n", "sleep aliases and asynchronous result");
    out.str("");
    daoyu::execute(daoyu::parse(R"(令 开始 = 今(格式 = "毫秒")
输出 长度(今()), 长度(此刻()), 长度(时()), 长度(now())
输出 此刻("毫秒") >= 开始, 类型(时(格式 = "毫秒"))
输出 长度(今(格式 = "yyyy-MM-dd")), 长度(时("HH:mm:ss")), 长度(此刻("yyyy年MM月dd日")), 长度(now(格式 = "yyyy-MM-dd"))
令 日期 = 今("yyyy-MM-dd")
输出 日期[4], 日期[7]
)"), out);
    check(out.str() == "23 23 23 23\n是 整数\n10 8 11 10\n- -\n", "local time and Unix milliseconds");
    out.str("");
    for (const std::string constructor : {"线程池", "threadPool"}) {
        for (const std::string parameter : {"丝", "容", "大小", "size"}) {
            daoyu::execute(daoyu::parse("输出 类型(" + constructor + "(" + parameter + " = 1))"), out);
        }
    }
    check(out.str() == "线程池\n线程池\n线程池\n线程池\n线程池\n线程池\n线程池\n线程池\n",
          "thread pool aliases");
    out.str("");
    daoyu::execute(daoyu::parse(R"(显 取("最大公约数.法") == 取("最大公约数.道"))"), out);
    check(out.str() == "是\n", "local file reading");
    const auto run = [&](const std::string& source) {
        daoyu::execute(daoyu::parse(source), out);
    };
    out.str("");
    run(R"(输出 abs(-18446744073709551616), sqrt(9), pow(y = 3, x = 2), ceil(-1.2), floor(-1.2)
输出 sin(0), cos(0), tan(0), asin(0), acos(1), atan(0), sinh(0), cosh(0), tanh(0)
输出 exp(0), log(1), log10(100), log2(8), erf(0), tgamma(5), fma(2, 3, 4)
令 n = nan()
输出 isnan(n), isfinite(n), n == n, n != n, isfinite(1), isinf(0), signbit(-0.0)
)");
    check(out.str() == "18446744073709551616 3.0 8.0 -1.0 -2.0\n"
                       "0.0 1.0 0.0 0.0 0.0 0.0 0.0 1.0 0.0\n"
                       "1.0 0.0 2.0 3.0 0.0 24.0 10.0\n是 否 否 是 是 否 是\n",
          "cmath functions, named arguments, exact integer abs and NaN");
    expectError([&] { run("输出 sqrt(-1)"); }, "定义域");
    expectError([&] { run("输出 log(0)"); }, "定义域");
    expectError([&] { run("输出 pow(2)"); }, "需要 2 个参数");
    expectError([&] { run("输出 sin(\"0\")"); }, "需要数字");
#if defined(__cpp_lib_math_special_functions) && __cpp_lib_math_special_functions >= 201603L
    out.str("");
    run("输出 cyl_bessel_j(0, 0), legendre(2, 0), comp_ellint_2(0), riemann_zeta(0)");
    check(out.str() == "1.0 -0.5 1.5707963267948966 -0.5\n", "C++17 math special functions");
#endif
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
    expectError([&] { run("令 池 = 线程池(0)"); }, "1 到 64");
    expectError([&] { run("令 眠(-1)"); }, "非负整数");
    expectError([&] { run("令 蛰(1.5)"); }, "非负整数");
    expectError([&] { run("令 息()"); }, "用法");
    expectError([&] { run("输出 今(格式 = \"YYYY-MM-DD\")"); }, "不支持格式符");
    expectError([&] { run("输出 今(格式 = \"\")"); }, "非空字符串");
    expectError([&] { run("令 sleep(9999999999999999999999999)"); }, "超出可计时范围");
    expectError([&] { run("令 池 = threadPool(丝 = 2, size = 3)"); }, "重复传入");
    expectError([&] { run("令 池 = 线程池(2, 容 = 3)"); }, "重复传入");
    expectError([&] { run("令 任务 = 衍(1) 取(\"文件\")"); }, "需要线程池");
#if defined(__unix__) || defined(__APPLE__)
    out.str("");
    run(R"(令 执行("printf", "%s", "a b; $HOME")
输出 取输出(参数 = ["%s", "中文"], 命令 = "printf")
)");
    check(out.str() == "a b; $HOME中文\n", "argument boundaries and captured stdout");
    expectError([&] { run("令 执行(\"false\")"); }, "退出码 1");
    expectError([&] { run("令 执行(\"/不存在的命令\")"); }, "无法执行");
    expectError([&] { run("令 执行(\"printf\", 1)"); }, "命令参数");
    auto restricted = daoyu::standardBuiltins();
    restricted.emplace("服务", [](const daoyu::Call& call) {
        const auto& handler = std::get<std::shared_ptr<const daoyu::ScriptFunction>>(call.arguments.at(0));
        return handler->invoke({});
    });
    restricted.at("服务").restrictCommands = true;
    const auto serve = [&](const std::string& code) {
        daoyu::execute(daoyu::parse(code), out, restricted);
    };
    expectError([&] { serve("敕 处理():\n    令 执行(\"printf\", \"blocked\")\n令 服务(处理)"); },
                "HTTP 服务禁止调用「执行」");
    expectError([&] { serve("敕 处理():\n    归 待 衍 取输出(\"printf\", \"blocked\")\n令 服务(处理)"); },
                "HTTP 服务禁止调用「取输出」");
    expectError([&] { serve("衍 敕 后台():\n    令 执行(\"printf\", \"blocked\")\n"
                            "敕 处理():\n    令 后台()\n令 服务(处理)"); },
                "HTTP 服务禁止调用「执行」");
    out.str("");
    serve("敕 处理():\n    归 1\n令 服务(处理)\n输出 取输出(\"printf\", \"ok\")");
    check(out.str() == "ok\n", "command access restored after service returns");
#endif
}
