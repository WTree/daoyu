#include "check.hpp"
#include "daoyu/syntax.hpp"

int main() {
    const auto program = daoyu::parse(R"(气 令牌 = 1 + 2 * 3
显 试(令牌, 参数: {
    a -> 2,
    "X-Key" -> "判 # 令",
})
)");
    const auto& sum = program.children.at(0).children.at(0);
    check(sum.text == "+" && sum.children.at(1).text == "*", "operator precedence");
    const auto& call = program.children.at(1).children.at(0);
    const auto& option = call.children.at(1);
    check(option.kind == "选项" && option.text == "参数", "generic option");
    check(option.children.at(0).pos.line == 3 && option.children.at(0).pos.column == 5, "field location");
    check(option.children.at(1).children.at(0).text == "判 # 令", "quoted text");
    expectError([] { daoyu::parse("显 试(参数: {a: 2})"); }, "需要「->」");
    expectError([] { daoyu::parse("显 试(参数: {}, 1)"); }, "位置参数");
    expectError([] { daoyu::parse("显 试(甲 = 1, 2)"); }, "位置参数");
    expectError([] { daoyu::parse("判 是:\n显 1"); }, "第 2 行，第 1 列");
    expectError([] { daoyu::parse("显 \"甲\" +"); }, "第 1 行，第 8 列");
    expectError([] { daoyu::parse("import 算术 as"); }, "需要一个名字");
    expectError([] { daoyu::parse("敕 主():\n    import 算术 as math"); }, "函数外引入");
    expectError([] { daoyu::parse("敕 主()"); }, "需要「:」");
    expectError([] { daoyu::parse("def x = 1"); }, "需要「(」");
    expectError([] { daoyu::parse("return 1"); }, "函数内");
    expectError([] { daoyu::parse("令 加(甲, 甲):\n    归 甲"); }, "重复");
    expectError([] { daoyu::parse("令 主():\n    令 内():\n        归 1"); }, "函数外定义");
    expectError([] { daoyu::parse("令 数组 = [1, 2"); }, "缺少「]」");
    expectError([] { daoyu::parse("输出 [1, 2)"); }, "实际遇到「)」");
    expectError([] { daoyu::parse("输出 数组[]"); }, "下标不能为空");
    expectError([] { daoyu::parse("输出 [1 2]"); }, "数组元素之间需要「,」");
    expectError([] { daoyu::parse("断"); }, "循环内");
    expectError([] { daoyu::parse("续"); }, "循环内");
    expectError([] { daoyu::parse("渡:\n    输出 1"); }, "同级");
    expectError([] { daoyu::parse("try:\n    print(1)"); }, "catch error:");
    expectError([] { daoyu::parse("catch error:\n    print(error)"); }, "需要对应");
    expectError([] { daoyu::parse("周天 是:\n    敕 试():\n        断"); }, "循环内");
    try {
        daoyu::parse("输出 [1, 2)");
    } catch (const daoyu::Diagnostic& error) {
        check(error.render("输出 [1, 2)").find("\n  输出 [1, 2)\n            ^") != std::string::npos,
              "source line and caret after Chinese characters");
    }
}
