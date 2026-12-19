/* hollow-settings -- panel position/tray/clock settings window */

#include <gtk/gtk.h>
#include <xfconf/xfconf.h>
#include <string.h>
#include <stdio.h>

#define PANEL_CHANNEL_NAME "xfce4-panel"
#define PANEL_ID 1

static XfconfChannel *channel;
static gint tray_plugin_id = -1;
static gint clock_plugin_id = -1;

static const char *CSS =
    "* { border-radius: 0; outline: none; }\n"
    "window, headerbar { background-color: #0a0a0a; color: #d6d6d6; }\n"
    "headerbar { border-bottom: 1px solid #242424; box-shadow: none; }\n"
    "stacksidebar { background-color: #08090a; border-right: 1px solid #242424; }\n"
    "stacksidebar row { color: #777777; padding: 6px 4px; }\n"
    "stacksidebar row:selected { background-color: rgba(255,255,255,0.06); color: #d6d6d6; }\n"
    "label { color: #d6d6d6; }\n"
    "label.hde-muted { color: #777777; }\n"
    "button { background-color: #0d0d0d; color: #777777; border: 1px solid #242424; box-shadow: none; }\n"
    "button:checked { background-color: #8c8c8c; color: #0a0a0a; }\n"
    "spinbutton, entry { background-color: #0d0d0d; color: #d6d6d6; border: 1px solid #242424; box-shadow: none; }\n";

static void apply_css(void) {
    GtkCssProvider *provider = gtk_css_provider_new();
    gtk_css_provider_load_from_data(provider, CSS, -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

/* -1 if not found */
static gint find_plugin_id(const char *plugin_type) {
    gchar prop[64];
    g_snprintf(prop, sizeof(prop), "/panels/panel-%d/plugin-ids", PANEL_ID);

    GPtrArray *ids = xfconf_channel_get_arrayv(channel, prop);
    if (!ids) return -1;

    gint found = -1;
    for (guint i = 0; i < ids->len; i++) {
        GValue *val = g_ptr_array_index(ids, i);
        gint id = g_value_get_int(val);
        gchar idprop[64];
        g_snprintf(idprop, sizeof(idprop), "/plugins/plugin-%d", id);
        gchar *type = xfconf_channel_get_string(channel, idprop, "");
        if (g_strcmp0(type, plugin_type) == 0) {
            found = id;
            g_free(type);
            break;
        }
        g_free(type);
    }
    xfconf_array_free(ids);
    return found;
}

/* ---- position page ---- */

static GtkWidget *pos_buttons[4]; /* top, bottom, left, right */
static const char *pos_names[4] = { "top", "bottom", "left", "right" };
static const char *pos_values[4] = {
    "p=11;x=0;y=0", "p=12;x=0;y=0", "p=5;x=0;y=0", "p=1;x=0;y=0"
};

static int pos_index_from_string(const char *s) {
    if (!s) return 0;
    if (strncmp(s, "p=11", 4) == 0) return 0;
    if (strncmp(s, "p=12", 4) == 0) return 1;
    if (strncmp(s, "p=5", 3) == 0) return 2;
    if (strncmp(s, "p=1", 3) == 0) return 3;
    return 0;
}

static void on_pos_clicked(GtkButton *btn, gpointer user_data) {
    int idx = GPOINTER_TO_INT(user_data);
    for (int i = 0; i < 4; i++)
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pos_buttons[i]), i == idx);

    gchar prop[64];
    g_snprintf(prop, sizeof(prop), "/panels/panel-%d/position", PANEL_ID);
    xfconf_channel_set_string(channel, prop, pos_values[idx]);
    (void)btn;
}

static GtkWidget *build_position_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);

    GtkWidget *title = gtk_label_new("panel position");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 0);

    GtkWidget *desc = gtk_label_new("which edge of the screen the panel sits on.");
    gtk_style_context_add_class(gtk_widget_get_style_context(desc), "hde-muted");
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), desc, FALSE, FALSE, 0);

    GtkWidget *btn_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_top(btn_row, 10);

    gchar prop[64];
    g_snprintf(prop, sizeof(prop), "/panels/panel-%d/position", PANEL_ID);
    gchar *current = xfconf_channel_get_string(channel, prop, "p=11;x=0;y=0");
    int current_idx = pos_index_from_string(current);
    g_free(current);

    for (int i = 0; i < 4; i++) {
        pos_buttons[i] = gtk_toggle_button_new_with_label(pos_names[i]);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(pos_buttons[i]), i == current_idx);
        g_signal_connect(pos_buttons[i], "clicked", G_CALLBACK(on_pos_clicked), GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(btn_row), pos_buttons[i], FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), btn_row, FALSE, FALSE, 0);

    return box;
}

