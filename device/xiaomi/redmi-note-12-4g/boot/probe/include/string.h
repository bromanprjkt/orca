/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_PROBE_STRING_H
#define ORCA_PROBE_STRING_H
#include <stddef.h>
void *memcpy(void *restrict dest, const void *restrict src, size_t length);
void *memmove(void *dest, const void *src, size_t length);
void *memset(void *dest, int value, size_t length);
int memcmp(const void *left, const void *right, size_t length);
void *memchr(const void *memory, int value, size_t length);
size_t strlen(const char *text);
size_t strnlen(const char *text, size_t limit);
char *strchr(const char *text, int value);
char *strrchr(const char *text, int value);
#endif
