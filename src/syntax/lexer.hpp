#pragma once

#include "daoyu/syntax.hpp"

namespace daoyu {

enum class Kind { name, keyword, number, string, symbol, newline, indent, dedent, end };

struct Token {
    Kind kind;
    Position pos;
    std::string text{};
};

std::vector<Token> lex(std::string_view source);

} // namespace daoyu