/* ---- system tray page ---- */

static GtkWidget *collapse_buttons[2]; /* collapse, show-all */

static void on_collapse_clicked(GtkButton *btn, gpointer user_data) {
    int collapse = GPOINTER_TO_INT(user_data);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(collapse_buttons[0]), collapse);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(collapse_buttons[1]), !collapse);

    if (tray_plugin_id >= 0) {
        gchar prop[64];
        g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/hide-new-items", tray_plugin_id);
        xfconf_channel_set_bool(channel, prop, collapse);
    }
    (void)btn;
}

static void on_icons_per_row_changed(GtkSpinButton *spin, gpointer user_data) {
    if (tray_plugin_id >= 0) {
        gchar prop[64];
        g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/icons-per-row", tray_plugin_id);
        xfconf_channel_set_int(channel, prop, gtk_spin_button_get_value_as_int(spin));
    }
    (void)user_data;
}

static GtkWidget *build_tray_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);

    GtkWidget *title = gtk_label_new("system tray");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 0);

    GtkWidget *desc = gtk_label_new("new icons are hidden until the tray is expanded.");
    gtk_style_context_add_class(gtk_widget_get_style_context(desc), "hde-muted");
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), desc, FALSE, FALSE, 0);

    if (tray_plugin_id < 0) {
        GtkWidget *warn = gtk_label_new("systray plugin not found on this panel.");
        gtk_style_context_add_class(gtk_widget_get_style_context(warn), "hde-muted");
        gtk_widget_set_halign(warn, GTK_ALIGN_START);
        gtk_widget_set_margin_top(warn, 10);
        gtk_box_pack_start(GTK_BOX(box), warn, FALSE, FALSE, 0);
        return box;
    }

    gchar prop[64];
    g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/hide-new-items", tray_plugin_id);
    gboolean collapse_now = xfconf_channel_get_bool(channel, prop, TRUE);

    GtkWidget *seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_top(seg, 10);
    collapse_buttons[0] = gtk_toggle_button_new_with_label("collapse by default");
    collapse_buttons[1] = gtk_toggle_button_new_with_label("show all icons");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(collapse_buttons[0]), collapse_now);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(collapse_buttons[1]), !collapse_now);
    g_signal_connect(collapse_buttons[0], "clicked", G_CALLBACK(on_collapse_clicked), GINT_TO_POINTER(TRUE));
    g_signal_connect(collapse_buttons[1], "clicked", G_CALLBACK(on_collapse_clicked), GINT_TO_POINTER(FALSE));
    gtk_box_pack_start(GTK_BOX(seg), collapse_buttons[0], FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(seg), collapse_buttons[1], FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), seg, FALSE, FALSE, 0);

    GtkWidget *row_label = gtk_label_new("icons per row before wrapping");
    gtk_style_context_add_class(gtk_widget_get_style_context(row_label), "hde-muted");
    gtk_widget_set_halign(row_label, GTK_ALIGN_START);
    gtk_widget_set_margin_top(row_label, 16);
    gtk_box_pack_start(GTK_BOX(box), row_label, FALSE, FALSE, 0);

    g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/icons-per-row", tray_plugin_id);
    gint rows_now = xfconf_channel_get_int(channel, prop, 7);
    if (rows_now <= 0) rows_now = 7; /* 0 = auto */

    GtkAdjustment *adj = gtk_adjustment_new(rows_now, 1, 32, 1, 2, 0);
    GtkWidget *spin = gtk_spin_button_new(adj, 1, 0);
    gtk_widget_set_halign(spin, GTK_ALIGN_START);
    g_signal_connect(spin, "value-changed", G_CALLBACK(on_icons_per_row_changed), NULL);
    gtk_box_pack_start(GTK_BOX(box), spin, FALSE, FALSE, 0);

    GtkWidget *exempt_label = gtk_label_new("always visible, never collapsed");
    gtk_style_context_add_class(gtk_widget_get_style_context(exempt_label), "hde-muted");
    gtk_widget_set_halign(exempt_label, GTK_ALIGN_START);
    gtk_widget_set_margin_top(exempt_label, 16);
    gtk_box_pack_start(GTK_BOX(box), exempt_label, FALSE, FALSE, 0);

    const char *exempt[] = { "clock", "volume", "network", "keyboard layout" };
    for (guint i = 0; i < G_N_ELEMENTS(exempt); i++) {
        GtkWidget *l = gtk_label_new(exempt[i]);
        gtk_widget_set_halign(l, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    }

    return box;
}

