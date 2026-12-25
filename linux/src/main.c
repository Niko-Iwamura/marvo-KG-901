#include "device.h"
#include "keyboard.h"
#include "profile.h"

#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct {
    GtkWidget *window, *status_label, *device_state, *device_combo, *effect_combo;
    GtkWidget *speed_spin, *brightness_spin, *direction_combo, *loader_combo;
    GtkWidget *speed_row, *brightness_row, *direction_row, *loader_row;
    GtkWidget *hardware_write_check, *group_combo, *macro_code_spin;
    GtkWidget *side_effect_combo, *side_brightness_spin;
    GtkWidget *macro_state_combo, *macro_delay_spin, *macro_name_entry, *macro_tree;
    GtkListStore *macro_store;
    GPtrArray *device_infos;
    KgDevice device;
    KgProfile profile;
    KgKeyboard keyboard;
    gboolean changing_effect, changing_side_effect;
} KgApp;

enum { COL_KEY_NAME, COL_KEY_CODE, COL_KEY_STATE, COL_KEY_DELAY, N_COLUMNS };

static const char *side_effect_names[12] = {
    "Brilliant and brilliant", "Spectral Cycle", "Color breathing",
    "Red Fixed_on", "Green Fixed_on", "Blue Fixed_on", "Yellow Fixed_on",
    "Violet Fixed_on", "Indigo Fixed_on", "White Fixed_on",
    "Mixed color Fixed_on", "Lighting off"
};

/* Recovered from ShinetekTools.exe at 0x41f538. This is a dispatch
 * selector, not the tab index: selector 0->brightness-only page 2,
 * 1->speed/brightness page 1, 2->speed/brightness/direction page 0,
 * and 3->Custom Button loader page 3. */
static const unsigned char panel_effect_layout[22] = {
    0, 0, 1, 1, 2, 2, 2, 2, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 3
};

static unsigned panel_effect_page(unsigned effect)
{
    static const unsigned dispatch_to_page[4] = { 2, 1, 0, 3 };
    unsigned selector = effect < G_N_ELEMENTS(panel_effect_layout)
        ? panel_effect_layout[effect] : 1;
    return dispatch_to_page[selector];
}

static void app_set_status(KgApp *app, const char *message)
{
    gtk_label_set_text(GTK_LABEL(app->status_label), message ? message : "");
}

static char *wide_to_utf8(const wchar_t *wide)
{
    if (!wide) return g_strdup("Unknown HID error");
    GError *error = NULL;
    char *text = g_ucs4_to_utf8((const gunichar *)wide, -1, NULL, NULL, &error);
    if (!text) { g_clear_error(&error); return g_strdup("HID operation failed (no OS error string)"); }
    return text;
}

static void show_hid_error(KgApp *app, const char *operation, wchar_t *error)
{
    char *detail = wide_to_utf8(error);
    char *message = g_strdup_printf("%s: %s", operation, detail);
    app_set_status(app, message);
    g_free(message);
    g_free(detail);
    free(error);
}

static void device_refresh(KgApp *app)
{
    if (app->device_infos) kg_device_list_free(app->device_infos);
    app->device_infos = kg_device_enumerate();
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(app->device_combo));
    for (guint i = 0; i < app->device_infos->len; ++i) {
        KgDeviceInfo *info = g_ptr_array_index(app->device_infos, i);
        char *label = g_strdup_printf("KG-901 interface %d · usage page 0x%04X / usage 0x%04X",
                                      info->interface_number, info->usage_page, info->usage);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->device_combo), label);
        g_free(label);
    }
    if (app->device_infos->len) {
        /* Prefer the vendor interface that owns the LED feature reports.
         * The plain keyboard usage page (0x0001/0x0006) is a different
         * node and does not answer 07 FF writes, so default to a vendor
         * usage page (0xFF00+) when one is present. */
        guint pick = 0;
        for (guint i = 0; i < app->device_infos->len; ++i) {
            KgDeviceInfo *info = g_ptr_array_index(app->device_infos, i);
            if (info->usage_page >= 0xFF00) { pick = i; break; }
        }
        gtk_combo_box_set_active(GTK_COMBO_BOX(app->device_combo), (gint)pick);
        app_set_status(app, "Compatible 1a2c:99f4 HID interface found. Select it and connect.");
    } else app_set_status(app, "No 1a2c:99f4 interface found. Check cable and udev permissions.");
}

