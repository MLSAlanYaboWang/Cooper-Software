// echo -- write the argument string and a newline.
//
// The shell passes the argument text through CU_SYS_ARGS.  The raw string is
// written unchanged, which preserves the spacing the user typed.

#include "libcu.hpp"

extern "C" int main()
{
    char arguments[512];
    arguments[0] = '\0';
    const long length = cu::read_arguments_raw(arguments, sizeof(arguments));
    if (length < 0) {
        cu::report_error("echo", "cannot read arguments", length);
        return 1;
    }
    if (length > 0) {
        (void)cu::write_all(1, arguments, static_cast<cu::usize>(length));
    }
    cu::newline();
    return 0;
}
