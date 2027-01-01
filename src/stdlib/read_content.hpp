#pragma once

#include "daoyu/syntax.hpp"

namespace daoyu {

struct Header {
    std::string name;
    std::string value;
    Position pos;
};

std::string readContent(const std::string& address, Position pos, const std::vector<Header>& headers);

} // namespace daoyu