static void on_refresh(GtkButton *button, gpointer data)
{
    (void)button; device_refresh(data);
}

static void on_connect(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    int index = gtk_combo_box_get_active(GTK_COMBO_BOX(app->device_combo));
    if (!app->device_infos || index < 0 || (guint)index >= app->device_infos->len) {
        app_set_status(app, "Select a detected KG-901 interface first."); return;
    }
    KgDeviceInfo *info = g_ptr_array_index(app->device_infos, (guint)index);
    wchar_t *error = NULL;
    if (!kg_device_open(&app->device, info->path, &error)) {
        show_hid_error(app, "Could not open HID interface", error); return;
    }
    app_set_status(app, "Connected. Read device status before changing settings.");
}

static void on_disconnect(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    kg_device_close(&app->device);
    app_set_status(app, "Disconnected.");
}

static void on_query(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    uint8_t response[KG901_REPORT_LEN] = {0};
    wchar_t *error = NULL;
    if (!app->device.handle) { app_set_status(app, "Connect to the keyboard first."); return; }
    if (!kg_device_query(&app->device, response, &error)) {
        show_hid_error(app, "Vendor status transaction (07 F1) failed", error); return;
    }
    char *message = g_strdup_printf("Feature report: %02X %02X %02X %02X %02X %02X %02X %02X",
        response[0], response[1], response[2], response[3],
        response[4], response[5], response[6], response[7]);
    app_set_status(app, message);
    g_free(message);

    /* Persistent readback indicator: distinct from the transient status
     * line so the last successful read stays visible. Only fields we can
     * actually verify are shown; the report is otherwise all-zero. */
    if (app->device_state) {
        char *state = g_strdup_printf(
            "Read @ %02X: %02X %02X %02X %02X %02X %02X %02X",
            response[0], response[1], response[2], response[3],
            response[4], response[5], response[6], response[7]);
        gtk_label_set_text(GTK_LABEL(app->device_state), state);
        g_free(state);
    }
}

static unsigned active_effect(KgApp *app)
{
    int index = gtk_combo_box_get_active(GTK_COMBO_BOX(app->effect_combo));
    return index < 0 ? 0u : (unsigned)index;
}

static void load_effect_controls(KgApp *app)
{
    unsigned effect = active_effect(app);
    unsigned page = panel_effect_page(effect);
    KgLedSetting *s = &app->profile.led[effect];
    app->profile.selected_effect = (int)effect;
    app->changing_effect = TRUE;

    gtk_widget_set_visible(app->speed_row, page == 0 || page == 1);
    gtk_widget_set_visible(app->brightness_row, TRUE);
    gtk_widget_set_visible(app->direction_row, page == 0);
    gtk_widget_set_visible(app->loader_row, page == 3);

    gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->speed_spin), s->speed);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->brightness_spin), s->brightness);
    gtk_combo_box_set_active(GTK_COMBO_BOX(app->direction_combo), s->direction == 0 ? 0 : 1);
    gtk_combo_box_set_active(GTK_COMBO_BOX(app->loader_combo), CLAMP(s->selection, 0, 1));
    app->changing_effect = FALSE;
}

static void on_effect_changed(GtkComboBox *combo, gpointer data)
{
    (void)combo;
    load_effect_controls(data);
}

