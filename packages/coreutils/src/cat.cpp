// cat -- copy files to standard output.
//
// Usage: cat FILE [FILE...]
//
// The native ABI has no standard input stream, so at least one path is
// required.  Files are streamed through a fixed 4 KiB buffer.

#include "libcu.hpp"

namespace {

constexpr cu::usize kBufferSize = 4096;

char g_buffer[kBufferSize];

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("cat", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }
    if (arguments.count == 0) {
        cu::error("usage: cat FILE [FILE...]\n");
        return 1;
    }

    int status = 0;
    for (int index = 0; index < arguments.count; ++index) {
        const char* path = arguments.items[index];
        const long descriptor = cu::open_file(path, cu::kORdOnly);
        if (descriptor < 0) {
            cu::report_path_error("cat", path, descriptor);
            status = 1;
            continue;
        }
        for (;;) {
            const long received =
                cu::read_fd(descriptor, g_buffer, kBufferSize);
            if (received < 0) {
                cu::report_path_error("cat", path, received);
                status = 1;
                break;
            }
            if (received == 0) {
                break;
            }
            const long written =
                cu::write_all(1, g_buffer, static_cast<cu::usize>(received));
            if (written < 0) {
                cu::report_error("cat", "write failed", written);
                status = 1;
                break;
            }
        }
        (void)cu::close_fd(descriptor);
    }
    return status;
}
