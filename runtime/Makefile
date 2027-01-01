CC = gcc
AR = ar
CFLAGS ?= -O2 -g
CPPFLAGS ?=
BUILD_DIR ?= ../out/runtime
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic

.PHONY: all clean
all: $(BUILD_DIR)/liborca-runtime.a

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/application.o: application.c ../framework/include/orca/application.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) -fPIC -c $< -o $@

$(BUILD_DIR)/liborca-runtime.a: $(BUILD_DIR)/application.o
	$(AR) rcs $@ $<

clean:
	rm -f "$(BUILD_DIR)/application.o" "$(BUILD_DIR)/liborca-runtime.a"