static void on_led_changed(GtkWidget *widget, gpointer data)
{
    (void)widget;
    KgApp *app = data;
    if (app->changing_effect) return;

    unsigned effect = active_effect(app);
    unsigned page = panel_effect_page(effect);
    KgLedSetting *s = &app->profile.led[effect];
    if (page == 0 || page == 1)
        s->speed = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->speed_spin));
    s->brightness = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->brightness_spin));
    if (page == 0)
        s->direction = MAX(0, gtk_combo_box_get_active(GTK_COMBO_BOX(app->direction_combo)));
    if (page == 3)
        s->selection = MAX(0, gtk_combo_box_get_active(GTK_COMBO_BOX(app->loader_combo)));
}

static void on_apply_led(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    KgLedSetting *s = &app->profile.led[active_effect(app)];
    if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(app->hardware_write_check))) {
        app_set_status(app, "Hardware writes are disabled. Enable the experimental checkbox to send the reconstructed LED report."); return;
    }
    if (!app->device.handle) { app_set_status(app, "Connect to the keyboard first."); return; }
    wchar_t *error = NULL;
    if (!kg_device_set_led(&app->device, active_effect(app), s->speed, s->brightness,
                           s->direction, s->selection, &error)) {
        show_hid_error(app, "LED feature report (07 FF) failed", error); return;
    }
    char *message = g_strdup_printf("Sent LED effect %u (%s).", active_effect(app), kg_effect_name(active_effect(app)));
    app_set_status(app, message); g_free(message);
}

static void on_save_led(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    GError *error = NULL;
    if (!kg_profile_save_led(&app->profile, &error)) {
        app_set_status(app, error ? error->message : "Could not save LED profile.");
        g_clear_error(&error); return;
    }
    app_set_status(app, "LED profile saved to ~/.config/marvo-kg901/ledeffect.xml");
}

static int active_group_index(KgApp *app)
{
    int index = gtk_combo_box_get_active(GTK_COMBO_BOX(app->group_combo));
    if (index < 0 || !app->profile.macro_groups ||
        (guint)index >= app->profile.macro_groups->len) return -1;
    return index;
}

static void refresh_macro_view(KgApp *app)
{
    gtk_list_store_clear(app->macro_store);
    int index = active_group_index(app);
    if (index < 0) return;
    KgMacroGroup *group = g_ptr_array_index(app->profile.macro_groups, (guint)index);
    for (guint i = 0; i < group->events->len; ++i) {
        KgMacroEvent *event = g_ptr_array_index(group->events, i);
        GtkTreeIter iter;
        gtk_list_store_append(app->macro_store, &iter);
        gtk_list_store_set(app->macro_store, &iter, COL_KEY_NAME, event->name,
            COL_KEY_CODE, event->code, COL_KEY_STATE, event->state ? "Release" : "Press",
            COL_KEY_DELAY, event->delay_ms, -1);
    }
}

static void on_group_changed(GtkComboBox *combo, gpointer data)
{
    (void)combo; refresh_macro_view(data);
}

static void refresh_group_combo(KgApp *app)
{
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(app->group_combo));
    for (guint i = 0; i < app->profile.macro_groups->len; ++i) {
        KgMacroGroup *group = g_ptr_array_index(app->profile.macro_groups, i);
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->group_combo), group->name);
    }
    if (app->profile.macro_groups->len) gtk_combo_box_set_active(GTK_COMBO_BOX(app->group_combo), 0);
}

static void on_add_macro_event(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    int index = active_group_index(app);
    if (index < 0) return;
    KgMacroGroup *group = g_ptr_array_index(app->profile.macro_groups, (guint)index);
    KgMacroEvent *event = g_new0(KgMacroEvent, 1);
    event->code = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->macro_code_spin));
    event->state = gtk_combo_box_get_active(GTK_COMBO_BOX(app->macro_state_combo)) == 1;
    event->delay_ms = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->macro_delay_spin));
    event->name = g_strdup(gtk_entry_get_text(GTK_ENTRY(app->macro_name_entry)));
    g_ptr_array_add(group->events, event);
    refresh_macro_view(app);
}

