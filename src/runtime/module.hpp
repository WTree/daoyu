#pragma once

#include "daoyu/runtime.hpp"
#include "daoyu/plugin_v2.h"

namespace daoyu {

std::filesystem::path findModule(const std::filesystem::path& directory,
                                 const std::filesystem::path& library,
                                 const std::filesystem::path& pluginDirectory, const Node& request);
Builtins loadPlugin(const std::filesystem::path& path, Position pos);
Builtins loadPluginV2(const std::shared_ptr<void>& library, decltype(&daoyu_module_v2) entry, Position pos);

} // namespace daoyu
