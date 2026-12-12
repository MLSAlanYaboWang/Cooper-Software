// help -- list the command modules installed in /system/commands.
//
// Commands are CuCm containers discovered by the shell in
// /disk1/system/commands.  The description member lives inside each CuCm;
// this user-mode front-end lists the directory entries only.

#include "libcu.hpp"

namespace {

constexpr cu::usize kBufferSize = 16384;
constexpr const char* kCommandDirectory = "/disk1/system/commands";

char g_records[kBufferSize];

} // namespace

extern "C" int main()
{
    const long length =
        cu::list_path(kCommandDirectory, g_records, kBufferSize);
    if (length < 0) {
        cu::report_path_error("help", kCommandDirectory, length);
        return 1;
    }

    cu::print_line("Commands in /system/commands:");
    cu::usize offset = 0;
    cu::DirEntry entry{};
    int count = 0;
    while (cu::next_directory_entry(g_records, length, offset, entry)) {
        cu::print("  ");
        (void)cu::write_all(1, entry.name, entry.name_length);
        if (entry.directory) {
            cu::putc('/');
        }
        cu::newline();
        ++count;
    }
    if (count == 0) {
        cu::print_line("  (no command modules installed)");
    }
    return 0;
}
