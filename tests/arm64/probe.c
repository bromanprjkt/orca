#include <stdio.h>

#if !defined(__aarch64__) || !defined(__linux__) || defined(__ANDROID__)
#error Expected an AArch64 Linux target
#endif

_Static_assert(sizeof(void *) == 8, "expected 64-bit pointers");

int main(void)
{
    return puts("ORCA ARM64 musl probe") < 0;
}
