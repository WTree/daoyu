#include "lexer.hpp"

#include <unordered_set>
#include <utility>

namespace daoyu {

namespace {

const std::unordered_set<std::string> keywords{
    "敕", "令", "气", "炁", "判", "否", "周天", "归", "显", "输出", "print",
    "是", "无", "合", "或", "逆", "请", "从", "为", "import", "from", "as", "劫", "渡", "断", "续",
    "异步", "async", "衍", "等待", "wait", "待", "候", "def", "func", "try", "catch"
};

// Decode one line before scanning so source columns count characters, not bytes.
struct Line {
    std::string_view bytes;
    std::vector<char32_t> chars;
    std::vector<std::size_t> offsets;

    Line(std::string_view raw, std::size_t row) : bytes(raw) {
        for (std::size_t i = 0; i < bytes.size();) {
            offsets.push_back(i);
            const Position pos{row, chars.size() + 1};
            const unsigned char first = bytes[i++];
            if (first < 0x80) {
                chars.push_back(first);
                continue;
            }
            if (first < 0xc2 || first > 0xf4) pos.fail("无效的 UTF-8 编码");
            const int count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
            char32_t value = first & (0x3f >> count);
            for (int j = 0; j < count; ++j) {
                if (i == bytes.size()) pos.fail("UTF-8 字符不完整");
                const unsigned char next = bytes[i++];
                if ((next & 0xc0) != 0x80) pos.fail("无效的 UTF-8 编码");
                value = (value << 6) | (next & 0x3f);
            }
            if ((count == 2 && value < 0x800) || (count == 3 && value < 0x10000) ||
                (value >= 0xd800 && value <= 0xdfff) || value > 0x10ffff) {
                pos.fail("无效的 UTF-8 编码");
            }
            chars.push_back(value);
        }
        offsets.push_back(bytes.size());
    }

    char32_t at(std::size_t i) const { return i < chars.size() ? chars[i] : 0; }

