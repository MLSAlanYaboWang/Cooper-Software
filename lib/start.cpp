// start.cpp -- CuEx entry point and freestanding memory primitives.
//
// Every Cooper-Software program is linked with CuLinker using
// --entry _start.  The kernel maps the image at 0x10000000000 and enters
// ring 3 at _start; there is no host CRT, no libc, and no global
// constructor table.  main() returns an exit code that is passed to
// CU_SYS_EXIT.

#include "libcu.hpp"

extern "C" int main();

extern "C" void* memcpy(void* destination, const void* source,
                        unsigned long count)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (unsigned long index = 0; index < count; ++index) {
        out[index] = in[index];
    }
    return destination;
}

extern "C" void* memmove(void* destination, const void* source,
                         unsigned long count)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    if (out < in) {
        for (unsigned long index = 0; index < count; ++index) {
            out[index] = in[index];
        }
    } else if (out > in) {
        for (unsigned long index = count; index > 0; --index) {
            out[index - 1] = in[index - 1];
        }
    }
    return destination;
}

extern "C" void* memset(void* destination, int value, unsigned long count)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto byte = static_cast<unsigned char>(value);
    for (unsigned long index = 0; index < count; ++index) {
        out[index] = byte;
    }
    return destination;
}

extern "C" int memcmp(const void* left, const void* right,
                      unsigned long count)
{
    const auto* a = static_cast<const unsigned char*>(left);
    const auto* b = static_cast<const unsigned char*>(right);
    for (unsigned long index = 0; index < count; ++index) {
        if (a[index] != b[index]) {
            return a[index] < b[index] ? -1 : 1;
        }
    }
    return 0;
}

extern "C" unsigned long strlen(const char* text)
{
    return cu::string_length(text);
}

extern "C" void _start()
{
    const int code = main();
    (void)cu::exit_process(static_cast<long>(code));
    for (;;) {
        __asm__ volatile("pause");
    }
}
