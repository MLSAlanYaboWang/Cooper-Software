// edit -- simple line editor.
//
// Usage: edit FILE [LINE...]
//
// The file is read into a 64 KiB buffer and printed.  Each remaining
// argument is appended as one line; a lone "." ends the list.  The buffer is
// then written back with O_CREAT|O_TRUNC.  seek is used after a full read to
// detect that the file is larger than the buffer.
//
// The native CuEx ABI has no console-read syscall, so input lines are taken
// from the argument string rather than a keyboard stream.  With no LINE
// arguments the file is displayed but not modified.

#include "libcu.hpp"

namespace {

constexpr cu::usize kCapacity = 65536;

char g_content[kCapacity];

bool append_bytes(cu::usize& used, const char* text, cu::usize length)
{
    if (length > kCapacity - used) {
        return false;
    }
    for (cu::usize index = 0; index < length; ++index) {
        g_content[used++] = text[index];
    }
    return true;
}

bool append_line(cu::usize& used, const char* text)
{
    if (used != 0 && g_content[used - 1] != '\n') {
        if (!append_bytes(used, "\n", 1)) {
            return false;
        }
    }
    const cu::usize length = cu::string_length(text);
    if (!append_bytes(used, text, length)) {
        return false;
    }
    return append_bytes(used, "\n", 1);
}

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("edit", "cannot read arguments", cu::kErrInvalid);
        return 1;
    }
    if (arguments.count == 0) {
        cu::error("usage: edit FILE [LINE...] (a lone '.' ends the lines)\n");
        return 1;
    }

    const char* path = arguments.items[0];
    cu::usize used = 0;
    bool truncated = false;
    bool existing = false;

    alignas(8) unsigned char status_buffer[72];
    const long status = cu::stat_path(path, status_buffer);
    if (status >= 0) {
        existing = true;
        const long descriptor = cu::open_file(path, cu::kORdOnly);
        if (descriptor < 0) {
            cu::report_path_error("edit", path, descriptor);
            return 1;
        }
        while (used < kCapacity) {
            const long received =
                cu::read_fd(descriptor, g_content + used, kCapacity - used);
            if (received < 0) {
                cu::report_path_error("edit", path, received);
                (void)cu::close_fd(descriptor);
                return 1;
            }
            if (received == 0) {
                break;
            }
            used += static_cast<cu::usize>(received);
        }
        if (used == kCapacity) {
            const long end = cu::seek_fd(descriptor, 0, cu::kSeekEnd);
            if (end > static_cast<long>(used)) {
                truncated = true;
            }
        }
        (void)cu::close_fd(descriptor);
    } else {
        cu::print("edit: ");
        cu::print_line(path);
        cu::print_line("edit: file does not exist; starting with empty text");
    }

    if (existing) {
        (void)cu::write_all(1, g_content, used);
        if (used != 0 && g_content[used - 1] != '\n') {
            cu::newline();
        }
    }
    if (truncated) {
        cu::error("edit: file is larger than 64 KiB; only the first 65536 "
                  "bytes were read\n");
        cu::error("edit: file not modified\n");
        return 1;
    }

    // Collect appended lines from the arguments.  A lone "." stops the list.
    int appended = 0;
    for (int index = 1; index < arguments.count; ++index) {
        const char* line = arguments.items[index];
        if (cu::string_equal(line, ".")) {
            break;
        }
        if (!append_line(used, line)) {
            cu::error("edit: the 64 KiB buffer is full; file not saved\n");
            return 1;
        }
        ++appended;
    }

    if (appended == 0) {
        cu::print_line("edit: no lines supplied; file unchanged");
        return 0;
    }

    const long descriptor = cu::open_file(
        path, cu::kOWrOnly | cu::kOCreat | cu::kOTrunc);
    if (descriptor < 0) {
        cu::report_path_error("edit", path, descriptor);
        return 1;
    }
    const long written =
        cu::write_all(descriptor, g_content, used);
    (void)cu::close_fd(descriptor);
    if (written < 0) {
        cu::report_path_error("edit", path, written);
        return 1;
    }

    cu::print("edit: saved ");
    cu::print_u64(static_cast<cu::u64>(used));
    cu::print(" bytes to ");
    cu::print_line(path);
    return 0;
}
