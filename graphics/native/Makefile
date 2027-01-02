CXX = g++
AR = ar
CXXFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
PKG_CONFIG ?= pkg-config
ORCA_GPU ?= 0
BUILD_DIR ?= ../../out/native-graphics
WARNINGS = -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include
COMPOSITOR_OBJECT = $(BUILD_DIR)/compositor.o
GPU_OBJECTS =
GPU_LIBS =

ifeq ($(ORCA_GPU),1)
GPU_PACKAGES = egl glesv2 gbm libdrm
ifeq ($(shell $(PKG_CONFIG) --exists $(GPU_PACKAGES) && echo yes),)
$(error ORCA_GPU=1 requires pkg-config modules egl glesv2 gbm libdrm)
endif
GPU_FLAGS = -DORCA_HAVE_GPU=1 $(shell $(PKG_CONFIG) --cflags $(GPU_PACKAGES))
GPU_LIBS = $(shell $(PKG_CONFIG) --libs $(GPU_PACKAGES))
GPU_OBJECTS = $(BUILD_DIR)/gpu.o
COMPOSITOR_OBJECT = $(BUILD_DIR)/compositor-gpu.o
else ifneq ($(ORCA_GPU),0)
$(error ORCA_GPU must be 0 or 1)
endif

.PHONY: all clean
all: $(BUILD_DIR)/liborca-surface.a $(BUILD_DIR)/orca-compositor

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/client.o: client.cpp wire.h resources.hpp ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/transport.o: transport.cpp wire.h resources.hpp ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/raster.o: ../raster.cpp ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-surface.a: $(BUILD_DIR)/client.o $(BUILD_DIR)/transport.o
	$(AR) rcs $@ $^

$(BUILD_DIR)/compositor.o: compositor.cpp resources.hpp gpu.hpp wire.h output.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/compositor-gpu.o: compositor.cpp resources.hpp gpu.hpp wire.h output.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(GPU_FLAGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/gpu.o: gpu.cpp gpu.hpp gpu_policy.hpp gpu_shaders.hpp resources.hpp | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(GPU_FLAGS) -c $< -o $@

$(BUILD_DIR)/output.o: output.cpp output.h resources.hpp | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

.PHONY: force-backend
force-backend:

$(BUILD_DIR)/gpu-mode: force-backend | $(BUILD_DIR)
	@printf '%s\n' '$(ORCA_GPU)' | cmp -s - "$@" || printf '%s\n' '$(ORCA_GPU)' > "$@"

$(BUILD_DIR)/orca-compositor: $(COMPOSITOR_OBJECT) $(BUILD_DIR)/output.o $(BUILD_DIR)/transport.o $(BUILD_DIR)/raster.o $(GPU_OBJECTS) $(BUILD_DIR)/gpu-mode
	$(CXX) $(CXXFLAGS) $(WARNINGS) $(LDFLAGS) $(filter %.o,$^) $(GPU_LIBS) -o $@

clean:
	rm -f "$(BUILD_DIR)/client.o" "$(BUILD_DIR)/transport.o" "$(BUILD_DIR)/raster.o"
	rm -f "$(BUILD_DIR)/compositor.o" "$(BUILD_DIR)/output.o"
	rm -f "$(BUILD_DIR)/compositor-gpu.o" "$(BUILD_DIR)/gpu.o" "$(BUILD_DIR)/gpu-mode"
	rm -f "$(BUILD_DIR)/liborca-surface.a" "$(BUILD_DIR)/orca-compositor"
