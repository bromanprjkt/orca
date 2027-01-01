#ifndef ORCA_UI_H
#define ORCA_UI_H

#include <orca/graphics.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Experimental immediate-mode C UI API. Pixels and the destination surface
 * remain owned by the caller. No display server or toolkit dependency is used.
 */
#define ORCA_UI_API_VERSION 1u
#define ORCA_UI_TEXT_MAXIMUM 256u

struct orca_ui_context {
    uint32_t api_version;
    struct orca_graphics_surface surface;
    struct orca_graphics_rect clip;
};

struct orca_ui_pointer {
    uint32_t active_id;
    int32_t x;
    int32_t y;
    int down;
};

/* Init checks the writable pixel layout. Each drawing operation checks the
 * context again. A failed init leaves out intact. Colors must be premultiplied.
 */
int orca_ui_init(struct orca_ui_context *out, const struct orca_graphics_surface *surface);
int orca_ui_clear(struct orca_ui_context *context, struct orca_graphics_color color);
int orca_ui_panel(struct orca_ui_context *context, struct orca_graphics_rect rectangle,
                  uint32_t radius, struct orca_graphics_color color);

/* Initial text uses original simple 5x7 glyphs. ASCII lowercase is rendered as
 * uppercase. Printable ASCII only, no shaping, Unicode or font fallback.
 * Maximum 256 characters and scale 1..8. Input is checked before drawing.
 * Unsupported text returns -EILSEQ, overlong text -E2BIG. Width includes one
 * cell of space after each glyph. Empty text is allowed.
 */
int orca_ui_text_width(const char *text, uint32_t scale, uint32_t *out);
int orca_ui_text(struct orca_ui_context *context, int32_t x, int32_t y,
                 const char *text, uint32_t scale, struct orca_graphics_color color);
int orca_ui_button(struct orca_ui_context *context, struct orca_graphics_rect rectangle,
                   const char *text, uint32_t scale, int pressed,
                   struct orca_graphics_color background, struct orca_graphics_color foreground);

/* Bounds are half-open. Control IDs are nonzero and unique per screen. A press
 * captures only a hit control when none is active. Release activates only that
 * captured control when released inside it, then clears capture. Reset the
 * pointer on focus loss or lock so stale input cannot activate controls.
 */
int orca_ui_contains(struct orca_graphics_rect rectangle, int32_t x, int32_t y);
int orca_ui_press(struct orca_ui_pointer *pointer, uint32_t id,
                  struct orca_graphics_rect rectangle, int32_t x, int32_t y);
int orca_ui_release(struct orca_ui_pointer *pointer, uint32_t id,
                    struct orca_graphics_rect rectangle, int32_t x, int32_t y);
void orca_ui_cancel(struct orca_ui_pointer *pointer);

#ifdef __cplusplus
}
#endif
#endif
