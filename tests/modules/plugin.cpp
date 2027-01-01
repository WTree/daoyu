#include "daoyu/plugin.h"
#include <cstring>

static int twice(size_t argc, const daoyu_value_v1* args, daoyu_value_v1* result) {
    if (argc != 1 || args[0].type != DAOYU_INTEGER) return 1;
    if (args[0].integer > INT64_MAX / 2 || args[0].integer < INT64_MIN / 2) return 2;
    result->type = DAOYU_INTEGER;
    result->integer = args[0].integer * 2;
    return 0;
}

static int echo(size_t argc, const daoyu_value_v1* args, daoyu_value_v1* result) {
    if (argc != 1) return 1;
    *result = args[0];
    return 0;
}

const daoyu_function_v1* daoyu_module_v1(size_t* count) {
    static const daoyu_function_v1 functions[] = {{"倍增", twice}, {"回声", echo}};
    *count = 2;
    return functions;
}

const char* const* daoyu_parameters_v1(const char* function, size_t* count) {
    static const char* names[] = {"数"};
    if (std::strcmp(function, "倍增") == 0) {
        *count = 1;
        return names;
    }
    *count = 0;
    return nullptr;
}
