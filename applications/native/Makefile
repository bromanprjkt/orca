CC = gcc
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?= -lstdc++
BUILD_DIR ?= ../../out/native-applications
UI_DIR ?= ../../out/native-ui
GRAPHICS_DIR ?= ../../out/graphics
SURFACE_DIR ?= ../../out/native-surface
WARNINGS = -std=c11 -Wall -Wextra -Werror -pedantic
INCLUDES = -I../../framework/include
BUNDLE = $(BUILD_DIR)/org.orca.calculator
TERMINAL_BUNDLE = $(BUILD_DIR)/org.orca.terminal

.PHONY: all clean
all: $(BUNDLE)/orca-calculator $(BUNDLE)/application.conf $(TERMINAL_BUNDLE)/orca-terminal $(TERMINAL_BUNDLE)/application.conf

$(BUNDLE):
	mkdir -p "$@"
	chmod 0755 "$@"

$(BUNDLE)/orca-calculator: calculator.c calculator_engine.c calculator_engine.h $(UI_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a | $(BUNDLE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) calculator.c calculator_engine.c $(UI_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(LDFLAGS) $(LDLIBS) -o $@
	chmod 0755 "$@"

$(BUNDLE)/application.conf: org.orca.calculator/application.conf | $(BUNDLE)
	install -m 0644 $< $@

$(TERMINAL_BUNDLE):
	mkdir -p "$@"
	chmod 0755 "$@"

$(TERMINAL_BUNDLE)/orca-terminal: terminal.c terminal_model.c terminal_pty.c terminal.h $(UI_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a | $(TERMINAL_BUNDLE)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARNINGS) $(INCLUDES) terminal.c terminal_model.c terminal_pty.c $(UI_DIR)/liborca-ui.a $(SURFACE_DIR)/liborca-surface.a $(GRAPHICS_DIR)/liborca-graphics.a $(LDFLAGS) $(LDLIBS) -o $@
	chmod 0755 "$@"

$(TERMINAL_BUNDLE)/application.conf: org.orca.terminal/application.conf | $(TERMINAL_BUNDLE)
	install -m 0644 $< $@

clean:
	rm -f "$(BUNDLE)/orca-calculator" "$(BUNDLE)/application.conf"
	rm -f "$(TERMINAL_BUNDLE)/orca-terminal" "$(TERMINAL_BUNDLE)/application.conf"
