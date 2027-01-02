CC = gcc
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../../out/native-system
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
ORCA_GPU_FIRMWARE ?= 0
ifeq ($(ORCA_GPU_FIRMWARE),1)
GPU_FIRMWARE_TARGET = $(BUILD_DIR)/gpu-vendor-table
endif

.PHONY: all clean
all: $(BUILD_DIR)/topaz-session $(BUILD_DIR)/usb-debug $(GPU_FIRMWARE_TARGET)

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/topaz-session: topaz-session.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

$(BUILD_DIR)/usb-debug: ../debug/usb-debug.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

$(BUILD_DIR)/gpu-vendor-table: gpu-vendor-table.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -lcrypto -o $@

clean:
	rm -f "$(BUILD_DIR)/topaz-session" "$(BUILD_DIR)/usb-debug"
	rm -f "$(BUILD_DIR)/gpu-vendor-table"