    std::string slice(std::size_t start, std::size_t end) const {
        return std::string(bytes.substr(offsets[start], offsets[end] - offsets[start]));
    }
};

bool digit(char32_t ch) { return ch >= U'0' && ch <= U'9'; }

bool nameStart(char32_t ch) {
    return ch == U'_' || (ch >= U'a' && ch <= U'z') || (ch >= U'A' && ch <= U'Z') ||
           (ch >= 0x3400 && ch <= 0x4dbf) || (ch >= 0x4e00 && ch <= 0x9fff) ||
           (ch >= 0x20000 && ch <= 0x2ee5f) || (ch >= 0x30000 && ch <= 0x323af);
}

std::string scanString(const Line& line, std::size_t& i, Position pos) {
    const auto quote = line.at(i++);
    std::string value;
    while (i < line.chars.size()) {
        const auto ch = line.at(i++);
        if (ch == quote) return value;
        if (ch != U'\\') {
            value += line.slice(i - 1, i);
            continue;
        }
        if (i == line.chars.size()) break;
        switch (line.at(i++)) {
            case U'n': value += '\n'; break;
            case U'r': value += '\r'; break;
            case U't': value += '\t'; break;
            case U'\\': case U'"': case U'\'': value += line.slice(i - 1, i); break;
            default: Position{pos.line, i - 1}.fail("未知转义");
        }
    }
    pos.fail("字符串未闭合");
}

Token scan(const Line& line, std::size_t& i, Position pos) {
    const auto start = i;
    const auto ch = line.at(i);
    if (ch == U'"' || ch == U'\'') return {Kind::string, pos, scanString(line, i, pos)};
    if (nameStart(ch)) {
        while (nameStart(line.at(i)) || digit(line.at(i))) ++i;
        auto name = line.slice(start, i);
        if (name == "true" || name == "阳") name = "是";
        if (name == "false" || name == "阴") name = "否";
        if (name == "val") name = "炁";
        if (name == "var") name = "气";
        if (name == "return") name = "归";
        if (name == "异步" || name == "async") name = "衍";
        if (name == "等待" || name == "wait" || name == "候") name = "待";
        const auto kind = keywords.count(name) ? Kind::keyword : Kind::name;
        return {kind, pos, std::move(name)};
    }
    if (digit(ch)) {
        while (digit(line.at(i))) ++i;
        if (line.at(i) == U'.') {
            ++i;
            if (!digit(line.at(i))) Position{pos.line, i + 1}.fail("小数点后需要数字");
            while (digit(line.at(i))) ++i;
        }
        return {Kind::number, pos, line.slice(start, i)};
    }
    ++i;
    if (ch == U'-' && line.at(i) == U'>') {
        ++i;
    } else if (ch == U'=' || ch == U'<' || ch == U'>' || ch == U'!') {
        if (line.at(i) == U'=') ++i;
        else if (ch == U'!') pos.fail("不等用「!=」，取反用「逆」");
    } else if (std::u32string_view(U"+-*/%():,{}[].&").find(ch) == std::u32string_view::npos) {
        pos.fail("无法识别「" + line.slice(start, i) + "」");
    }
    return {Kind::symbol, pos, line.slice(start, i)};
}

void adjustIndent(std::vector<std::size_t>& levels, std::vector<Token>& tokens, Position pos) {
    const auto width = pos.column - 1;
    if (width > levels.back()) {
        levels.push_back(width);
        tokens.push_back({Kind::indent, pos});
    }
    while (width < levels.back()) {
        levels.pop_back();
        tokens.push_back({Kind::dedent, pos});
    }
    if (width != levels.back()) pos.fail("缩进没有对齐已有层级");
}

} // namespace

std::vector<Token> lex(std::string_view source) {
    if (source.substr(0, 3) == "\xef\xbb\xbf") source.remove_prefix(3);
    std::vector<Token> tokens;
    std::vector<std::size_t> levels{0};
    std::vector<Token> brackets;
    Position end{1, 1};
    for (std::size_t row = 1; ; ++row) {
        const auto split = source.find('\n');
        auto raw = source.substr(0, split);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        const Line line(raw, row);
        end = {row, line.chars.size() + 1};
        std::size_t i = 0;
        bool tab = false;
        while (line.at(i) == U' ' || line.at(i) == U'\t') {
            if (line.at(i) == U'\t') tab = true;
            ++i;
        }
        if (i < line.chars.size() && line.at(i) != U'#') {
            if (brackets.empty()) {
                if (tab) Position{row, i + 1}.fail("请用空格缩进");
                adjustIndent(levels, tokens, {row, i + 1});
            }
            while (i < line.chars.size() && line.at(i) != U'#') {
                if (line.at(i) == U' ' || line.at(i) == U'\t') {
                    ++i;
                    continue;
                }
                auto token = scan(line, i, {row, i + 1});
                if (token.kind == Kind::symbol && (token.text == "(" || token.text == "[")) {
                    brackets.push_back(token);
                } else if (token.kind == Kind::symbol && (token.text == ")" || token.text == "]")) {
                    if (brackets.empty()) token.pos.fail("多余的右括号「" + token.text + "」");
                    const auto& opening = brackets.back();
                    const std::string expected = opening.text == "(" ? ")" : "]";
                    if (token.text != expected) {
                        token.pos.fail("第 " + std::to_string(opening.pos.line) + " 行，第 " +
                            std::to_string(opening.pos.column) + " 列的「" + opening.text +
                            "」需要「" + expected + "」，实际遇到「" + token.text + "」");
                    }
                    brackets.pop_back();
                }
                tokens.push_back(std::move(token));
            }
            if (brackets.empty()) tokens.push_back({Kind::newline, {row, i + 1}});
        }
        if (split == std::string_view::npos) break;
        source.remove_prefix(split + 1);
    }
    if (!brackets.empty()) {
        const auto& opening = brackets.back();
        opening.pos.fail(opening.text == "(" ? "左括号未闭合，缺少「)」" : "数组或下标未闭合，缺少「]」");
    }
    adjustIndent(levels, tokens, {end.line, 1});
    tokens.push_back({Kind::end, end});
    return tokens;
}

} // namespace daoyu