static void on_remove_macro_event(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    int index = active_group_index(app);
    if (index < 0) return;
    GtkTreeSelection *selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(app->macro_tree));
    GtkTreeModel *model = NULL;
    GtkTreeIter iter;
    if (!gtk_tree_selection_get_selected(selection, &model, &iter)) return;
    GtkTreePath *path = gtk_tree_model_get_path(model, &iter);
    int *indices = gtk_tree_path_get_indices(path);
    int row = indices ? indices[0] : -1;
    gtk_tree_path_free(path);
    KgMacroGroup *group = g_ptr_array_index(app->profile.macro_groups, (guint)index);
    if (row >= 0 && (guint)row < group->events->len) {
        g_ptr_array_remove_index(group->events, (guint)row);
        refresh_macro_view(app);
    }
}

static void on_clear_group(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    int index = active_group_index(app);
    if (index < 0) return;
    KgMacroGroup *group = g_ptr_array_index(app->profile.macro_groups, (guint)index);
    g_ptr_array_set_size(group->events, 0);
    refresh_macro_view(app);
}

static void on_add_group(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    KgMacroGroup *group = g_new0(KgMacroGroup, 1);
    group->name = g_strdup_printf("Group %u", app->profile.macro_groups->len);
    group->events = g_ptr_array_new_with_free_func(kg_macro_event_free);
    g_ptr_array_add(app->profile.macro_groups, group);
    refresh_group_combo(app);
    gtk_combo_box_set_active(GTK_COMBO_BOX(app->group_combo), (gint)app->profile.macro_groups->len - 1);
}

static void on_save_macros(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    GError *error = NULL;
    if (!kg_profile_save_macros(&app->profile, &error)) {
        app_set_status(app, error ? error->message : "Could not save macro profile.");
        g_clear_error(&error); return;
    }
    app_set_status(app, "Macro profile saved locally. Device-side macro upload is not yet mapped.");
}

static GtkWidget *make_label(const char *text)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_widget_set_halign(label, GTK_ALIGN_START);
    return label;
}

static GtkWidget *build_device_bar(KgApp *app)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->device_combo = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(app->device_combo, TRUE);
    GtkWidget *refresh = gtk_button_new_with_label("Refresh");
    GtkWidget *connect = gtk_button_new_with_label("Connect");
    GtkWidget *disconnect = gtk_button_new_with_label("Disconnect");
    GtkWidget *query = gtk_button_new_with_label("Read device status");
    gtk_box_pack_start(GTK_BOX(row), app->device_combo, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(row), refresh, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), connect, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), disconnect, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(row), query, FALSE, FALSE, 0);
    g_signal_connect(refresh, "clicked", G_CALLBACK(on_refresh), app);
    g_signal_connect(connect, "clicked", G_CALLBACK(on_connect), app);
    g_signal_connect(disconnect, "clicked", G_CALLBACK(on_disconnect), app);
    g_signal_connect(query, "clicked", G_CALLBACK(on_query), app);
    /* Persistent readback slot: fills on "Read device status", stays put
     * so the last successful read is visible next to the transient line. */
    app->device_state = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(app->device_state), 0.0);
    gtk_box_pack_start(GTK_BOX(row), app->device_state, FALSE, FALSE, 0);
    return row;
}

static GtkWidget *build_keyboard_page(KgApp *app)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_box_pack_start(GTK_BOX(box), make_label("Click a key to inspect the Windows virtual-key ID and USB HID usage from the vendor key map."), FALSE, FALSE, 0);
    GtkWidget *selection = make_label("No key selected");
    gtk_box_pack_start(GTK_BOX(box), selection, FALSE, FALSE, 0);
    GtkWidget *frame = gtk_frame_new("KG-901 key map");
    gtk_container_add(GTK_CONTAINER(frame), kg_keyboard_create_widget(&app->keyboard, selection));
    gtk_box_pack_start(GTK_BOX(box), frame, TRUE, TRUE, 0);
    return box;
}

