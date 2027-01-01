#pragma once

#include "plugin.h"

#ifdef __cplusplus
extern "C" {
#endif

enum daoyu_type_v2 {
    DAOYU_V2_NONE, DAOYU_V2_BOOL, DAOYU_V2_INTEGER, DAOYU_V2_UNSIGNED,
    DAOYU_V2_REAL, DAOYU_V2_STRING, DAOYU_V2_ARRAY, DAOYU_V2_OBJECT, DAOYU_V2_HANDLE
};

typedef struct daoyu_value_v2 {
    int type;
    int64_t integer;
    uint64_t unsigned_integer;
    double real;
    // size counts bytes for strings and elements for arrays and objects.
    const char* data;
    size_t size;
    const struct daoyu_value_v2* elements;
    const char* key;
    size_t key_size;
    void* handle;
} daoyu_value_v2;

typedef struct {
    daoyu_value_v2 value;
    // On error this message is copied before release is called.
    const char* error;
    void* storage;
    void (*release)(void*);
    // A top-level handle transfers ownership to the interpreter on success.
    void (*destroy_handle)(void*);
} daoyu_reply_v2;

// Inputs are borrowed for the duration of the call. Results must remain valid
// until release. Never propagate a C++ exception through this interface.
typedef int (*daoyu_callback_v2)(size_t argc, const daoyu_value_v2* argv, daoyu_reply_v2* reply);

typedef struct {
    const char* name;
    daoyu_callback_v2 call;
    const char* const* parameters;
    size_t parameter_count;
    // Set only for callbacks safe to invoke concurrently on worker threads.
    int worker;
} daoyu_function_v2;

const daoyu_function_v2* daoyu_module_v2(size_t* count);

#ifdef __cplusplus
}
#endif