/* ---- clock page ---- */

static GtkWidget *seconds_buttons[2];
static GtkWidget *clock_preview;

static void on_seconds_clicked(GtkButton *btn, gpointer user_data) {
    int show_seconds = GPOINTER_TO_INT(user_data);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(seconds_buttons[0]), show_seconds);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(seconds_buttons[1]), !show_seconds);
    gtk_label_set_text(GTK_LABEL(clock_preview), show_seconds ? "14:32:07" : "14:32");

    if (clock_plugin_id >= 0) {
        gchar prop[64];
        g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/show-seconds", clock_plugin_id);
        xfconf_channel_set_bool(channel, prop, show_seconds);
    }
    (void)btn;
}

static GtkWidget *build_clock_page(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);

    GtkWidget *title = gtk_label_new("clock");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 0);

    GtkWidget *desc = gtk_label_new("format shown in the panel.");
    gtk_style_context_add_class(gtk_widget_get_style_context(desc), "hde-muted");
    gtk_widget_set_halign(desc, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), desc, FALSE, FALSE, 0);

    if (clock_plugin_id < 0) {
        GtkWidget *warn = gtk_label_new("clock plugin not found on this panel.");
        gtk_style_context_add_class(gtk_widget_get_style_context(warn), "hde-muted");
        gtk_widget_set_halign(warn, GTK_ALIGN_START);
        gtk_widget_set_margin_top(warn, 10);
        gtk_box_pack_start(GTK_BOX(box), warn, FALSE, FALSE, 0);
        return box;
    }

    gchar prop[64];
    g_snprintf(prop, sizeof(prop), "/plugins/plugin-%d/show-seconds", clock_plugin_id);
    gboolean seconds_now = xfconf_channel_get_bool(channel, prop, TRUE);

    GtkWidget *seg = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_top(seg, 10);
    seconds_buttons[0] = gtk_toggle_button_new_with_label("show seconds");
    seconds_buttons[1] = gtk_toggle_button_new_with_label("hide seconds");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(seconds_buttons[0]), seconds_now);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(seconds_buttons[1]), !seconds_now);
    g_signal_connect(seconds_buttons[0], "clicked", G_CALLBACK(on_seconds_clicked), GINT_TO_POINTER(TRUE));
    g_signal_connect(seconds_buttons[1], "clicked", G_CALLBACK(on_seconds_clicked), GINT_TO_POINTER(FALSE));
    gtk_box_pack_start(GTK_BOX(seg), seconds_buttons[0], FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(seg), seconds_buttons[1], FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), seg, FALSE, FALSE, 0);

    clock_preview = gtk_label_new(seconds_now ? "14:32:07" : "14:32");
    gtk_widget_set_halign(clock_preview, GTK_ALIGN_START);
    gtk_widget_set_margin_top(clock_preview, 16);
    gtk_box_pack_start(GTK_BOX(box), clock_preview, FALSE, FALSE, 0);

    return box;
}

int main(int argc, char **argv) {
    gtk_init(&argc, &argv);

    GError *error = NULL;
    if (!xfconf_init(&error)) {
        fprintf(stderr, "hollow-settings: xfconf_init failed: %s\n",
                error ? error->message : "unknown error");
        return 1;
    }
    channel = xfconf_channel_get(PANEL_CHANNEL_NAME);

    tray_plugin_id = find_plugin_id("systray");
    clock_plugin_id = find_plugin_id("clock");

    apply_css();

    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(window), 640, 420);
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *header = gtk_header_bar_new();
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), "hde settings");
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
    gtk_window_set_titlebar(GTK_WINDOW(window), header);

    GtkWidget *stack = gtk_stack_new();
    GtkWidget *sidebar = gtk_stack_sidebar_new();
    gtk_stack_sidebar_set_stack(GTK_STACK_SIDEBAR(sidebar), GTK_STACK(stack));

    gtk_stack_add_titled(GTK_STACK(stack), build_position_page(), "position", "position");
    gtk_stack_add_titled(GTK_STACK(stack), build_tray_page(), "tray", "system tray");
    gtk_stack_add_titled(GTK_STACK(stack), build_clock_page(), "clock", "clock");

    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(hbox), sidebar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), stack, TRUE, TRUE, 0);

    gtk_container_add(GTK_CONTAINER(window), hbox);
    gtk_widget_show_all(window);

    gtk_main();

    xfconf_shutdown();
    return 0;
}
