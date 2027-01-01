#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum daoyu_type_v1 {
    DAOYU_NONE, DAOYU_BOOL, DAOYU_INTEGER, DAOYU_REAL, DAOYU_STRING
};

// Strings are byte spans. Input spans are valid during the call.
// Returned spans must remain valid until the next call to this plugin.
typedef struct {
    int type;
    int64_t integer;
    double real;
    const char* data;
    size_t size;
} daoyu_value_v1;

// Return zero on success. Nonzero values are reported as plugin errors.
typedef int (*daoyu_callback_v1)(size_t argc, const daoyu_value_v1* argv, daoyu_value_v1* result);

typedef struct {
    const char* name;
    daoyu_callback_v1 call;
} daoyu_function_v1;

// Return a static array of exported functions and set its length.
const daoyu_function_v1* daoyu_module_v1(size_t* count);

// Optional: return a static list in parameter order, or NULL with count zero.
const char* const* daoyu_parameters_v1(const char* function, size_t* count);

#ifdef __cplusplus
}
#endif
