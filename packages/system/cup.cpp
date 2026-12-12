// cup -- user-mode front-end for the CuPackage package database.
//
// Supported:
//   cup list              list /disk1/software/application entries and versions
//   cup info NAME         show the installed package files
//   cup install           report that installation is a kernel/CuInstaller job
//
// The heavy lifting (validating a CuPk, resolving dependencies, copying the
// application tree) belongs to the kernel package service and CuInstaller.
// This program never fabricates an installation result and never writes
// outside the read-only queries below.

#include "libcu.hpp"

namespace {

constexpr cu::usize kBufferSize = 16384;
constexpr const char* kApplicationRoot = "/disk1/software/application";

char g_records[kBufferSize];
char g_path[512];

struct TextValue {
    char text[512];
};

void trim_trailing(TextValue& value, long length)
{
    if (length < 0) {
        value.text[0] = '\0';
        return;
    }
    cu::usize size = static_cast<cu::usize>(length);
    while (size > 0) {
        const char last = value.text[size - 1];
        if (last != '\n' && last != '\r' && last != ' ' && last != '\t') {
            break;
        }
        --size;
    }
    value.text[size] = '\0';
}

bool read_value(const char* base, const char* member, TextValue& value)
{
    if (!cu::path_join(g_path, sizeof(g_path), base, member)) {
        return false;
    }
    const long length = cu::read_file(g_path, value.text, sizeof(value.text));
    trim_trailing(value, length);
    return length >= 0;
}

void print_field(const char* label, const char* base, const char* member,
                 const char* fallback)
{
    TextValue value{};
    if (!read_value(base, member, value) || value.text[0] == '\0') {
        cu::print(label);
        cu::print_line(fallback);
        return;
    }
    cu::print(label);
    cu::print_line(value.text);
}

int command_list()
{
    const long length =
        cu::list_path(kApplicationRoot, g_records, kBufferSize);
    if (length < 0) {
        cu::report_path_error("cup", kApplicationRoot, length);
        return 1;
    }

    cu::print_line("Installed packages:");
    cu::usize offset = 0;
    cu::DirEntry entry{};
    int count = 0;
    while (cu::next_directory_entry(g_records, length, offset, entry)) {
        if (!entry.directory) {
            continue;
        }
        char base[512];
        char name[256];
        if (entry.name_length + 1 > sizeof(name)) {
            continue;
        }
        for (cu::usize index = 0; index < entry.name_length; ++index) {
            name[index] = entry.name[index];
        }
        name[entry.name_length] = '\0';
        if (!cu::path_join(base, sizeof(base), kApplicationRoot, name)) {
            continue;
        }

        cu::print("  ");
        cu::print(name);
        TextValue version{};
        if (read_value(base, "version", version) && version.text[0] != '\0') {
            cu::print("  ");
            cu::print_line(version.text);
        } else {
            cu::print_line("  (version unknown)");
        }
        ++count;
    }
    if (count == 0) {
        cu::print_line("  (none)");
    }
    return 0;
}

bool valid_package_name(const char* name)
{
    if (name[0] == '\0' || cu::string_equal(name, ".") ||
        cu::string_equal(name, "..")) {
        return false;
    }
    for (cu::usize index = 0; name[index] != '\0'; ++index) {
        if (name[index] == '/' || name[index] == '\\' || name[index] == ':') {
            return false;
        }
    }
    return true;
}

int command_info(const char* name)
{
    if (name == nullptr || !valid_package_name(name)) {
        cu::error("cup: invalid package name\n");
        return 2;
    }

    char base[512];
    if (!cu::path_join(base, sizeof(base), kApplicationRoot, name)) {
        cu::error("cup: package path is too long\n");
        return 2;
    }

    const long length = cu::list_path(base, g_records, kBufferSize);
    if (length < 0) {
        cu::report_error("cup", "package is not installed", length);
        return 1;
    }

    cu::print("name: ");
    cu::print_line(name);
    print_field("version: ", base, "version", "(unknown)");
    print_field("belonging: ", base, "belonging", name);
    print_field("arch: ", base, "arch", "(unknown)");
    print_field("rely: ", base, "rely", "(none)");
    print_field("description: ", base, "description", "(none)");

    char prog[512];
    if (cu::path_join(prog, sizeof(prog), base, "prog")) {
        const long prog_length = cu::list_path(prog, g_records, kBufferSize);
        if (prog_length >= 0) {
            cu::print_line("programs:");
            cu::usize offset = 0;
            cu::DirEntry entry{};
            int count = 0;
            while (cu::next_directory_entry(g_records, prog_length, offset,
                                           entry)) {
                cu::print("  ");
                (void)cu::write_all(1, entry.name, entry.name_length);
                cu::newline();
                ++count;
            }
            if (count == 0) {
                cu::print_line("  (none)");
            }
        }
    }
    return 0;
}

int command_install()
{
    cu::error(
        "cup install: package installation is performed by CuInstaller and "
        "the kernel package service.\n");
    cu::error(
        "cup install: it is not available from this user-mode front-end; "
        "no files were changed.\n");
    return 2;
}

void print_usage()
{
    cu::error("usage: cup list\n");
    cu::error("       cup info NAME\n");
    cu::error("       cup install FILE.cupk\n");
}

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("cup", "cannot read arguments", cu::kErrInvalid);
        return 2;
    }
    if (arguments.count == 0) {
        print_usage();
        return 2;
    }

    const char* command = arguments.items[0];
    if (cu::string_equal(command, "list")) {
        return command_list();
    }
    if (cu::string_equal(command, "info")) {
        if (arguments.count != 2) {
            cu::error("usage: cup info NAME\n");
            return 2;
        }
        return command_info(arguments.items[1]);
    }
    if (cu::string_equal(command, "install")) {
        return command_install();
    }
    if (cu::string_equal(command, "help") ||
        cu::string_equal(command, "--help")) {
        print_usage();
        return 0;
    }

    cu::error("cup: unknown command: ");
    cu::error(command);
    cu::error("\n");
    print_usage();
    return 2;
}
