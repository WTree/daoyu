#pragma once

#include "daoyu/runtime.hpp"

int runModule(int argc, char** argv);
void addHttpBuiltins(daoyu::Builtins& functions);
