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
        const bool named = accept("=");
        if (!named && !accept(":")) current().pos.fail("参数名后需要「=」或「:」");
        Node result{named ? "命名参数" : "选项", label.pos, label.text};
        if (!accept("{")) {
            result.children.push_back(expression());
            return result;
        }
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
        Node node{"调用", function.pos, function.text};
        if (accept(".")) node.text += "." + name().text;
        if (!accept("(")) current().pos.fail("调用时需要「(」");
        if (!accept(")")) {
            bool hasOptions = false;
            do {
                const bool isOption = current().kind == Kind::name &&
                    tokens[index + 1].kind == Kind::symbol &&
                    (tokens[index + 1].text == ":" || tokens[index + 1].text == "=");
                if (isOption) {
                    hasOptions = true;
                    node.children.push_back(option());
                } else {
                    if (hasOptions) current().pos.fail("位置参数必须放在选项或命名参数之前");
                    node.children.push_back(expression());
                }
            } while (accept(","));
            if (!accept(")")) current().pos.fail("实参末尾需要「)」");
        }
        return node;
    }

    Node asyncCall(Position pos) {
        Node task{"衍", pos};
        if (accept("(")) {
            task.children.push_back(expression());
            if (!accept(")")) current().pos.fail("线程池表达式后需要「)」");
        }
        task.children.push_back(call(name()));
        return task;
    }

    Node prefix() {
        const auto& token = current();
        if (accept("[")) {
            Node array{"数组", token.pos};
            if (accept("]")) return array;
            do {
                array.children.push_back(expression());
                if (accept("]")) return array;
                if (!accept(",")) current().pos.fail("数组元素之间需要「,」，数组末尾需要「]」");
            } while (!accept("]"));
            return array;
        }
        if (accept(Kind::number)) return {"数字", token.pos, token.text};
        if (accept(Kind::string)) return {"字符串", token.pos, token.text};
        if (accept("是") || accept("否") || accept("无")) return {token.text, token.pos, token.text};
        if (accept("令")) return call(name());
        if (accept("衍")) return asyncCall(token.pos);
        if (accept("待")) {
            Node wait{"待", token.pos};
            wait.children.push_back(expression(6));
            return wait;
        }
        if (accept("&")) return {"取址", token.pos, name().text};
        if (accept("*")) {
            Node dereference{"解引用", token.pos};
            dereference.children.push_back(expression(6));
            return dereference;
        }
        if (accept(Kind::name)) {
            if (current().kind == Kind::symbol && (current().text == "(" || current().text == ".")) {
                return call(token);
            }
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
        if (token.kind == Kind::newline) token.pos.fail("行末缺少表达式，请补上值或函数调用");
        token.pos.fail("这里需要表达式，实际遇到「" + token.text + "」");
    }

    Node subscript(Node base) {
        while (accept("[")) {
            Node access{"下标", tokens[index - 1].pos};
            access.children.push_back(std::move(base));
            if (accept("]")) access.pos.fail("下标不能为空，请在「[]」内写整数表达式");
            access.children.push_back(expression());
            if (!accept("]")) current().pos.fail("下标末尾需要「]」");
            base = std::move(access);
        }
        return base;
    }

    Node expression(int minimum = 1) {
        Node left = subscript(prefix());
        while (precedence(current()) >= minimum) {
            if (precedence(current()) == 3) {
                Node chain{"比较链", current().pos};
                chain.children.push_back(std::move(left));
                do {
                    const auto& op = tokens[index++];
                    Node part{"比较", op.pos, op.text};
                    part.children.push_back(expression(4));
                    chain.children.push_back(std::move(part));
                } while (precedence(current()) == 3);
                if (chain.children.size() == 2) {
                    auto& part = chain.children[1];
                    left = {"二元", part.pos, part.text};
                    left.children.push_back(std::move(chain.children[0]));
                    left.children.push_back(std::move(part.children[0]));
                } else {
                    left = std::move(chain);
                }
                continue;
            }
            const auto& op = tokens[index++];
            Node binary{"二元", op.pos, op.text};
            binary.children.push_back(std::move(left));
            // Equal precedence binds to the left.
            binary.children.push_back(expression(precedence(op) + 1));
            left = std::move(binary);
        }
        return left;
    }

    Node block(bool inFunction, bool inLoop) {
        if (!accept(":")) current().pos.fail("语句块前需要「:」");
        if (!accept(Kind::newline)) current().pos.fail("冒号后需要换行");
        if (!accept(Kind::indent)) current().pos.fail("请缩进下一行");
        Node body{"语句块", current().pos};
        while (!accept(Kind::dedent)) body.children.push_back(statement(inFunction, inLoop));
        return body;
    }

    bool hasFunctionBody() const {
        if (current().kind != Kind::symbol || current().text != "(") return false;
        for (std::size_t i = index + 1; tokens[i].kind != Kind::newline && tokens[i].kind != Kind::end; ++i) {
            if (tokens[i].kind == Kind::symbol && tokens[i].text == ")" &&
                tokens[i + 1].kind == Kind::symbol && tokens[i + 1].text == ":") return true;
        }
        return false;
    }

    Node function(Position pos, const Token& functionName) {
        Node result{"敕", pos, functionName.text};
        Node params{"参数表", current().pos};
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
        result.children.push_back(block(true, false));
        return result;
    }

    Node statement(bool inFunction, bool inLoop) {
        const auto& start = current();
        Node node{start.text, start.pos};
        if (accept("判") || accept("周天")) {
            node.children.push_back(expression());
            node.children.push_back(block(inFunction, inLoop || start.text == "周天"));
            if (start.text == "判" && accept("否")) node.children.push_back(block(inFunction, inLoop));
            return node;
        }
        if (accept("渡") || accept("try")) {
            node.kind = "渡";
            node.children.push_back(block(inFunction, inLoop));
            if (!accept("劫") && !accept("catch")) {
                current().pos.fail("「" + start.text + "」后需要同级的「劫:」或「catch error:」");
            }
            if (current().kind == Kind::name) node.text = name().text;
            else node.text.clear();
            node.children.push_back(block(inFunction, inLoop));
            return node;
        }
        if (accept("衍")) {
            if (accept("敕") || accept("令") || accept("def") || accept("func")) {
                if (inFunction) start.pos.fail("请在函数外定义异步函数");
                auto definition = function(start.pos, name());
                definition.kind = "异步函数";
                return definition;
            }
            node.children.push_back(asyncCall(start.pos));
        } else if (accept("待")) {
            node.children.push_back(expression(6));
        } else if (accept("断") || accept("续")) {
            if (!inLoop) start.pos.fail("「" + start.text + "」只能在「周天」循环内使用");
        } else if (accept("catch")) {
            start.pos.fail("「catch」需要对应的「try」或「渡」");
        } else if (accept("劫")) {
            if (current().kind == Kind::symbol && current().text == ":") start.pos.fail("「劫」需要对应的「渡」");
            node.children.push_back(expression());
        } else if (accept("请") || accept("import") || accept("从") || accept("from")) {
            if (inFunction) start.pos.fail("请在函数外引入模块");
            node.kind = "请";
            node.text = name().text;
            if (start.text == "从" || start.text == "from") {
                if (!accept("请") && !accept("import")) current().pos.fail("模块名后需要「请」或「import」");
                const auto& member = name();
                node.children.push_back({"函数名", member.pos, member.text});
            }
            if (accept("为") || accept("as")) {
                const auto& alias = name();
                node.children.push_back({"别名", alias.pos, alias.text});
            }
        } else if (accept("显") || accept("输出") || accept("print")) {
            node.kind = "显";
            if (start.text == "print" && accept("(")) {
                if (!accept(")")) {
                    node.children = expressions();
                    if (!accept(")")) current().pos.fail("print 末尾需要「)」");
                }
            } else {
                node.children = expressions();
            }
        } else if (accept("def") || accept("func")) {
            if (inFunction) start.pos.fail("请在函数外定义函数");
            return function(start.pos, name());
        } else if (accept("敕") || accept("令")) {
            const auto& target = name();
            if (accept("=")) {
                node.kind = "气";
                node.text = target.text;
                node.children.push_back(expression());
            } else if (start.text == "敕" || hasFunctionBody()) {
                if (inFunction) start.pos.fail("请在函数外定义函数");
                return function(start.pos, target);
            } else {
                node.children.push_back(call(target));
            }
        } else if (accept("归")) {
            if (!inFunction) start.pos.fail("「归」只能用在函数内");
            node.children.push_back(expression());
        } else if (accept("*") || accept("(")) {
            if (start.text == "*") {
                node.kind = "引用赋值";
                node.children.push_back(expression(6));
            } else {
                if (!accept("*")) current().pos.fail("引用下标赋值请写「(*引用)[下标] = 值」");
                Node base{"解引用", tokens[index - 1].pos};
                base.children.push_back(expression(6));
                if (!accept(")")) current().pos.fail("引用后需要「)」");
                node.kind = "引用下标赋值";
                node.children.push_back(subscript(std::move(base)));
                if (node.children.front().kind != "下标") current().pos.fail("请写「*引用 = 值」或「(*引用)[下标] = 值」");
            }
            if (!accept("=")) current().pos.fail("引用赋值需要「=」");
            node.children.push_back(expression());
        } else if (start.kind == Kind::name && start.text == "数组" && tokens[index + 1].kind == Kind::name) {
            ++index;
            node.kind = "数组声明";
            node.text = name().text;
            if (!accept("=")) current().pos.fail("数组名后需要「=」");
            node.children.push_back(expression());
        } else if (accept("气") || accept("炁") || start.kind == Kind::name) {
            if (start.kind == Kind::name) node.kind = "赋值";
            node.text = name().text;
            if (node.kind == "赋值" && current().kind == Kind::symbol && current().text == "[") {
                node.kind = "下标赋值";
                node.children.push_back(subscript({"读取", start.pos, start.text}));
            }
            if (!accept("=")) current().pos.fail("变量名后需要「=」");
            node.children.push_back(expression());
        } else if (start.kind == Kind::indent) {
            start.pos.fail("这里不应缩进");
        } else if (accept("否")) {
            start.pos.fail("「否」需要对应的「判」");
        } else {
            start.pos.fail("无法以「" + start.text + "」开始语句");
        }
        if (!accept(Kind::newline)) current().pos.fail("语句末尾有多余内容「" + current().text + "」");
        return node;
    }

public:
    explicit Parser(std::string_view source) : tokens(lex(source)) {}

    Node program() {
        Node root{"程序", {1, 1}};
        while (current().kind != Kind::end) root.children.push_back(statement(false, false));
        return root;
    }
};

} // namespace

Node parse(std::string_view source) {
    return Parser(source).program();
}

} // namespace daoyu
