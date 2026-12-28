// SPDX-License-Identifier: GPL-2.0-only
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
    const size_t size = 12U * 1024 * 1024;
    size_t page = sysconf(_SC_PAGESIZE);
    unsigned char expected[4096];
    unsigned char *buffer = malloc(size);
    unsigned long swapped;
    if (page != 4096 || !buffer)
        return 1;
    for (size_t i = 0; i < size; i += page)
        memset(buffer + i, (i / page) % 251 + 1, page);
    FILE *file = fopen("/run/cgroup/load/memory.swap.current", "r");
    if (!file || fscanf(file, "%lu", &swapped) != 1 || !swapped)
        return 1;
    fclose(file);
    for (size_t i = 0; i < size; i += page) {
        memset(expected, (i / page) % 251 + 1, page);
        if (memcmp(buffer + i, expected, page))
            return 1;
    }
    printf("virt: read back %zu bytes, swap sample %lu bytes\n", size, swapped);
    free(buffer);
    return 0;
}
