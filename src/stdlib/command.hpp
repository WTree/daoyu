#pragma once

#include "daoyu/runtime.hpp"

namespace daoyu {

Value runCommand(const Call& call, std::ostream* output);

} // namespace daoyu
