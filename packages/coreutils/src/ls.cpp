// ls -- list a directory through CU_SYS_LIST.
//
// Usage: ls [PATH...]
//
// With no arguments the current working directory is listed.  Directories
// are printed with a trailing slash: "d name/"; files are "f name".

#include "libcu.hpp"

namespace {

constexpr cu::usize kBufferSize = 16384;

char g_records[kBufferSize];
char g_cwd[512];

void print_entry(const cu::DirEntry& entry)
{
    cu::print(entry.directory ? "d " : "f ");
    (void)cu::write_all(1, entry.name, entry.name_length);
    if (entry.directory) {
        cu::putc('/');
    }
    cu::newline();
}

int list_one(const char* path)
{
    const long length = cu::list_path(path, g_records, kBufferSize);
    if (length < 0) {
        cu::report_path_error("ls", path, length);
        return 1;
    }
    cu::usize offset = 0;
    cu::DirEntry entry{};
    while (cu::next_directory_entry(g_records, length, offset, entry)) {
        print_entry(entry);
    }
    return 0;
}

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("ls", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }

    if (arguments.count == 0) {
        const long length = cu::get_cwd(g_cwd, sizeof(g_cwd));
        if (length < 0) {
            cu::report_error("ls", "cannot read the working directory",
                             length);
            return 1;
        }
        return list_one(g_cwd);
    }

    int status = 0;
    for (int index = 0; index < arguments.count; ++index) {
        if (list_one(arguments.items[index]) != 0) {
            status = 1;
        }
    }
    return status;
}
