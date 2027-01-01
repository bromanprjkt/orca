CXX = g++
AR = ar
CXXFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../../out/native-graphics
WARNINGS = -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include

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

$(BUILD_DIR)/compositor.o: compositor.cpp resources.hpp wire.h output.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/output.o: output.cpp output.h resources.hpp | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/orca-compositor: $(BUILD_DIR)/compositor.o $(BUILD_DIR)/output.o $(BUILD_DIR)/transport.o $(BUILD_DIR)/raster.o
	$(CXX) $(CXXFLAGS) $(WARNINGS) $(LDFLAGS) $^ -o $@

clean:
	rm -f "$(BUILD_DIR)/client.o" "$(BUILD_DIR)/transport.o" "$(BUILD_DIR)/raster.o"
	rm -f "$(BUILD_DIR)/compositor.o" "$(BUILD_DIR)/output.o"
	rm -f "$(BUILD_DIR)/liborca-surface.a" "$(BUILD_DIR)/orca-compositor"
