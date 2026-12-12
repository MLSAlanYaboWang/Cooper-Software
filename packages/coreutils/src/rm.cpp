// rm -- remove files (and empty directories) through CU_SYS_UNLINK.
//
// Usage: rm PATH [PATH...]
//
// There is no recursive option in the user-mode command; the kernel's
// FAT32 service decides whether a directory can be removed.

#include "libcu.hpp"

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("rm", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }
    if (arguments.count == 0) {
        cu::error("usage: rm PATH [PATH...]\n");
        return 1;
    }

    int status = 0;
    for (int index = 0; index < arguments.count; ++index) {
        const char* path = arguments.items[index];
        const long result = cu::unlink_path(path);
        if (result < 0) {
            cu::report_path_error("rm", path, result);
            status = 1;
        }
    }
    return status;
}
