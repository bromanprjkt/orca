CC = gcc
AR = ar
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
GRAPHICS_DIR ?= ../../out/graphics
SURFACE_DIR ?= ../../out/native-surface
RUNTIME_DIR ?= ../../out/runtime
CORE_DIR ?= ../../out/core
BUILD_DIR ?= ../../out/native-ui
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include

.PHONY: all clean
all: $(BUILD_DIR)/liborca-ui.a $(BUILD_DIR)/orca-system-ui

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/toolkit.o: toolkit.c ../../framework/include/orca/ui.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-ui.a: $(BUILD_DIR)/toolkit.o
	$(AR) rcs $@ $<

$(BUILD_DIR)/orca-system-ui: system_ui.c $(BUILD_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(RUNTIME_DIR)/liborca-runtime.a $(CORE_DIR)/liborca-core.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -pthread $< $(BUILD_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(RUNTIME_DIR)/liborca-runtime.a $(CORE_DIR)/liborca-core.a $(LDFLAGS) -o $@

clean:
	rm -f "$(BUILD_DIR)/toolkit.o" "$(BUILD_DIR)/liborca-ui.a" "$(BUILD_DIR)/orca-system-ui"
