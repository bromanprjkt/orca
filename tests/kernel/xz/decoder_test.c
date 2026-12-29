// SPDX-License-Identifier: GPL-2.0-only
/* Decode stdin using the pinned kernel sources and write every output byte. */
#include <stdio.h>
#include "xz_config.h"

int main(void)
{
	unsigned char input[4096], output[4096];
	struct xz_buf buffer = {0};
	struct xz_dec *decoder;
	enum xz_ret result;
	int status = 1;

	xz_crc32_init();
	decoder = xz_dec_init(XZ_DYNALLOC, 32 * 1024 * 1024);
	if (!decoder)
		return 1;
	buffer.in = input;
	buffer.out = output;
	buffer.out_size = sizeof(output);
	for (;;) {
		if (buffer.in_pos == buffer.in_size) {
			buffer.in_pos = 0;
			buffer.in_size = fread(input, 1, sizeof(input), stdin);
			if (ferror(stdin))
				break;
		}
		buffer.out_pos = 0;
		result = xz_dec_run(decoder, &buffer);
		if (fwrite(output, 1, buffer.out_pos, stdout) != buffer.out_pos)
			break;
		if (result == XZ_STREAM_END) {
			if (buffer.in_pos == buffer.in_size && fgetc(stdin) == EOF && !ferror(stdin))
				status = 0;
			break;
		}
		if (result != XZ_OK)
			break;
	}
	if (fflush(stdout))
		status = 1;
	xz_dec_end(decoder);
	return status;
}
