#pragma once

#include "runtime.hpp"

namespace daoyu {

Builtins standardBuiltins();
// The streams must outlive the returned functions.
Builtins standardBuiltins(std::istream& input, std::ostream& output);
void execute(const Node& program, std::ostream& output);

} // namespace daoyu
