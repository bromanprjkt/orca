// SPDX-License-Identifier: GPL-2.0-only
#include <stdint.h>
#include <string.h>

void *memcpy(void *restrict dest, const void *restrict src, size_t length)
{
	unsigned char *out = dest;
	const unsigned char *in = src;
	size_t i;

	for (i = 0; i < length; i++)
		out[i] = in[i];
	return dest;
}

void *memmove(void *dest, const void *src, size_t length)
{
	unsigned char *out = dest;
	const unsigned char *in = src;
	size_t i;

	if ((uintptr_t)out <= (uintptr_t)in) {
		for (i = 0; i < length; i++)
			out[i] = in[i];
	} else {
		for (i = length; i; i--)
			out[i - 1] = in[i - 1];
	}
	return dest;
}

void *memset(void *dest, int value, size_t length)
{
	unsigned char *out = dest;
	size_t i;

	for (i = 0; i < length; i++)
		out[i] = value;
	return dest;
}

int memcmp(const void *left, const void *right, size_t length)
{
	const unsigned char *a = left, *b = right;
	size_t i;

	for (i = 0; i < length; i++)
		if (a[i] != b[i])
			return (int)a[i] - b[i];
	return 0;
}

void *memchr(const void *memory, int value, size_t length)
{
	const unsigned char *bytes = memory;
	size_t i;

	for (i = 0; i < length; i++)
		if (bytes[i] == (unsigned char)value)
			return (void *)(bytes + i);
	return NULL;
}

size_t strnlen(const char *text, size_t limit)
{
	size_t i;

	for (i = 0; i < limit && text[i]; i++)
		;
	return i;
}

size_t strlen(const char *text)
{
	return strnlen(text, (size_t)-1);
}

char *strchr(const char *text, int value)
{
	do {
		if ((unsigned char)*text == (unsigned char)value)
			return (char *)text;
	} while (*text++);
	return NULL;
}

char *strrchr(const char *text, int value)
{
	const char *found = NULL;

	do {
		if ((unsigned char)*text == (unsigned char)value)
			found = text;
	} while (*text++);
	return (char *)found;
}
