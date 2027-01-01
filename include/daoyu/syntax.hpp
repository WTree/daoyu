#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace daoyu {

struct Position {
    std::size_t line;
    std::size_t column;
    [[noreturn]] void fail(const std::string& message) const;
};

struct Node {
    std::string kind;
    Position pos;
    std::string text{};
    std::vector<Node> children{};
};

Node parse(std::string_view source);

} // namespace daoyu
