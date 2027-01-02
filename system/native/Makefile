CC = gcc
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../../out/native-system
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
ORCA_GPU_FIRMWARE ?= 0
RADIO_INCLUDE = ../../device/xiaomi/redmi-note-12-4g/kernel/include
ifeq ($(ORCA_GPU_FIRMWARE),1)
GPU_FIRMWARE_TARGET = $(BUILD_DIR)/gpu-vendor-table
endif

.PHONY: all clean
all: $(BUILD_DIR)/topaz-session $(BUILD_DIR)/usb-debug $(BUILD_DIR)/radio-mdt-validate $(GPU_FIRMWARE_TARGET)

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/topaz-session: topaz-session.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

$(BUILD_DIR)/usb-debug: ../debug/usb-debug.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -o $@

$(BUILD_DIR)/gpu-vendor-table: gpu-vendor-table.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $< $(LDFLAGS) -lcrypto -o $@

$(BUILD_DIR)/radio-mdt-validate: radio-firmware-check.c $(RADIO_INCLUDE)/linux/soc/qcom/mdt-elf64.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -I$(RADIO_INCLUDE) $< $(LDFLAGS) -o $@

clean:
	rm -f "$(BUILD_DIR)/topaz-session" "$(BUILD_DIR)/usb-debug"
	rm -f "$(BUILD_DIR)/gpu-vendor-table"
	rm -f "$(BUILD_DIR)/radio-mdt-validate"
