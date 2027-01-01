CC = gcc
AR = ar
RUSTC ?= rustc
RUST_TARGET ?=
RUSTFLAGS ?= -C opt-level=2 -C debuginfo=2
RUST_LINK_LIBS ?= -ldl -lpthread -lm
CFLAGS ?= -O2 -g
CPPFLAGS ?=
BUILD_DIR ?= ../out/runtime
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic

.PHONY: all clean
all: $(BUILD_DIR)/liborca-runtime.a

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/platform.o: platform.c platform.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fvisibility=hidden -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-runtime-rust.a: application.rs ../framework/include/orca/application.h | $(BUILD_DIR)
	$(RUSTC) --edition=2021 --crate-name orca_runtime --crate-type staticlib $(RUSTFLAGS) -D warnings -C panic=abort -C relocation-model=pic $(if $(RUST_TARGET),--target $(RUST_TARGET)) $< -o $@

$(BUILD_DIR)/liborca-runtime.a: $(BUILD_DIR)/liborca-runtime-rust.a $(BUILD_DIR)/platform.o
	cp $(BUILD_DIR)/liborca-runtime-rust.a $@
	$(AR) rcs $@ $(BUILD_DIR)/platform.o

$(BUILD_DIR)/liborca-runtime.so: $(BUILD_DIR)/liborca-runtime.a
	$(CC) -shared -Wl,--whole-archive $< -Wl,--no-whole-archive $(RUST_LINK_LIBS) -o $@

clean:
	rm -f "$(BUILD_DIR)/platform.o" "$(BUILD_DIR)/liborca-runtime-rust.a" "$(BUILD_DIR)/liborca-runtime.a" "$(BUILD_DIR)/liborca-runtime.so"
