// mkdir -- create directories through CU_SYS_MKDIR.
//
// Usage: mkdir PATH [PATH...]
//
// The kernel creates one directory level; the parent must already exist.
// An existing directory is reported as an error by the FAT32 service.

#include "libcu.hpp"

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("mkdir", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }
    if (arguments.count == 0) {
        cu::error("usage: mkdir PATH [PATH...]\n");
        return 1;
    }

    int status = 0;
    for (int index = 0; index < arguments.count; ++index) {
        const char* path = arguments.items[index];
        const long result = cu::make_directory(path);
        if (result < 0) {
            cu::report_path_error("mkdir", path, result);
            status = 1;
        }
    }
    return status;
}