static GtkWidget *build_lighting_page(KgApp *app)
{
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    gtk_container_set_border_width(GTK_CONTAINER(grid), 12);

    app->effect_combo = gtk_combo_box_text_new();
    for (unsigned i = 0; i < 22; ++i)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->effect_combo), kg_effect_name(i));

    app->speed_spin = gtk_spin_button_new_with_range(0, 2, 1);
    app->brightness_spin = gtk_spin_button_new_with_range(0, 5, 1);
    app->direction_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->direction_combo), "Left");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->direction_combo), "Right");
    app->loader_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->loader_combo), "M1");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->loader_combo), "M2");

    app->speed_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(app->speed_row), make_label("Speed (0–2)"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->speed_row), app->speed_spin, FALSE, FALSE, 0);
    app->brightness_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(app->brightness_row), make_label("Brightness (0–5)"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->brightness_row), app->brightness_spin, FALSE, FALSE, 0);
    app->direction_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(app->direction_row), make_label("Direction"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->direction_row), app->direction_combo, FALSE, FALSE, 0);
    app->loader_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(app->loader_row), make_label("Loader"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(app->loader_row), app->loader_combo, FALSE, FALSE, 0);

    gtk_grid_attach(GTK_GRID(grid), make_label("Color effects"), 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), app->effect_combo, 1, 0, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), app->speed_row, 0, 1, 3, 1);
    gtk_grid_attach(GTK_GRID(grid), app->brightness_row, 0, 2, 3, 1);
    gtk_grid_attach(GTK_GRID(grid), app->direction_row, 0, 3, 3, 1);
    gtk_grid_attach(GTK_GRID(grid), app->loader_row, 0, 4, 3, 1);

    app->hardware_write_check = gtk_check_button_new_with_label("Enable experimental hardware writes (8-byte feature reports)");
    gtk_widget_set_tooltip_text(app->hardware_write_check,
        "Off by default. Enables command 0xFF for Panel LED updates. Do not enable while another tool controls the keyboard.");
    gtk_grid_attach(GTK_GRID(grid), app->hardware_write_check, 0, 5, 3, 1);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *apply = gtk_button_new_with_label("Apply to keyboard");
    GtkWidget *save = gtk_button_new_with_label("Save profile");
    gtk_box_pack_start(GTK_BOX(buttons), apply, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(buttons), save, FALSE, FALSE, 0);
    gtk_grid_attach(GTK_GRID(grid), buttons, 1, 6, 2, 1);

    GtkWidget *warning = gtk_label_new(
        "The 07 FF effect packet is reconstructed from the vendor binary. "
        "Hardware writes remain experimental and are not yet verified on a physical KG-901.");
    gtk_label_set_line_wrap(GTK_LABEL(warning), TRUE);
    gtk_widget_set_halign(warning, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), warning, 0, 7, 3, 1);

    g_signal_connect(app->effect_combo, "changed", G_CALLBACK(on_effect_changed), app);
    g_signal_connect(app->speed_spin, "value-changed", G_CALLBACK(on_led_changed), app);
    g_signal_connect(app->brightness_spin, "value-changed", G_CALLBACK(on_led_changed), app);
    g_signal_connect(app->direction_combo, "changed", G_CALLBACK(on_led_changed), app);
    g_signal_connect(app->loader_combo, "changed", G_CALLBACK(on_led_changed), app);
    g_signal_connect(apply, "clicked", G_CALLBACK(on_apply_led), app);
    g_signal_connect(save, "clicked", G_CALLBACK(on_save_led), app);

    gtk_combo_box_set_active(GTK_COMBO_BOX(app->effect_combo),
                             CLAMP(app->profile.selected_effect, 0, 21));
    load_effect_controls(app);
    return grid;
}

