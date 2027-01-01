CC = gcc
RUSTC ?= rustc
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
RUSTFLAGS ?= -C opt-level=2 -C debuginfo=2
RUST_TARGET ?=
RUST_LINK_LIBS ?= -lutil -lrt -lpthread -lm -ldl
BUILD_DIR ?= ../out/core
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
RUST_OPTIONS = --edition=2021 --crate-name orca_core -D warnings -C panic=abort -C relocation-model=pic
ifneq ($(strip $(RUST_TARGET)),)
RUST_OPTIONS += --target $(RUST_TARGET)
endif

.PHONY: all clean
all: $(BUILD_DIR)/liborca-core.a $(BUILD_DIR)/orca-power

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/liborca-core.a: power/power_supply.rs ../framework/include/orca/power.h | $(BUILD_DIR)
	$(RUSTC) $(RUSTFLAGS) $(RUST_OPTIONS) --crate-type staticlib $< -o $@

$(BUILD_DIR)/liborca-core.so: power/power_supply.rs ../framework/include/orca/power.h | $(BUILD_DIR)
	$(RUSTC) $(RUSTFLAGS) $(RUST_OPTIONS) --crate-type cdylib $< -o $@

$(BUILD_DIR)/orca-power: power/power-info.c ../framework/include/orca/power.h $(BUILD_DIR)/liborca-core.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(LDFLAGS) $< $(BUILD_DIR)/liborca-core.a $(RUST_LINK_LIBS) -o $@

clean:
	rm -f "$(BUILD_DIR)/liborca-core.a" "$(BUILD_DIR)/liborca-core.so" "$(BUILD_DIR)/orca-power"
