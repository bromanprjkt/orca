CC = gcc
AR = ar
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../../out/native-graphics
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include

.PHONY: all clean
all: $(BUILD_DIR)/liborca-surface.a $(BUILD_DIR)/orca-compositor

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/client.o: client.c wire.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/transport.o: transport.c wire.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/raster.o: ../raster.c ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-surface.a: $(BUILD_DIR)/client.o $(BUILD_DIR)/transport.o
	$(AR) rcs $@ $^

$(BUILD_DIR)/compositor.o: compositor.c wire.h output.h ../../framework/include/orca/surface.h ../../framework/include/orca/graphics.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/output.o: output.c output.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) -c $< -o $@

$(BUILD_DIR)/orca-compositor: $(BUILD_DIR)/compositor.o $(BUILD_DIR)/output.o $(BUILD_DIR)/transport.o $(BUILD_DIR)/raster.o
	$(CC) $(CFLAGS) $(WARNINGS) $(LDFLAGS) $^ -o $@

clean:
	rm -f "$(BUILD_DIR)/client.o" "$(BUILD_DIR)/transport.o" "$(BUILD_DIR)/raster.o"
	rm -f "$(BUILD_DIR)/compositor.o" "$(BUILD_DIR)/output.o"
	rm -f "$(BUILD_DIR)/liborca-surface.a" "$(BUILD_DIR)/orca-compositor"
