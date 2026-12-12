// cuinstaller -- text front-end for the CooperOS installer.
//
// What this user-mode program can do:
//   * validate /disk1/system/settings.cfg (line-oriented KEY=VALUE)
//   * print the CooperOS 1.1.0 module checklist
//   * take Administrator/User/Guest names from the argument string
//   * create /disk1/system and write settings.cfg and users.tab
//
// What it cannot do in ring 3:
//   * format a CuFS volume or copy the CooperOS image to a raw disk.
// That step needs the kernel installer service / boot media, so the program
// reports it precisely and exits with status 3.  It never claims to format a
// disk and never fabricates password hashes.
//
// The native CuEx ABI has no console-read syscall, so the "interactive"
// prompts are driven by CU_SYS_ARGS instead of a keyboard stream.

#include "libcu.hpp"

namespace {

constexpr const char* kSystemDirectory = "/disk1/system";
constexpr const char* kSettingsPath = "/disk1/system/settings.cfg";
constexpr const char* kUsersPath = "/disk1/system/users.tab";

char g_existing[2048];

struct TextBuilder {
    char data[1024];
    cu::usize length;
    bool ok;

    void append(const char* text)
    {
        if (!ok) {
            return;
        }
        const cu::usize count = cu::string_length(text);
        if (length + count >= sizeof(data)) {
            ok = false;
            return;
        }
        for (cu::usize index = 0; index < count; ++index) {
            data[length++] = text[index];
        }
        data[length] = '\0';
    }

    void line(const char* key, const char* value)
    {
        append(key);
        append("=");
        append(value);
        append("\n");
    }

