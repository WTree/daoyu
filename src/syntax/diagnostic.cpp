#include "daoyu/syntax.hpp"

#include <stdexcept>

namespace daoyu {

void Position::fail(const std::string& message) const {
    throw std::runtime_error("第 " + std::to_string(line) + " 行，第 " +
                             std::to_string(column) + " 列：" + message);
}

} // namespace daoyu
