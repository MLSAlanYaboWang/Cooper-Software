// cp -- copy one file to another.
//
// Usage: cp SOURCE DESTINATION
//
// The destination is opened with O_CREAT|O_TRUNC|O_WRONLY and the source is
// streamed through a fixed 8 KiB buffer.  No metadata (times, attributes) is
// copied.

#include "libcu.hpp"

namespace {

constexpr cu::usize kBufferSize = 8192;

char g_buffer[kBufferSize];

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("cp", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }
    if (arguments.count != 2) {
        cu::error("usage: cp SOURCE DESTINATION\n");
        return 1;
    }

    const char* source = arguments.items[0];
    const char* destination = arguments.items[1];
    if (cu::string_equal(source, destination)) {
        cu::report_error("cp", "source and destination are the same path",
                         cu::kErrInvalid);
        return 1;
    }

    const long input = cu::open_file(source, cu::kORdOnly);
    if (input < 0) {
        cu::report_path_error("cp", source, input);
        return 1;
    }

    const long output = cu::open_file(
        destination, cu::kOWrOnly | cu::kOCreat | cu::kOTrunc);
    if (output < 0) {
        cu::report_path_error("cp", destination, output);
        (void)cu::close_fd(input);
        return 1;
    }

    int status = 0;
    for (;;) {
        const long received = cu::read_fd(input, g_buffer, kBufferSize);
        if (received < 0) {
            cu::report_path_error("cp", source, received);
            status = 1;
            break;
        }
        if (received == 0) {
            break;
        }
        const long written =
            cu::write_all(output, g_buffer, static_cast<cu::usize>(received));
        if (written < 0) {
            cu::report_path_error("cp", destination, written);
            status = 1;
            break;
        }
    }

    (void)cu::close_fd(input);
    (void)cu::close_fd(output);
    return status;
}
