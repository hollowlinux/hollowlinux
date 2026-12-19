/*
 * hollow_ui — cairo drawing routines for the greeter card, matching the
 * dark mockup: near-black bg, thin top bar, ring mark, rounded card with
 * username row + masked password field.
 */

#include "hollow_ui.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <math.h>

/* palette — matches the mockup */
#define BG_R   0.02
#define BG_G   0.02
#define BG_B   0.024
#define CARD_R 0.063
#define CARD_G 0.063
#define CARD_B 0.071
#define BORDER_R 0.137
#define BORDER_G 0.137
#define BORDER_B 0.149
#define TEXT_R 0.894
#define TEXT_G 0.894
#define TEXT_B 0.902
#define MUTED_R 0.42
#define MUTED_G 0.42
#define MUTED_B 0.44
#define RING_R 0.353
#define RING_G 0.353
#define RING_B 0.376
#define ERROR_R 0.85
#define ERROR_G 0.30
#define ERROR_B 0.30

/* sharp corners only per hollow style rules -- no rounded rects */

static void draw_ring_mark(cairo_t *cr, double cx, double cy, double scale) {
    cairo_set_source_rgb(cr, RING_R, RING_G, RING_B);
    cairo_set_line_width(cr, 10 * scale);
    cairo_arc(cr, cx, cy - 8 * scale, 30 * scale, 0, 2 * M_PI);
    cairo_stroke(cr);

    cairo_arc(cr, cx, cy - 8 * scale, 11 * scale, 0, 2 * M_PI);
    cairo_fill(cr);

    cairo_rectangle(cr, cx - 5 * scale, cy + 26 * scale, 10 * scale, 14 * scale);
    cairo_fill(cr);
}

int hollow_ui_init(hollow_ui *ui, cairo_surface_t *target, int width, int height,
                    const char *font_path) {
    memset(ui, 0, sizeof(*ui));
    ui->target = target;
    ui->width = width;
    ui->height = height;

    if (FT_Init_FreeType(&ui->ft_lib) != 0) {
        fprintf(stderr, "hollow_ui: FT_Init_FreeType failed\n");
        return -1;
    }
    if (FT_New_Face(ui->ft_lib, font_path, 0, &ui->ft_face) != 0) {
        fprintf(stderr, "hollow_ui: failed to load font %s\n", font_path);
        return -1;
    }
    ui->font = cairo_ft_font_face_create_for_ft_face(ui->ft_face, 0);

    ui->cr = cairo_create(target);
    cairo_set_font_face(ui->cr, ui->font);

    return 0;
}

void hollow_ui_draw(hollow_ui *ui, const char *username, size_t password_len,
                     const char *error_msg, const char *session_name) {
    cairo_t *cr = ui->cr;
    double w = ui->width, h = ui->height;

    /* background */
    cairo_set_source_rgb(cr, BG_R, BG_G, BG_B);
    cairo_paint(cr);

    /* top bar */
    cairo_set_source_rgb(cr, BORDER_R, BORDER_G, BORDER_B);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, 0, 36);
    cairo_line_to(cr, w, 36);
    cairo_stroke(cr);

    cairo_set_source_rgb(cr, MUTED_R, MUTED_G, MUTED_B);
    cairo_set_font_size(cr, 13);
    cairo_move_to(cr, 20, 23);
    cairo_show_text(cr, "hollow");

    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char clock_str[32];
    strftime(clock_str, sizeof(clock_str), "%d %b, %H:%M", tm);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, clock_str, &ext);
    cairo_move_to(cr, (w - ext.width) / 2, 23);
    cairo_show_text(cr, clock_str);

    /* ring mark */
    double center_x = w / 2;
    draw_ring_mark(cr, center_x, h * 0.32, 1.0);

    /* login card */
    double card_w = 320, card_h = error_msg ? 178 : 154;
    double card_x = center_x - card_w / 2;
    double card_y = h * 0.32 + 70;

    cairo_set_source_rgb(cr, CARD_R, CARD_G, CARD_B);
    cairo_rectangle(cr, card_x, card_y, card_w, card_h);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, BORDER_R, BORDER_G, BORDER_B);
    cairo_set_line_width(cr, 0.5);
    cairo_stroke(cr);

    /* avatar circle */
    double avatar_cx = card_x + 24 + 20, avatar_cy = card_y + 24 + 20;
    cairo_set_source_rgb(cr, BORDER_R, BORDER_G, BORDER_B);
    cairo_arc(cr, avatar_cx, avatar_cy, 20, 0, 2 * M_PI);
    cairo_fill(cr);

    cairo_set_source_rgb(cr, TEXT_R, TEXT_G, TEXT_B);
    cairo_set_font_size(cr, 15);
    cairo_move_to(cr, avatar_cx + 32, avatar_cy + 5);
    cairo_show_text(cr, username);

    /* password field */
    double field_y = card_y + 68;
    double field_w = card_w - 48;
    cairo_set_source_rgb(cr, BG_R, BG_G, BG_B);
    cairo_rectangle(cr, card_x + 24, field_y, field_w, 34);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, BORDER_R, BORDER_G, BORDER_B);
    cairo_set_line_width(cr, 0.5);
    cairo_stroke(cr);

    /* masked password dots */
    cairo_set_source_rgb(cr, TEXT_R, TEXT_G, TEXT_B);
    double dot_x = card_x + 24 + 12;
    double dot_y = field_y + 17;
    for (size_t i = 0; i < password_len && i < 32; i++) {
        cairo_arc(cr, dot_x + i * 12, dot_y, 3, 0, 2 * M_PI);
        cairo_fill(cr);
    }

    /* log in button */
    double btn_y = field_y + 50;
    cairo_set_source_rgb(cr, BORDER_R, BORDER_G, BORDER_B);
    cairo_rectangle(cr, card_x + 24, btn_y, field_w, 32);
    cairo_fill(cr);

    cairo_set_source_rgb(cr, 0.788, 0.788, 0.8);
    cairo_set_font_size(cr, 13);
    const char *label = "Log in";
    cairo_text_extents(cr, label, &ext);
    cairo_move_to(cr, center_x - ext.width / 2, btn_y + 21);
    cairo_show_text(cr, label);

    /* error message */
    if (error_msg) {
        cairo_set_source_rgb(cr, ERROR_R, ERROR_G, ERROR_B);
        cairo_set_font_size(cr, 12);
        cairo_text_extents(cr, error_msg, &ext);
        cairo_move_to(cr, center_x - ext.width / 2, btn_y + 50);
        cairo_show_text(cr, error_msg);
    }

    char session_line[64];
    snprintf(session_line, sizeof(session_line), "session: %s  (tab to switch)", session_name);
    cairo_set_source_rgb(cr, MUTED_R, MUTED_G, MUTED_B);
    cairo_set_font_size(cr, 11);
    cairo_text_extents(cr, session_line, &ext);
    cairo_move_to(cr, center_x - ext.width / 2, btn_y + (error_msg ? 74 : 50));
    cairo_show_text(cr, session_line);
}

void hollow_ui_destroy(hollow_ui *ui) {
    if (ui->cr) cairo_destroy(ui->cr);
    if (ui->font) cairo_font_face_destroy(ui->font);
    if (ui->ft_face) FT_Done_Face(ui->ft_face);
    if (ui->ft_lib) FT_Done_FreeType(ui->ft_lib);
}