static GtkWidget *build_macro_page(KgApp *app)
{
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(outer), 10);
    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    app->group_combo = gtk_combo_box_text_new();
    GtkWidget *add_group = gtk_button_new_with_label("Add group");
    gtk_box_pack_start(GTK_BOX(top), make_label("Macro group"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), app->group_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(top), add_group, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), top, FALSE, FALSE, 0);
    app->macro_store = gtk_list_store_new(N_COLUMNS, G_TYPE_STRING, G_TYPE_INT, G_TYPE_STRING, G_TYPE_INT);
    app->macro_tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(app->macro_store));
    const char *titles[] = { "Key", "Code", "State", "Delay (ms)" };
    for (int i = 0; i < N_COLUMNS; ++i) {
        GtkCellRenderer *renderer = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *column = gtk_tree_view_column_new_with_attributes(titles[i], renderer, "text", i, NULL);
        gtk_tree_view_append_column(GTK_TREE_VIEW(app->macro_tree), column);
    }
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_container_add(GTK_CONTAINER(scroll), app->macro_tree);
    gtk_box_pack_start(GTK_BOX(outer), scroll, TRUE, TRUE, 0);
    GtkWidget *entry_grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(entry_grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(entry_grid), 8);
    app->macro_name_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(app->macro_name_entry), "Key label");
    app->macro_code_spin = gtk_spin_button_new_with_range(0, 65535, 1);
    app->macro_state_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->macro_state_combo), "Press (state 0)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->macro_state_combo), "Release (state 1)");
    gtk_combo_box_set_active(GTK_COMBO_BOX(app->macro_state_combo), 0);
    app->macro_delay_spin = gtk_spin_button_new_with_range(0, 60000, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), app->macro_name_entry, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), app->macro_code_spin, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), app->macro_state_combo, 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), app->macro_delay_spin, 3, 0, 1, 1);
    GtkWidget *add_event = gtk_button_new_with_label("Add event");
    GtkWidget *remove_event = gtk_button_new_with_label("Remove selected");
    GtkWidget *clear_group = gtk_button_new_with_label("Clear group");
    GtkWidget *save = gtk_button_new_with_label("Save macro XML");
    gtk_grid_attach(GTK_GRID(entry_grid), add_event, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), remove_event, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), clear_group, 2, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(entry_grid), save, 3, 1, 1, 1);
    gtk_box_pack_start(GTK_BOX(outer), entry_grid, FALSE, FALSE, 0);
    GtkWidget *note = gtk_label_new("Macro groups and events are edited offline and saved in vendor XML format. Hardware upload/recording stays disabled until its command sequence is traced.");
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_halign(note, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(outer), note, FALSE, FALSE, 0);
    refresh_group_combo(app);
    g_signal_connect(app->group_combo, "changed", G_CALLBACK(on_group_changed), app);
    g_signal_connect(add_group, "clicked", G_CALLBACK(on_add_group), app);
    g_signal_connect(add_event, "clicked", G_CALLBACK(on_add_macro_event), app);
    g_signal_connect(remove_event, "clicked", G_CALLBACK(on_remove_macro_event), app);
    g_signal_connect(clear_group, "clicked", G_CALLBACK(on_clear_group), app);
    g_signal_connect(save, "clicked", G_CALLBACK(on_save_macros), app);
    return outer;
}

static void load_side_effect_controls(KgApp *app)
{
    int index = CLAMP(gtk_combo_box_get_active(GTK_COMBO_BOX(app->side_effect_combo)), 0, 11);
    app->changing_side_effect = TRUE;
    app->profile.side_selected = index;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->side_brightness_spin),
                              app->profile.side_brightness[index]);
    app->changing_side_effect = FALSE;
}

static void on_side_effect_changed(GtkComboBox *combo, gpointer data)
{
    (void)combo;
    load_side_effect_controls(data);
}

