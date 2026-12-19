#ifndef HOLLOW_UI_H
#define HOLLOW_UI_H

#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

typedef struct {
    cairo_t *cr;
    cairo_surface_t *target;
    int width, height;
    FT_Library ft_lib;
    FT_Face ft_face;
    cairo_font_face_t *font;
} hollow_ui;

/* Loads font from font_path, wraps target surface in a cairo context.
 * Returns 0 on success, -1 on failure. */
int hollow_ui_init(hollow_ui *ui, cairo_surface_t *target, int width, int height,
                    const char *font_path);

/* Draws the full greeter frame: dark bg, top bar with clock, ring mark,
 * login card with username + masked password dots, optional error_msg.
 * session_name is shown below the card ("session: hde  (tab to switch)"). */
void hollow_ui_draw(hollow_ui *ui, const char *username, size_t password_len,
                     const char *error_msg, const char *session_name);

void hollow_ui_destroy(hollow_ui *ui);

#endif
