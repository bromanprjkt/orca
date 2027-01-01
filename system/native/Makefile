CC = gcc
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../../out/native-system
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic

.PHONY: all clean
all: $(BUILD_DIR)/topaz-session $(BUILD_DIR)/usb-debug

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/topaz-session: topaz-session.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

$(BUILD_DIR)/usb-debug: ../debug/usb-debug.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

clean:
	rm -f "$(BUILD_DIR)/topaz-session" "$(BUILD_DIR)/usb-debug"