static void on_side_brightness_changed(GtkSpinButton *spin, gpointer data)
{
    KgApp *app = data;
    if (app->changing_side_effect) return;
    int index = CLAMP(gtk_combo_box_get_active(GTK_COMBO_BOX(app->side_effect_combo)), 0, 11);
    app->profile.side_selected = index;
    app->profile.side_brightness[index] = gtk_spin_button_get_value_as_int(spin);
}

static void on_save_side_model(GtkButton *button, gpointer data)
{
    (void)button;
    KgApp *app = data;
    int index = CLAMP(gtk_combo_box_get_active(GTK_COMBO_BOX(app->side_effect_combo)), 0, 11);
    app->profile.side_selected = index;
    app->profile.side_brightness[index] =
        gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(app->side_brightness_spin));
    GError *error = NULL;
    if (!kg_profile_save_side_model(&app->profile, &error)) {
        app_set_status(app, error ? error->message : "Could not save side-light profile.");
        g_clear_error(&error);
        return;
    }
    app_set_status(app, "Side LED effect profile saved locally. No device-side command is mapped yet.");
}

static GtkWidget *build_side_page(KgApp *app)
{
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(outer), 12);
    app->side_effect_combo = gtk_combo_box_text_new();
    for (unsigned i = 0; i < G_N_ELEMENTS(side_effect_names); ++i)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(app->side_effect_combo), side_effect_names[i]);

    GtkWidget *effect_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(effect_row), make_label("Color effects"), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(effect_row), app->side_effect_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), effect_row, FALSE, FALSE, 0);

    GtkWidget *brightness_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(brightness_row), make_label("Brightness (0–7)"), FALSE, FALSE, 0);
    app->side_brightness_spin = gtk_spin_button_new_with_range(0, 7, 1);
    gtk_box_pack_start(GTK_BOX(brightness_row), app->side_brightness_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), brightness_row, FALSE, FALSE, 0);

    GtkWidget *save = gtk_button_new_with_label("Save side-light XML");
    gtk_widget_set_halign(save, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(outer), save, FALSE, FALSE, 0);

    GtkWidget *note = gtk_label_new(
        "These are the 12 original Side LED effects from dlg_main.xml. "
        "Brightness is stored per effect in sidemodel.xml (0–7). "
        "The vendor UI marks this page hidden; its hardware command is not yet decoded, "
        "so changes are saved locally only.");
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_halign(note, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(outer), note, FALSE, FALSE, 0);

    g_signal_connect(app->side_effect_combo, "changed", G_CALLBACK(on_side_effect_changed), app);
    g_signal_connect(app->side_brightness_spin, "value-changed",
                     G_CALLBACK(on_side_brightness_changed), app);
    g_signal_connect(save, "clicked", G_CALLBACK(on_save_side_model), app);

    gtk_combo_box_set_active(GTK_COMBO_BOX(app->side_effect_combo),
                             CLAMP(app->profile.side_selected, 0, 11));
    load_side_effect_controls(app);
    return outer;
}

static GtkWidget *build_profiles_page(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 14);
    gtk_box_pack_start(GTK_BOX(box), make_label("Local profile storage"), FALSE, FALSE, 0);
    GtkWidget *text = gtk_label_new(
        "LED and macro data are stored under ~/.config/marvo-kg901/. P1/P2/P3 profile switching and flash persistence are not yet reverse-engineered. The vendor Restore action is omitted because its firmware command is unknown.");
    gtk_label_set_line_wrap(GTK_LABEL(text), TRUE);
    gtk_widget_set_halign(text, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(box), text, FALSE, FALSE, 0);
    return box;
}

static void on_destroy(GtkWidget *widget, gpointer data)
{
    (void)widget;
    KgApp *app = data;
    kg_device_close(&app->device);
    if (app->device_infos) kg_device_list_free(app->device_infos);
    kg_keyboard_clear(&app->keyboard);
    kg_profile_clear(&app->profile);
    if (app->macro_store) g_object_unref(app->macro_store);
    kg_hid_exit();
    gtk_main_quit();
}

