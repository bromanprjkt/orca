// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define PROTOCOL "ORCA_DEBUG/1"
#define PAYLOAD_LIMIT 49152
#define LINE_LIMIT 96
#define DEBUG_UID 65532

static volatile sig_atomic_t stopping;

static void stop_server(int number)
{
	(void)number;
	stopping = 1;
}

static int64_t milliseconds(void)
{
	struct timespec now;

	if (clock_gettime(CLOCK_MONOTONIC, &now))
		return -1;
	return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int write_all(int fd, const void *data, size_t size)
{
	const unsigned char *next = data;
	const int64_t deadline = milliseconds() + 3000;

	while (size && !stopping) {
		int64_t remaining = deadline - milliseconds();
		struct pollfd port = { .fd = fd, .events = POLLOUT };
		ssize_t written;
		int result;

		if (remaining <= 0)
			return -1;
		result = poll(&port, 1, (int)remaining);
		if (result < 0 && errno == EINTR)
			continue;
		if (result <= 0 || port.revents & (POLLERR | POLLHUP | POLLNVAL))
			return -1;
		written = write(fd, next, size);
		if (written < 0 && (errno == EINTR || errno == EAGAIN))
			continue;
		if (written <= 0)
			return -1;
		next += written;
		size -= (size_t)written;
	}
	return size ? -1 : 0;
}

static int respond(int output, unsigned int id, const char *status,
		   const char *payload, size_t size)
{
	char header[96];
	int length = snprintf(header, sizeof(header), PROTOCOL " %u %s %zu\n", id, status, size);

	if (length <= 0 || (size_t)length >= sizeof(header) || size > PAYLOAD_LIMIT)
		return -1;
	if (write_all(output, header, (size_t)length))
		return -1;
	return write_all(output, payload, size);
}

/* Diagnostics have fixed filenames. The wire protocol never accepts a path. */
static const struct {
	const char *command;
	const char *filename;
} commands[] = {
	{ "STATUS", "status" }, { "SNAPSHOT", "snapshot" },
	{ "KERNEL", "kernel" }, { "FRAMES", "frames" }, { "INPUT", "input" },
};

static bool sensitive_line(const char *line)
{
	static const char *const words[] = {
		"serial", "imei", "password", "token", "private_key", "mac address",
	};

	for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
		if (strcasestr(line, words[i]))
			return true;
	for (const char *p = line; strlen(p) >= 17; p++) {
		bool mac = true;

		for (size_t i = 0; i < 17; i++)
			if (i % 3 == 2 ? p[i] != ':' : !isxdigit((unsigned char)p[i]))
				mac = false;
		if (mac)
			return true;
	}
	return false;
}

static int read_diagnostic(int directory, const char *name, char *payload, size_t *used)
{
	struct stat info;
	char line[1024];
	int fd = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
	FILE *file;

	*used = 0;
	if (fd < 0)
		return -1;
	if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size > 512 * 1024) {
		close(fd);
		return -1;
	}
	file = fdopen(fd, "r");
	if (!file) {
		close(fd);
		return -1;
	}
	while (*used < PAYLOAD_LIMIT - sizeof(line) && fgets(line, sizeof(line), file)) {
		size_t length = strlen(line);
		bool complete = length && line[length - 1] == '\n';

		/* Discard an entire oversized line, including its continuation. */
		if (!complete && !feof(file)) {
			int value;

			while ((value = fgetc(file)) != EOF && value != '\n')
				;
			continue;
		}
		if (sensitive_line(line))
			continue;
		for (size_t i = 0; i < length; i++) {
			unsigned char value = (unsigned char)line[i];

			if (value == '\n' || value == '\t' || (value >= 32 && value != 127))
				payload[(*used)++] = (char)value;
		}
	}
	fclose(file);
	return 0;
}