    // users.tab stores name:role:password-hash.
    void account(const char* name, const char* role, const char* hash)
    {
        append(name);
        append(":");
        append(role);
        append(":");
        append(hash);
        append("\n");
    }
};

const char* const kModules[] = {
    "cu.memory", "cu.log",     "cu.console", "cu.time",   "cu.setting",
    "cu.power",  "cu.monitor", "cu.locker",  "cu.snapshot", "cu.test",
    "cu.module", "cu.bridge",  "cu.device",  "cu.disk",   "cu.filesystem",
    "cu.network", "cu.thread", "cu.process", "cu.loader"
};

bool key_matches(const char* text, cu::usize length, const char* key)
{
    return cu::name_equals(text, length, key);
}

bool key_matches_ci(const char* text, cu::usize length, const char* key)
{
    const cu::usize wanted = cu::string_length(key);
    if (length != wanted) {
        return false;
    }
    for (cu::usize index = 0; index < length; ++index) {
        if (cu::ascii_lower(text[index]) != cu::ascii_lower(key[index])) {
            return false;
        }
    }
    return true;
}

bool valid_account_name(const char* name)
{
    const cu::usize length = cu::string_length(name);
    if (length == 0 || length > 31) {
        return false;
    }
    for (cu::usize index = 0; index < length; ++index) {
        const char value = name[index];
        const bool alpha = (value >= 'A' && value <= 'Z') ||
                           (value >= 'a' && value <= 'z');
        const bool digit = value >= '0' && value <= '9';
        if (!alpha && !digit && value != '.' && value != '_' && value != '-') {
            return false;
        }
    }
    return true;
}

// Returns true when settings.cfg was present and well formed.
bool validate_settings()
{
    const long length =
        cu::read_file(kSettingsPath, g_existing, sizeof(g_existing));
    if (length < 0) {
        cu::print("settings.cfg: not found (");
        cu::print(kSettingsPath);
        cu::print_line("); a new file will be written");
        return false;
    }

    bool valid = true;
    int entries = 0;
    bool has_auto_run = false;
    bool has_legacy = false;
    bool has_arch = false;
    bool has_sys = false;
    bool has_administrator = false;
    bool has_users = false;
    bool has_guest = false;

    cu::usize line_start = 0;
    int line_number = 1;
    const cu::usize total = static_cast<cu::usize>(length);
    for (cu::usize index = 0; index <= total; ++index) {
        if (index != total && g_existing[index] != '\n') {
            continue;
        }
        cu::usize end = index;
        if (end > line_start && g_existing[end - 1] == '\r') {
            --end;
        }
        if (end == line_start) {
            ++line_number;
            line_start = index + 1;
            continue;
        }
        cu::usize equals = line_start;
        while (equals < end && g_existing[equals] != '=') {
            ++equals;
        }
        if (equals == line_start || equals >= end) {
            cu::error("settings.cfg: line ");
            cu::write_i64(2, line_number);
            cu::error(" is not KEY=VALUE\n");
            valid = false;
        } else {
            const char* key = g_existing + line_start;
            const cu::usize key_length = equals - line_start;
            ++entries;
            has_auto_run = has_auto_run || key_matches(key, key_length, "AutoRun");
            has_legacy =
                has_legacy || key_matches(key, key_length, "LegacyBuiltins");
            has_arch = has_arch || key_matches(key, key_length, "Arch");
            has_sys = has_sys || key_matches(key, key_length, "Sys");
            has_administrator = has_administrator ||
                                key_matches(key, key_length, "Administrator");
            has_users = has_users || key_matches(key, key_length, "Users");
            has_guest = has_guest || key_matches(key, key_length, "Guest");
        }
        ++line_number;
        line_start = index + 1;
    }

    if (valid) {
        cu::print("settings.cfg: valid (");
        cu::write_u64(1, static_cast<cu::u64>(entries));
        cu::print_line(" entries)");
    } else {
        cu::print_line("settings.cfg: invalid; a valid file will be written");
    }

    const struct {
        const char* key;
        bool present;
    } required[] = {
        {"AutoRun", has_auto_run},   {"LegacyBuiltins", has_legacy},
        {"Arch", has_arch},          {"Sys", has_sys},
        {"Administrator", has_administrator}, {"Users", has_users},
        {"Guest", has_guest},
    };
    for (cu::usize index = 0;
         index < sizeof(required) / sizeof(required[0]); ++index) {
        if (!required[index].present) {
            cu::print("settings.cfg: missing ");
            cu::print(required[index].key);
            cu::print_line("; the default will be written");
        }
    }
    return valid;
}

void print_checklist()
{
    cu::print_line("Module checklist (CooperOS 1.1.0, declared):");
    for (cu::usize index = 0;
         index < sizeof(kModules) / sizeof(kModules[0]); ++index) {
        cu::print("  [ ] ");
        cu::print_line(kModules[index]);
    }
    cu::print_line(
        "  Module liveness is reported by the kernel module service, not by "
        "this front-end.");
}

void print_usage()
{
    cu::error(
        "usage: cuinstaller [Administrator=NAME] [User=NAME] [Guest=NAME]\n");
    cu::error(
        "       Positional names are accepted in Administrator/User/Guest "
        "order.\n");
}

} // namespace

