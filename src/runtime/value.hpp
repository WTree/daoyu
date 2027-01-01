#pragma once

#include "daoyu/runtime.hpp"

namespace daoyu {

bool truth(const Value& value);
Value number(const Node& node);
Value unary(const Node& node, const Value& operand);
Value binary(const Node& node, const Value& left, const Value& right);

} // namespace daoyu
