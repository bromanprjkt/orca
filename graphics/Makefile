CXX = g++
AR = ar
CXXFLAGS ?= -O2 -g
CPPFLAGS ?=
BUILD_DIR ?= ../out/graphics
WARNINGS = -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic

.PHONY: all clean
all: $(BUILD_DIR)/liborca-graphics.a

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/raster.o: raster.cpp ../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARNINGS) -I../framework/include -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-graphics.a: $(BUILD_DIR)/raster.o
	$(AR) rcs $@ $<

clean:
	rm -f "$(BUILD_DIR)/raster.o" "$(BUILD_DIR)/liborca-graphics.a"
