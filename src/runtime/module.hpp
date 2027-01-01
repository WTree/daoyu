#pragma once

#include "daoyu/runtime.hpp"

namespace daoyu {

std::filesystem::path findModule(const std::filesystem::path& directory,
                                 const std::filesystem::path& library, const Node& request);
Builtins loadPlugin(const std::filesystem::path& path, Position pos);

} // namespace daoyu
