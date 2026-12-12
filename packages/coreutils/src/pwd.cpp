// pwd -- print the current working directory from CU_SYS_GETCWD.

#include "libcu.hpp"

namespace {

char g_path[512];

} // namespace

extern "C" int main()
{
    const long length = cu::get_cwd(g_path, sizeof(g_path));
    if (length < 0) {
        cu::report_error("pwd", "cannot read the working directory", length);
        return 1;
    }
    cu::print(g_path);
    cu::newline();
    return 0;
}
