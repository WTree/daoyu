#pragma once

#include "daoyu/runtime.hpp"

namespace daoyu {

void registerDataFunctions(Builtins& functions);
Value store(const Call& call);

} // namespace daoyu