extern "C" int main()
{
    cu::Arguments arguments{};
    if (!cu::read_arguments(arguments)) {
        cu::report_error("cuinstaller", "cannot read arguments",
                         cu::kErrInvalid);
        return 1;
    }

    const char* administrator = "admin";
    const char* user = "alice";
    const char* guest = "guest";
    bool administrator_set = false;
    bool user_set = false;
    bool guest_set = false;

    for (int index = 0; index < arguments.count; ++index) {
        const char* token = arguments.items[index];
        if (cu::string_equal(token, "help") || cu::string_equal(token, "--help") ||
            cu::string_equal(token, "-h")) {
            print_usage();
            return 0;
        }

        cu::usize equals = 0;
        bool assignment = false;
        for (cu::usize position = 0; token[position] != '\0'; ++position) {
            if (token[position] == '=') {
                equals = position;
                assignment = true;
                break;
            }
        }
        if (assignment) {
            const char* value = token + equals + 1;
            if (key_matches_ci(token, equals, "Administrator")) {
                administrator = value;
                administrator_set = true;
            } else if (key_matches_ci(token, equals, "User") ||
                       key_matches_ci(token, equals, "Users")) {
                user = value;
                user_set = true;
            } else if (key_matches_ci(token, equals, "Guest")) {
                guest = value;
                guest_set = true;
            } else {
                cu::error("cuinstaller: unknown option: ");
                cu::error(token);
                cu::error("\n");
                print_usage();
                return 2;
            }
            continue;
        }

        // Positional names fill the first unset slot in order.
        const char* slot = nullptr;
        if (!administrator_set) {
            slot = "administrator";
        } else if (!user_set) {
            slot = "user";
        } else if (!guest_set) {
            slot = "guest";
        } else {
            cu::error("cuinstaller: too many positional names\n");
            print_usage();
            return 2;
        }
        if (cu::string_equal(slot, "administrator")) {
            administrator = token;
            administrator_set = true;
        } else if (cu::string_equal(slot, "user")) {
            user = token;
            user_set = true;
        } else {
            guest = token;
            guest_set = true;
        }
    }

    cu::print_line("CuInstaller 1.1.0 (user-mode front-end)");
    cu::print_line(
        "The native CuEx ABI has no console-read syscall; names come from "
        "the argument string.");

    const struct {
        const char* role;
        const char* name;
    } accounts[] = {
        {"Administrator", administrator},
        {"User", user},
        {"Guest", guest},
    };
    bool names_valid = true;
    for (cu::usize index = 0;
         index < sizeof(accounts) / sizeof(accounts[0]); ++index) {
        cu::print(accounts[index].role);
        cu::print(": ");
        cu::print_line(accounts[index].name);
        if (!valid_account_name(accounts[index].name)) {
            cu::error("cuinstaller: invalid account name: ");
            cu::error(accounts[index].name);
            cu::error("\n");
            names_valid = false;
        }
    }
    if (!names_valid) {
        return 1;
    }

    (void)validate_settings();
    print_checklist();

    // Create the target directory; an existing directory is fine.
    (void)cu::make_directory(kSystemDirectory);

    TextBuilder settings{};
    settings.ok = true;
    settings.length = 0;
    settings.data[0] = '\0';
    settings.line("AutoRun", "True");
    settings.line("LegacyBuiltins", "False");
    settings.line("Arch", "x86_64");
    settings.line("Sys", "cu");
    settings.line("Administrator", administrator);
    settings.line("Users", user);
    settings.line("Guest", guest);
    if (!settings.ok) {
        cu::error("cuinstaller: settings file is too large\n");
        return 1;
    }
    const long settings_result =
        cu::write_file(kSettingsPath, settings.data, settings.length);
    if (settings_result < 0) {
        cu::report_path_error("cuinstaller", kSettingsPath, settings_result);
        return 1;
    }
    cu::print("wrote ");
    cu::print_line(kSettingsPath);

    TextBuilder users{};
    users.ok = true;
    users.length = 0;
    users.data[0] = '\0';
    users.account(administrator, "Administrator", "!password-unset");
    users.account(user, "User", "!password-unset");
    users.account(guest, "Guest", "");
    if (!users.ok) {
        cu::error("cuinstaller: users file is too large\n");
        return 1;
    }
    const long users_result =
        cu::write_file(kUsersPath, users.data, users.length);
    if (users_result < 0) {
        cu::report_path_error("cuinstaller", kUsersPath, users_result);
        return 1;
    }
    cu::print("wrote ");
    cu::print_line(kUsersPath);
    cu::print_line(
        "users.tab: password hashes are not generated in user mode; entries "
        "are marked !password-unset.");
    cu::print_line(
        "Set passwords with the kernel account service before signing in.");

    cu::print_line(
        "cuinstaller: raw-disk installation (CuFS formatting and writing the "
        "CooperOS image) is not available in user mode.");
    cu::print_line(
        "cuinstaller: boot the kernel installer service to format a disk; no "
        "disk was modified by this program.");
    return 3;
}
