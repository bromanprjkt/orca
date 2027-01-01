CXX = g++
AR = ar
CXXFLAGS ?= -O2 -g
CPPFLAGS ?=
LDLIBS ?= -lutil -lrt -lpthread -lm -ldl
LDFLAGS ?=
GRAPHICS_DIR ?= ../../out/graphics
SURFACE_DIR ?= ../../out/native-surface
RUNTIME_DIR ?= ../../out/runtime
CORE_DIR ?= ../../out/core
BUILD_DIR ?= ../../out/native-ui
WARNINGS = -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include

.PHONY: all clean
all: $(BUILD_DIR)/liborca-ui.a $(BUILD_DIR)/orca-system-ui

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/toolkit.o: toolkit.cpp ../../framework/include/orca/ui.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-ui.a: $(BUILD_DIR)/toolkit.o
	$(AR) rcs $@ $<

$(BUILD_DIR)/orca-system-ui: system_ui.cpp ../../graphics/native/resources.hpp $(BUILD_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(RUNTIME_DIR)/liborca-runtime.a $(CORE_DIR)/liborca-core.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -pthread $< $(BUILD_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(RUNTIME_DIR)/liborca-runtime.a $(CORE_DIR)/liborca-core.a $(LDFLAGS) $(LDLIBS) -o $@

clean:
	rm -f "$(BUILD_DIR)/toolkit.o" "$(BUILD_DIR)/liborca-ui.a" "$(BUILD_DIR)/orca-system-ui"
