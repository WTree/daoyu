#include "lexer.hpp"

#include <unordered_set>
#include <utility>

namespace daoyu {
namespace {

int precedence(const Token& token) {
    if (token.kind != Kind::keyword && token.kind != Kind::symbol) return 0;
    const auto& op = token.text;
    if (op == "或") return 1;
    if (op == "合") return 2;
    if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") return 3;
    if (op == "+" || op == "-") return 4;
    if (op == "*" || op == "/" || op == "%") return 5;
    return 0;
}

class Parser {
    const std::vector<Token> tokens;
    std::size_t index = 0;

    const Token& current() const { return tokens[index]; }

    bool accept(Kind kind) {
        if (current().kind != kind) return false;
        ++index;
        return true;
    }

    bool accept(std::string_view text) {
        const auto& token = current();
        if (token.kind != Kind::keyword && token.kind != Kind::symbol) return false;
        if (token.text != text) return false;
        ++index;
        return true;
    }

    const Token& name() {
        const auto& token = current();
        if (token.kind == Kind::keyword) token.pos.fail("「" + token.text + "」是保留字");
        if (!accept(Kind::name)) token.pos.fail("这里需要一个名字");
        return token;
    }

    std::vector<Node> expressions() {
        std::vector<Node> result;
        do {
            result.push_back(expression());
        } while (accept(","));
        return result;
    }

    Node option() {
        const auto& label = name();
        if (!accept(":")) current().pos.fail("选项名后需要「:」");
        if (!accept("{")) current().pos.fail("选项需要用「{」和「}」包围");
        Node result{"选项", label.pos, label.text};
        if (accept("}")) return result;
        while (true) {
            const auto& key = current();
            if (!accept(Kind::name) && !accept(Kind::string)) key.pos.fail("这里需要字段名");
            if (!accept("->")) current().pos.fail("字段名后需要「->」");
            Node field{"字段", key.pos, key.text};
            field.children.push_back(expression());
            result.children.push_back(std::move(field));
            if (!accept(",")) break;
            if (accept("}")) return result;
        }
        if (!accept("}")) current().pos.fail("选项末尾需要「}」");
        return result;
    }

    Node call(const Token& function) {
        if (!accept("(")) current().pos.fail("调用时需要「(」");
        Node node{"调用", function.pos, function.text};
        if (!accept(")")) {
            bool hasOptions = false;
            do {
                const bool isOption = current().kind == Kind::name &&
                    tokens[index + 1].kind == Kind::symbol && tokens[index + 1].text == ":";
                if (isOption) {
                    hasOptions = true;
                    node.children.push_back(option());
                } else {
                    if (hasOptions) current().pos.fail("位置参数必须放在选项之前");
                    node.children.push_back(expression());
                }
            } while (accept(","));
            if (!accept(")")) current().pos.fail("实参末尾需要「)」");
        }
        return node;
    }

    Node prefix() {
        const auto& token = current();
        if (accept(Kind::number)) return {"数字", token.pos, token.text};
        if (accept(Kind::string)) return {"字符串", token.pos, token.text};
        if (accept("阳") || accept("阴") || accept("无")) return {token.text, token.pos, token.text};
        if (accept(Kind::name)) {
            if (current().kind == Kind::symbol && current().text == "(") return call(token);
            return {"读取", token.pos, token.text};
        }
        if (accept("(")) {
            Node inner = expression();
            if (!accept(")")) current().pos.fail("表达式末尾需要「)」");
            return inner;
        }
        if (accept("-") || accept("逆")) {
            Node unary{"一元", token.pos, token.text};
            unary.children.push_back(expression(token.text == "逆" ? 3 : 6));
            return unary;
        }
        token.pos.fail("这里需要表达式");
    }

    Node expression(int minimum = 1) {
        Node left = prefix();
        while (precedence(current()) >= minimum) {
            const auto& op = tokens[index++];
            Node binary{"二元", op.pos, op.text};
            binary.children.push_back(std::move(left));
            // Equal precedence binds to the left.
            binary.children.push_back(expression(precedence(op) + 1));
            left = std::move(binary);
        }
        return left;
    }

    Node block(bool inFunction) {
        if (!accept(":")) current().pos.fail("语句块前需要「:」");
        if (!accept(Kind::newline)) current().pos.fail("冒号后需要换行");
        if (!accept(Kind::indent)) current().pos.fail("请缩进下一行");
        Node body{"语句块", current().pos};
        while (!accept(Kind::dedent)) body.children.push_back(statement(inFunction));
        return body;
    }

    Node function(Position pos) {
        Node result{"敕", pos, name().text};
        Node params{"参数表", current().pos};
        if (accept("=")) {
            Node body{"表达式", current().pos};
            body.children.push_back(expression());
            if (!accept(Kind::newline)) current().pos.fail("语句末尾有多余内容");
            result.children.push_back(std::move(params));
            result.children.push_back(std::move(body));
            return result;
        }
        if (!accept("(")) current().pos.fail("函数名后需要「(」");
        if (!accept(")")) {
            std::unordered_set<std::string> seen;
            do {
                const auto& param = name();
                if (!seen.insert(param.text).second) param.pos.fail("参数「" + param.text + "」重复");
                params.children.push_back({"参数", param.pos, param.text});
            } while (accept(","));
            if (!accept(")")) current().pos.fail("参数表末尾需要「)」");
        }
        result.children.push_back(std::move(params));
        result.children.push_back(block(true));
        return result;
    }

    Node statement(bool inFunction) {
        const auto& start = current();
        Node node{start.text, start.pos};
        if (accept("敕")) {
            if (inFunction) start.pos.fail("请在函数外定义函数");
            return function(start.pos);
        }
        if (accept("判") || accept("周天")) {
            node.children.push_back(expression());
            node.children.push_back(block(inFunction));
            if (start.text == "判" && accept("否")) node.children.push_back(block(inFunction));
            return node;
        }
        if (accept("显") || accept("输出") || accept("print")) {
            node.kind = "显";
            if (start.text == "print" && accept("(")) {
                if (!accept(")")) {
                    node.children = expressions();
                    if (!accept(")")) current().pos.fail("print 末尾需要「)」");
                }
            } else {
                node.children = expressions();
            }
        } else if (accept("令")) {
            node.children.push_back(call(name()));
        } else if (accept("归")) {
            if (!inFunction) start.pos.fail("「归」只能用在函数内");
            node.children.push_back(expression());
        } else if (accept("气") || accept("炁") || start.kind == Kind::name) {
            if (start.kind == Kind::name) node.kind = "赋值";
            node.text = name().text;
            if (!accept("=")) current().pos.fail("变量名后需要「=」");
            node.children.push_back(expression());
        } else if (start.kind == Kind::indent) {
            start.pos.fail("这里不应缩进");
        } else if (accept("否")) {
            start.pos.fail("「否」需要对应的「判」");
        } else {
            start.pos.fail("无法以「" + start.text + "」开始语句");
        }
        if (!accept(Kind::newline)) current().pos.fail("语句末尾有多余内容");
        return node;
    }

public:
    explicit Parser(std::string_view source) : tokens(lex(source)) {}

    Node program() {
        Node root{"程序", {1, 1}};
        while (current().kind != Kind::end) root.children.push_back(statement(false));
        return root;
    }
};

} // namespace

Node parse(std::string_view source) {
    return Parser(source).program();
}

} // namespace daoyu
