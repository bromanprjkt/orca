CC = gcc
AR = ar
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
BUILD_DIR ?= ../out/core
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic

.PHONY: all clean
all: $(BUILD_DIR)/liborca-core.a $(BUILD_DIR)/orca-power

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/power_supply.o: power/power_supply.c ../framework/include/orca/power.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-core.a: $(BUILD_DIR)/power_supply.o
	$(AR) rcs $@ $<

$(BUILD_DIR)/orca-power: power/power-info.c ../framework/include/orca/power.h $(BUILD_DIR)/liborca-core.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(LDFLAGS) $< $(BUILD_DIR)/liborca-core.a -o $@

clean:
	rm -f "$(BUILD_DIR)/power_supply.o" "$(BUILD_DIR)/liborca-core.a" "$(BUILD_DIR)/orca-power"