int main(int argc, char **argv)
{
    if (argc > 1 && g_strcmp0(argv[1], "--version") == 0) {
        g_print("Marvo KG-901 GTK3 port 0.1.0\n"); return 0;
    }
    if (argc > 1 && g_strcmp0(argv[1], "--validate-data") == 0) {
        KgProfile profile;
        KgKeyboard keyboard;
        kg_profile_init(&profile);
        kg_keyboard_init(&keyboard);
        char *map = kg_data_path("positions.xml");
        GError *error = NULL;
        gboolean ok = kg_keyboard_load(&keyboard, map, &error) && kg_profile_load(&profile, &error);
        ok = ok && profile.led_count == 22 && profile.record_assignments->len == 6 && profile.side_count == 12;
        ok = ok && panel_effect_page(0) == 2 && panel_effect_page(1) == 2;
        ok = ok && panel_effect_page(2) == 1 && panel_effect_page(3) == 1;
        ok = ok && panel_effect_page(4) == 0 && panel_effect_page(7) == 0;
        ok = ok && panel_effect_page(8) == 1 && panel_effect_page(20) == 1;
        ok = ok && panel_effect_page(21) == 3;
        if (ok) g_print("Validated %u visible keyboard keys, %u macro groups, %u recorded assignments, %d Panel LED effects, %d Side LED effects and all Panel LED control layouts.\n",
                        keyboard.keys->len, profile.macro_groups->len, profile.record_assignments->len, profile.led_count, profile.side_count);
        else g_printerr("Data validation failed: %s\n", error ? error->message : "unknown error");
        g_clear_error(&error);
        g_free(map);
        kg_keyboard_clear(&keyboard);
        kg_profile_clear(&profile);
        return ok ? 0 : 1;
    }
    gtk_init(&argc, &argv);
    KgApp app;
    memset(&app, 0, sizeof(app));
    kg_profile_init(&app.profile);
    kg_keyboard_init(&app.keyboard);
    kg_profile_load(&app.profile, NULL);
    char *positions = kg_data_path("positions.xml");
    GError *map_error = NULL;
    if (!kg_keyboard_load(&app.keyboard, positions, &map_error)) {
        g_printerr("Keyboard map warning: %s\n", map_error ? map_error->message : "empty key map");
        g_clear_error(&map_error);
    }
    g_free(positions);
    if (kg_hid_init() < 0) g_warning("hid_init() failed; UI will start without hardware support");

    app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app.window), "Marvo KG-901 — Linux GTK3");
    gtk_window_set_default_size(GTK_WINDOW(app.window), 900, 690);
    gtk_window_set_position(GTK_WINDOW(app.window), GTK_WIN_POS_CENTER);
    g_signal_connect(app.window, "destroy", G_CALLBACK(on_destroy), &app);
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(root), 10);
    gtk_container_add(GTK_CONTAINER(app.window), root);
    gtk_box_pack_start(GTK_BOX(root), build_device_bar(&app), FALSE, FALSE, 0);
    GtkWidget *notebook = gtk_notebook_new();
    gtk_widget_set_vexpand(notebook, TRUE);
    gtk_box_pack_start(GTK_BOX(root), notebook, TRUE, TRUE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_keyboard_page(&app), gtk_label_new("Keyboard"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_lighting_page(&app), gtk_label_new("Panel LED"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_macro_page(&app), gtk_label_new("Macro editor"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_side_page(&app), gtk_label_new("Side lights"));
    gtk_notebook_append_page(GTK_NOTEBOOK(notebook), build_profiles_page(), gtk_label_new("Profiles / notes"));
    app.status_label = gtk_label_new("Starting…");
    gtk_label_set_line_wrap(GTK_LABEL(app.status_label), TRUE);
    gtk_widget_set_halign(app.status_label, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(root), app.status_label, FALSE, FALSE, 4);
    gtk_widget_show_all(app.window);
    device_refresh(&app);
    gtk_main();
    return 0;
}
