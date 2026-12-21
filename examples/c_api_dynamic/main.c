#include "vibra/c_api.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>

typedef uint32_t(VIBRA_C_CALL* abi_version_fn)(void);
typedef uint32_t(VIBRA_C_CALL* create_fn)(uint32_t, uint32_t,
                                         vibra_c_default_stream**);
typedef uint32_t(VIBRA_C_CALL* push_fn)(vibra_c_default_stream*,
                                       const uint8_t*, size_t, double,
                                       vibra_stream_result*);
typedef uint32_t(VIBRA_C_CALL* destroy_fn)(vibra_c_default_stream*);

union version_symbol {
    FARPROC address;
    abi_version_fn function;
};
union create_symbol {
    FARPROC address;
    create_fn function;
};
union push_symbol {
    FARPROC address;
    push_fn function;
};
union destroy_symbol {
    FARPROC address;
    destroy_fn function;
};

int main(int argc, char** argv)
{
    HMODULE module;
    union version_symbol version;
    union create_symbol create;
    union push_symbol push;
    union destroy_symbol destroy;
    vibra_c_default_stream* stream = NULL;
    vibra_stream_result result;
    uint8_t pixels[16u * 5u * 3u];
    uint32_t status;

    if (argc != 2) {
        fputs("usage: c_api_dynamic PATH_TO_VIBRA_PORTABLE_DLL\n", stderr);
        return 2;
    }
    module = LoadLibraryA(argv[1]);
    if (module == NULL) {
        fprintf(stderr, "C_API_DYNAMIC_FAIL load_error=%lu\n",
                (unsigned long)GetLastError());
        return 1;
    }
    version.address = GetProcAddress(module, "vibra_c_abi_version");
    create.address = GetProcAddress(module, "vibra_c_default_stream_create");
    push.address = GetProcAddress(module, "vibra_c_default_stream_push");
    destroy.address = GetProcAddress(module, "vibra_c_default_stream_destroy");
    if (version.address == NULL || create.address == NULL ||
        push.address == NULL || destroy.address == NULL) {
        fputs("C_API_DYNAMIC_FAIL missing_symbol\n", stderr);
        FreeLibrary(module);
        return 1;
    }
    if (version.function() != VIBRA_C_ABI_VERSION) {
        fputs("C_API_DYNAMIC_FAIL wrong_version\n", stderr);
        FreeLibrary(module);
        return 1;
    }
    if (create.function(16u, 5u, &stream) != VIBRA_C_OK || stream == NULL) {
        fputs("C_API_DYNAMIC_FAIL create\n", stderr);
        FreeLibrary(module);
        return 1;
    }
    memset(pixels, 0, sizeof pixels);
    memset(&result, 0, sizeof result);
    result.struct_size = (uint32_t)sizeof result;
    status = push.function(stream, pixels, sizeof pixels, 0.04, &result);
    if (status != VIBRA_C_OK || result.frame_index != 0u) {
        fputs("C_API_DYNAMIC_FAIL push\n", stderr);
        destroy.function(stream);
        FreeLibrary(module);
        return 1;
    }
    if (destroy.function(stream) != VIBRA_C_OK) {
        fputs("C_API_DYNAMIC_FAIL destroy\n", stderr);
        FreeLibrary(module);
        return 1;
    }
    FreeLibrary(module);
    puts("C_API_DYNAMIC_OK version=1 resolved=4 frames=1");
    return 0;
}
#else
int main(void)
{
    puts("C_API_DYNAMIC_SKIP requires the documented Windows LoadLibrary path");
    return 0;
}
#endif
