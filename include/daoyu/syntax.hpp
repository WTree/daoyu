#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace daoyu {

struct Position {
    std::size_t line;
    std::size_t column;
    [[noreturn]] void fail(const std::string& message) const;
};

class Diagnostic : public std::runtime_error {
    Position pos;

public:
    Diagnostic(Position pos, const std::string& message);
    std::string render(std::string_view source) const;
};

struct Node {
    std::string kind;
    Position pos;
    std::string text{};
    std::vector<Node> children{};
};

Node parse(std::string_view source);

} // namespace daoyu
