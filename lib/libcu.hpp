// libcu.hpp -- freestanding CuEx user-mode library for CooperOS 1.1.0.
//
// The native CuEx system call ABI is int 0x80 with the syscall number in
// rax, arguments in rdi/rsi/rdx/r10, and the result in rax.  A negative
// result is an error code.  This header has no host dependencies: it is
// compiled with --target=x86_64-unknown-none-elf and linked by CuLinker.
//
// Every helper is inline so the header can be included by several
// translation units without emitting unused external symbols.  Programs are
// built with -Wall -Wextra -Wpedantic -Werror.

#pragma once

namespace cu {

using u8 = unsigned char;
using u16 = unsigned short;
using u32 = unsigned int;
using u64 = unsigned long long;
using i64 = long long;
using usize = unsigned long;

// ---------------------------------------------------------------------------
// Syscall numbers (sdk/include/cu/syscall.h)
// ---------------------------------------------------------------------------

enum SyscallNumber : long {
    kSysExit = 0,
    kSysWrite = 1,
    kSysOpen = 2,
    kSysRead = 3,
    kSysClose = 4,
    kSysSeek = 5,
    kSysStat = 6,
    kSysArgs = 7,
    kSysMkdir = 8,
    kSysUnlink = 9,
    kSysList = 10,
    kSysGetcwd = 11,
    kSysChdir = 12,
    kSysTicks = 13,
    kSysSleep = 14,
    kSysGetpid = 15,
    kSysArch = 16,
    kSysSys = 17,
    kSysRename = 18,
    kSysTruncate = 19
};

enum OpenFlags : long {
    kORdOnly = 0x0000,
    kOWrOnly = 0x0001,
    kORdWr = 0x0002,
    kOAccMode = 0x0003,
    kOCreat = 0x0040,
    kOExcl = 0x0080,
    kOTrunc = 0x0200,
    kOAppend = 0x0400
};

enum SeekWhence : long {
    kSeekSet = 0,
    kSeekCur = 1,
    kSeekEnd = 2
};

enum Arch : long {
    kArchAny = 0,
    kArchX86_64 = 1,
    kArchAArch64 = 2
};

enum SysAbi : long {
    kSysAbiAny = 0,
    kSysAbiCu = 1,
    kSysAbiPosix = 2,
    kSysAbiNt = 3
};

// Error codes returned as negative syscall results (sdk/include/cu/abi.h).
enum ErrorCode : long {
    kErrInvalid = -1,
    kErrNoMem = -2,
    kErrBounds = -3,
    kErrFormat = -4,
    kErrAbi = -5,
    kErrCapability = -6,
    kErrDependency = -7,
    kErrBusy = -8,
    kErrUnsupported = -9,
    kErrIo = -10,
    kErrFault = -11,
    kErrState = -12
};

// Directory record emitted by CU_SYS_LIST: a 4-byte header followed by the
// name bytes (not NUL-terminated).
struct DirEntry {
    const char* name;
    usize name_length;
    bool directory;
};

struct Arguments {
    char storage[512];
    char* items[32];
    int count;
};

// ---------------------------------------------------------------------------
// Raw syscalls
// ---------------------------------------------------------------------------

inline long syscall3(long number, long a, long b, long c)
{
    long result;
    __asm__ volatile("int $0x80"
                     : "=a"(result)
                     : "a"(number), "D"(a), "S"(b), "d"(c)
                     : "memory", "cc");
    return result;
}

inline long syscall4(long number, long a, long b, long c, long d)
{
    register long fourth __asm__("r10") = d;
    long result;
    __asm__ volatile("int $0x80"
                     : "=a"(result)
                     : "a"(number), "D"(a), "S"(b), "d"(c), "r"(fourth)
                     : "memory", "cc");
    return result;
}

inline long exit_process(long code)
{
    return syscall3(kSysExit, code, 0, 0);
}

inline long write_fd(long descriptor, const void* data, usize length)
{
    return syscall3(kSysWrite, descriptor,
                    reinterpret_cast<long>(data), static_cast<long>(length));
}

inline long open_file(const char* path, long flags, long mode = 0)
{
    return syscall3(kSysOpen, reinterpret_cast<long>(path), flags, mode);
}

inline long read_fd(long descriptor, void* buffer, usize length)
{
    return syscall3(kSysRead, descriptor, reinterpret_cast<long>(buffer),
                    static_cast<long>(length));
}

inline long close_fd(long descriptor)
{
    return syscall3(kSysClose, descriptor, 0, 0);
}

inline long seek_fd(long descriptor, long offset, long whence)
{
    return syscall3(kSysSeek, descriptor, offset, whence);
}

inline long stat_path(const char* path, void* status)
{
    return syscall3(kSysStat, reinterpret_cast<long>(path),
                    reinterpret_cast<long>(status), 0);
}

inline long read_arguments_raw(char* buffer, usize capacity)
{
    return syscall3(kSysArgs, reinterpret_cast<long>(buffer),
                    static_cast<long>(capacity), 0);
}

inline long make_directory(const char* path, long mode = 0)
{
    return syscall3(kSysMkdir, reinterpret_cast<long>(path), mode, 0);
}

inline long unlink_path(const char* path)
{
    return syscall3(kSysUnlink, reinterpret_cast<long>(path), 0, 0);
}

inline long list_path(const char* path, void* buffer, usize capacity)
{
    return syscall3(kSysList, reinterpret_cast<long>(path),
                    reinterpret_cast<long>(buffer), static_cast<long>(capacity));
}

inline long get_cwd(char* buffer, usize capacity)
{
    return syscall3(kSysGetcwd, reinterpret_cast<long>(buffer),
                    static_cast<long>(capacity), 0);
}

inline long change_directory(const char* path)
{
    return syscall3(kSysChdir, reinterpret_cast<long>(path), 0, 0);
}

inline long rename_path(const char* from, const char* to)
{
    return syscall3(kSysRename, reinterpret_cast<long>(from),
                    reinterpret_cast<long>(to), 0);
}

inline long ticks()
{
    return syscall3(kSysTicks, 0, 0, 0);
}

inline long sleep_ms(long milliseconds)
{
    return syscall3(kSysSleep, milliseconds, 0, 0);
}

inline long getpid()
{
    return syscall3(kSysGetpid, 0, 0, 0);
}

inline long current_arch()
{
    return syscall3(kSysArch, 0, 0, 0);
}

inline long current_sys()
{
    return syscall3(kSysSys, 0, 0, 0);
}

// ---------------------------------------------------------------------------
// Strings
// ---------------------------------------------------------------------------

inline usize string_length(const char* text)
{
    usize length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

inline bool string_equal(const char* left, const char* right)
{
    usize index = 0;
    while (left[index] != '\0' && right[index] != '\0') {
        if (left[index] != right[index]) {
            return false;
        }
        ++index;
    }
    return left[index] == right[index];
}

inline bool string_equal_n(const char* left, const char* right, usize count)
{
    for (usize index = 0; index < count; ++index) {
        if (left[index] != right[index]) {
            return false;
        }
    }
    return true;
}

inline bool string_starts_with(const char* text, const char* prefix)
{
    return string_equal_n(text, prefix, string_length(prefix));
}

inline bool name_equals(const char* name, usize length, const char* text)
{
    const usize wanted = string_length(text);
    if (length != wanted) {
        return false;
    }
    return string_equal_n(name, text, wanted);
}

inline const char* path_basename(const char* path)
{
    const char* base = path;
    for (const char* cursor = path; *cursor != '\0'; ++cursor) {
        if (*cursor == '/') {
            base = cursor + 1;
        }
    }
    return base;
}

inline bool path_join(char* output, usize capacity, const char* base,
                      const char* name)
{
    usize position = 0;
    for (usize index = 0; base[index] != '\0'; ++index) {
        if (position + 1 >= capacity) {
            return false;
        }
        output[position++] = base[index];
    }
    if (position != 0 && output[position - 1] != '/') {
        if (position + 1 >= capacity) {
            return false;
        }
        output[position++] = '/';
    }
    for (usize index = 0; name[index] != '\0'; ++index) {
        if (position + 1 >= capacity) {
            return false;
        }
        output[position++] = name[index];
    }
    output[position] = '\0';
    return true;
}

inline int compare_unsigned(u64 left, u64 right)
{
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

// Return a pointer just past a "KEY=" prefix, or nullptr when the token does
// not start with that key followed by '='.  The key comparison is exact.
inline const char* argument_value(const char* token, const char* key)
{
    const usize key_length = string_length(key);
    if (!string_equal_n(token, key, key_length)) {
        return nullptr;
    }
    if (token[key_length] != '=') {
        return nullptr;
    }
    return token + key_length + 1;
}

// ---------------------------------------------------------------------------
// Console output
// ---------------------------------------------------------------------------

inline long write_all(long descriptor, const void* data, usize length)
{
    const auto* bytes = static_cast<const char*>(data);
    usize written = 0;
    while (written < length) {
        const long result = write_fd(
            descriptor, bytes + written, length - written);
        if (result <= 0) {
            return result == 0 ? static_cast<long>(written) : result;
        }
        written += static_cast<usize>(result);
    }
    return static_cast<long>(written);
}

inline void write_text(long descriptor, const char* text)
{
    (void)write_all(descriptor, text, string_length(text));
}

inline void print(const char* text)
{
    write_text(1, text);
}

inline void error(const char* text)
{
    write_text(2, text);
}

inline void putc(char value)
{
    (void)write_all(1, &value, 1);
}

inline void newline()
{
    putc('\n');
}

inline void write_u64(long descriptor, u64 value)
{
    char digits[24];
    usize count = 0;
    do {
        digits[count++] = static_cast<char>('0' + static_cast<int>(value % 10u));
        value /= 10u;
    } while (value != 0);
    char output[24];
    for (usize index = 0; index < count; ++index) {
        output[index] = digits[count - 1 - index];
    }
    (void)write_all(descriptor, output, count);
}

inline void write_i64(long descriptor, i64 value)
{
    if (value < 0) {
        const char minus = '-';
        (void)write_all(descriptor, &minus, 1);
        const u64 magnitude =
            static_cast<u64>(-(value + 1)) + static_cast<u64>(1);
        write_u64(descriptor, magnitude);
        return;
    }
    write_u64(descriptor, static_cast<u64>(value));
}

inline void print_u64(u64 value)
{
    write_u64(1, value);
}

inline void print_i64(i64 value)
{
    write_i64(1, value);
}

inline void print_line(const char* text)
{
    print(text);
    newline();
}

inline void print_space()
{
    putc(' ');
}

// Print "program: message" followed by the syscall result when it failed.
inline void report_error(const char* program, const char* message,
                         long code)
{
    error(program);
    error(": ");
    error(message);
    if (code < 0) {
        error(" (syscall error ");
        write_i64(2, code);
        error(")");
    }
    const char break_line = '\n';
    (void)write_all(2, &break_line, 1);
}

// Print "program: path: message" for a failing path operation.
inline void report_path_error(const char* program, const char* path,
                              long code)
{
    report_error(program, path, code);
}

// ---------------------------------------------------------------------------
// Arguments
// ---------------------------------------------------------------------------

inline int split_arguments(char* text, char** items, int capacity)
{
    int count = 0;
    char* cursor = text;
    while (*cursor != '\0') {
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' ||
               *cursor == '\n') {
            ++cursor;
        }
        if (*cursor == '\0' || count >= capacity) {
            break;
        }
        if (*cursor == '"') {
            ++cursor;
            items[count++] = cursor;
            while (*cursor != '\0' && *cursor != '"') {
                ++cursor;
            }
        } else {
            items[count++] = cursor;
            while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' &&
                   *cursor != '\r' && *cursor != '\n') {
                ++cursor;
            }
        }
        if (*cursor != '\0') {
            *cursor = '\0';
            ++cursor;
        }
    }
    return count;
}

inline bool read_arguments(Arguments& output)
{
    output.count = 0;
    output.storage[0] = '\0';
    const long length = read_arguments_raw(output.storage,
                                           sizeof(output.storage));
    if (length < 0) {
        return false;
    }
    usize used = static_cast<usize>(length);
    if (used >= sizeof(output.storage)) {
        used = sizeof(output.storage) - 1;
    }
    output.storage[used] = '\0';
    output.count = split_arguments(output.storage, output.items,
                                   static_cast<int>(sizeof(output.items) /
                                                    sizeof(output.items[0])));
    return true;
}

// Case-insensitive ASCII comparison used for installer keywords.
inline char ascii_lower(char value)
{
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

inline bool keyword_equal(const char* left, const char* right)
{
    usize index = 0;
    while (left[index] != '\0' && right[index] != '\0') {
        if (ascii_lower(left[index]) != ascii_lower(right[index])) {
            return false;
        }
        ++index;
    }
    return left[index] == '\0' && right[index] == '\0';
}

// ---------------------------------------------------------------------------
// Files and directories
// ---------------------------------------------------------------------------

inline bool next_directory_entry(const char* records, long length,
                                 usize& offset, DirEntry& entry)
{
    if (length < 0) {
        return false;
    }
    const usize total = static_cast<usize>(length);
    if (offset > total || total - offset < 4) {
        return false;
    }
    const auto* bytes = reinterpret_cast<const unsigned char*>(records);
    const usize name_length = static_cast<usize>(bytes[offset]) |
                              (static_cast<usize>(bytes[offset + 1]) << 8);
    if (name_length > total - offset - 4) {
        return false;
    }
    entry.name = records + offset + 4;
    entry.name_length = name_length;
    entry.directory = bytes[offset + 2] == 2;
    offset += 4 + name_length;
    return true;
}

// Read a whole file into buffer, NUL-terminate it, and return the byte count.
// When the file is larger than capacity-1 the leading bytes are returned.
inline long read_file(const char* path, char* buffer, usize capacity)
{
    if (capacity == 0) {
        return kErrInvalid;
    }
    const long descriptor = open_file(path, kORdOnly);
    if (descriptor < 0) {
        return descriptor;
    }
    usize used = 0;
    while (used + 1 < capacity) {
        const long received = read_fd(descriptor, buffer + used,
                                      capacity - 1 - used);
        if (received < 0) {
            (void)close_fd(descriptor);
            return received;
        }
        if (received == 0) {
            break;
        }
        used += static_cast<usize>(received);
    }
    (void)close_fd(descriptor);
    buffer[used] = '\0';
    return static_cast<long>(used);
}

// Create or truncate path and write the whole buffer.  Returns 0 or a
// negative syscall result.
inline long write_file(const char* path, const void* data, usize length,
                       long extra_flags = 0)
{
    const long descriptor =
        open_file(path, kOWrOnly | kOCreat | extra_flags);
    if (descriptor < 0) {
        return descriptor;
    }
    const long written = write_all(descriptor, data, length);
    (void)close_fd(descriptor);
    return written < 0 ? written : 0;
}

// Return the number of trailing bytes after the last '\n', so callers can
// tell whether text ends with a complete line.
inline usize trailing_partial_line(const char* text, usize length)
{
    usize index = length;
    while (index > 0) {
        if (text[index - 1] == '\n') {
            return length - index;
        }
        --index;
    }
    return length;
}

} // namespace cu