static int request(int directory, int output, const char *line, bool *negotiated)
{
	static const char hello[] = "{\"project\":\"ORCA\",\"protocol\":1,\"read_only\":true,"
		"\"commands\":[\"HELLO\",\"STATUS\",\"SNAPSHOT\",\"KERNEL\",\"FRAMES\",\"INPUT\"]}\n";
	char version[20], sequence[16], command[16], extra;
	unsigned long value;
	unsigned int id = 0;
	char *end;

	if (sscanf(line, "%19s %15s %15s %c", version, sequence, command, &extra) != 3 ||
	    strcmp(version, PROTOCOL) || !sequence[0] ||
	    strspn(sequence, "0123456789") != strlen(sequence))
		return respond(output, 0, "ERROR", "Invalid request\n", 16);
	errno = 0;
	value = strtoul(sequence, &end, 10);
	if (errno || *end || value == 0 || value > INT32_MAX)
		return respond(output, 0, "ERROR", "Invalid sequence\n", 17);
	id = (unsigned int)value;
	if (!strcmp(command, "HELLO")) {
		*negotiated = true;
		return respond(output, id, "OK", hello, sizeof(hello) - 1);
	}
	if (!*negotiated)
		return respond(output, id, "ERROR", "HELLO required\n", 15);
	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
		char payload[PAYLOAD_LIMIT];
		size_t used;

		if (strcmp(command, commands[i].command))
			continue;
		if (read_diagnostic(directory, commands[i].filename, payload, &used))
			return respond(output, id, "UNAVAILABLE", "Diagnostic unavailable\n", 23);
		return respond(output, id, "OK", payload, used);
	}
	return respond(output, id, "ERROR", "Unknown command\n", 16);
}

static int serve(int input, int output, int directory)
{
	char line[LINE_LIMIT];
	size_t used = 0;
	bool overflow = false, invalid = false, negotiated = false;
	int64_t started = 0;

	while (!stopping) {
		struct pollfd port = { .fd = input, .events = POLLIN };
		unsigned char byte;
		int ready = poll(&port, 1, 250);

		if (ready < 0 && errno == EINTR)
			continue;
		if (ready < 0 || port.revents & (POLLERR | POLLNVAL))
			return -1;
		if (started && milliseconds() - started > 3000) {
			used = 0;
			overflow = invalid = false;
			started = 0;
		}
		if (!(port.revents & POLLIN)) {
			if (port.revents & POLLHUP)
				return 0;
			continue;
		}
		ssize_t count = read(input, &byte, 1);

		if (count < 0 && (errno == EINTR || errno == EAGAIN))
			continue;
		if (count <= 0)
			return 0;
		if (!started)
			started = milliseconds();
		if (byte == '\n') {
			int result;

			line[used] = '\0';
			if (overflow || invalid)
				result = respond(output, 0, "ERROR", "Invalid request\n", 16);
			else
				result = request(directory, output, line, &negotiated);
			if (result)
				return -1;
			used = 0;
			overflow = invalid = false;
			started = 0;
			/* Bound request processing to ten responses per second. */
			struct timespec pause = { .tv_nsec = 100000000 };

			nanosleep(&pause, NULL);
		} else if (byte < 32 || byte > 126) {
			invalid = true;
		} else if (used + 1 < sizeof(line)) {
			line[used++] = (char)byte;
		} else {
			overflow = true;
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *state = "/run/orca/debug";
	bool standard_io = false;
	int directory;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--stdio"))
			standard_io = true;
		else if (!strcmp(argv[i], "--state") && i + 1 < argc)
			state = argv[++i];
		else
			return 2;
	}
	umask(077);
	if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
		return 1;
	directory = open(state, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
	if (directory < 0)
		return 1;
	signal(SIGPIPE, SIG_IGN);
	signal(SIGTERM, stop_server);
	signal(SIGINT, stop_server);
	if (standard_io) {
		int result = serve(STDIN_FILENO, STDOUT_FILENO, directory);

		close(directory);
		return result ? 1 : 0;
	}
	while (!stopping) {
		struct termios settings;
		int fd = open("/dev/ttyGS0", O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);

		if (fd < 0) {
			/* Let the supervisor reopen a device recreated by the gadget driver. */
			if (geteuid() != 0)
				return 1;
			sleep(1);
			continue;
		}
		if (!isatty(fd) || tcgetattr(fd, &settings)) {
			close(fd);
			return 1;
		}
		cfmakeraw(&settings);
		settings.c_cflag |= CLOCAL | CREAD;
		if (tcsetattr(fd, TCSANOW, &settings)) {
			close(fd);
			return 1;
		}
		if (geteuid() == 0 &&
		    (fchown(fd, DEBUG_UID, DEBUG_UID) || fchmod(fd, 0600) ||
		     setgroups(0, NULL) || setgid(DEBUG_UID) || setuid(DEBUG_UID))) {
			close(fd);
			return 1;
		}
		(void)serve(fd, fd, directory);
		close(fd);
		sleep(1);
	}
	close(directory);
	return 0;
}
