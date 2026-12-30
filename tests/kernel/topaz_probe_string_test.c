// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
	unsigned char data[32], other[32];
	char text[] = "ABCA";
	unsigned int i;

	memset(data, 0xa5, sizeof(data));
	for (i = 0; i < sizeof(data); i++)
		assert(data[i] == 0xa5);
	assert(memcpy(other, data, sizeof(data)) == other);
	assert(!memcmp(data, other, sizeof(data)));
	other[31] = 0xff;
	assert(memcmp(data, other, sizeof(data)) < 0);
	assert(memcmp(other, data, sizeof(data)) > 0);
	assert(!memcmp(data, other, 0));
	assert(memchr(other, 0xff, sizeof(other)) == other + 31);
	assert(!memchr(other, 0xff, 31));
	assert(!memchr(other, 0xa5, 0));
	memcpy(data, "0123456789", 11);
	memmove(data + 2, data, 8);
	assert(!memcmp(data, "0101234567", 10));
	memmove(data, data + 2, 8);
	assert(!memcmp(data, "01234567", 8));
	assert(memmove(data, data, sizeof(data)) == data);
	assert(strlen(text) == 4 && strlen("") == 0);
	assert(strnlen(text, 0) == 0 && strnlen(text, 2) == 2 && strnlen(text, 8) == 4);
	assert(strchr(text, 'A') == text && strrchr(text, 'A') == text + 3);
	assert(strchr(text, 0) == text + 4 && strrchr(text, 0) == text + 4);
	assert(!strchr(text, 'X') && !strrchr(text, 'X'));
	puts("Probe string runtime tests passed");
	return 0;
}
