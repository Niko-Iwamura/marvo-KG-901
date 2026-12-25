#include "keyboard.h"

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEYBOARD_CANVAS_WIDTH 600.0
#define KEYBOARD_CANVAS_HEIGHT 291.0

static void key_free(gpointer ptr)
{
    KgKey *key = ptr;
    if (!key) return;
    g_free(key->name);
    g_free(key->alternate_name);
    g_free(key);
}

void kg_keyboard_init(KgKeyboard *keyboard)
{
    memset(keyboard, 0, sizeof(*keyboard));
    keyboard->keys = g_ptr_array_new_with_free_func(key_free);
    keyboard->selected_vk = -1;
    keyboard->selected_usage = -1;
}

void kg_keyboard_clear(KgKeyboard *keyboard)
{
    if (keyboard->keys) g_ptr_array_unref(keyboard->keys);
    g_free(keyboard->selected_name);
    if (keyboard->background) cairo_surface_destroy(keyboard->background);
    memset(keyboard, 0, sizeof(*keyboard));
}

static int attr_int(xmlNode *node, const char *name, int fallback)
{
    xmlChar *text = xmlGetProp(node, BAD_CAST name);
    if (!text) return fallback;
    int value = fallback;
    char *end = NULL;
    long parsed = strtol((const char *)text, &end, 10);
    if (end && (*end == '\0' || g_ascii_isspace(*end))) value = (int)parsed;
    xmlFree(text);
    return value;
}

static void load_keyboard_artwork(KgKeyboard *keyboard, const char *map_path)
{
    char *directory = g_path_get_dirname(map_path);
    const char *filenames[] = {
        "img_keboard_demo.png", "img_keboard_normal.png", NULL
    };
    for (guint i = 0; filenames[i] && !keyboard->background; ++i) {
        char *image_path = g_build_filename(directory, filenames[i], NULL);
        cairo_surface_t *candidate = cairo_image_surface_create_from_png(image_path);
        if (cairo_surface_status(candidate) == CAIRO_STATUS_SUCCESS &&
            cairo_image_surface_get_width(candidate) == (int)KEYBOARD_CANVAS_WIDTH &&
            cairo_image_surface_get_height(candidate) == (int)KEYBOARD_CANVAS_HEIGHT) {
            keyboard->background = candidate;
        } else {
            if (cairo_surface_status(candidate) != CAIRO_STATUS_SUCCESS)
                g_debug("Could not load keyboard artwork %s: %s", image_path,
                        cairo_status_to_string(cairo_surface_status(candidate)));
            cairo_surface_destroy(candidate);
        }
        g_free(image_path);
    }
    g_free(directory);
}

bool kg_keyboard_load(KgKeyboard *keyboard, const char *path, GError **error)
{
    xmlDoc *doc = xmlReadFile(path, NULL, XML_PARSE_NONET);
    if (!doc) {
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "Unable to read keyboard map: %s", path);
        return false;
    }
    xmlNode *root = xmlDocGetRootElement(doc);
    for (xmlNode *node = root ? root->children : NULL; node; node = node->next) {
        if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "pos") != 0) continue;
        xmlChar *rect = xmlGetProp(node, BAD_CAST "rect");
        if (!rect) continue;
        KgKey *key = g_new0(KgKey, 1);
        int n = sscanf((const char *)rect, " %d , %d , %d , %d",
                       &key->x, &key->y, &key->width, &key->height);
        xmlFree(rect);
        if (n != 4 || key->width <= 0 || key->height <= 0) { key_free(key); continue; }
        key->vk = attr_int(node, "id", 0);
        key->usage = attr_int(node, "va", 0);
        xmlChar *name = xmlGetProp(node, BAD_CAST "name");
        key->name = name ? g_strdup((const char *)name) : g_strdup("");
        if (name) xmlFree(name);
        xmlChar *alternate = xmlGetProp(node, BAD_CAST "alt");
        key->alternate_name = alternate ? g_strdup((const char *)alternate) : NULL;
        if (alternate) xmlFree(alternate);
        g_ptr_array_add(keyboard->keys, key);
    }
    xmlFreeDoc(doc);
    if (keyboard->keys->len == 0) return false;

    /* The vendor coordinates are relative to the original 600x291 bitmap.
     * Keep that coordinate space and use the exact bundled art as the canvas. */
    load_keyboard_artwork(keyboard, path);
    if (!keyboard->background)
        g_warning("Original keyboard artwork is missing; using the generic fallback renderer.");
    return true;
}

static void draw_fallback_keyboard(cairo_t *cr, KgKeyboard *keyboard)
{
    cairo_set_source_rgb(cr, 0.10, 0.12, 0.15);
    cairo_paint(cr);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 8.5);
    for (guint i = 0; i < keyboard->keys->len; ++i) {
        KgKey *key = g_ptr_array_index(keyboard->keys, i);
        cairo_set_source_rgb(cr, 0.15, 0.17, 0.20);
        cairo_rectangle(cr, key->x, key->y, key->width, key->height);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.55, 0.58, 0.62);
        cairo_set_line_width(cr, 0.8);
        cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0.92, 0.93, 0.95);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, key->name, &ext);
        double tx = key->x + (key->width - ext.width) / 2.0 - ext.x_bearing;
        double ty = key->y + (key->height - ext.height) / 2.0 - ext.y_bearing;
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, key->name);
    }
}

static gboolean key_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
    KgKeyboard *keyboard = user_data;
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    double scale = MIN(allocation.width / KEYBOARD_CANVAS_WIDTH,
                       allocation.height / KEYBOARD_CANVAS_HEIGHT);
    double offset_x = (allocation.width - KEYBOARD_CANVAS_WIDTH * scale) / 2.0;
    double offset_y = (allocation.height - KEYBOARD_CANVAS_HEIGHT * scale) / 2.0;

    cairo_save(cr);
    cairo_translate(cr, offset_x, offset_y);
    cairo_scale(cr, scale, scale);
    if (keyboard->background) {
        cairo_set_source_surface(cr, keyboard->background, 0, 0);
        cairo_paint(cr);
    } else {
        draw_fallback_keyboard(cr, keyboard);
    }

    /* Only selected keys are painted over the artwork; labels, legends,
     * lighting zones and keycap silhouettes remain those of the vendor art. */
    if (keyboard->selected_name) {
        for (guint i = 0; i < keyboard->keys->len; ++i) {
            KgKey *key = g_ptr_array_index(keyboard->keys, i);
            gboolean selected = keyboard->selected_vk == key->vk &&
                keyboard->selected_usage == key->usage &&
                g_strcmp0(keyboard->selected_name, key->name) == 0;
            if (!selected) continue;
            cairo_set_source_rgba(cr, 0.12, 0.63, 1.0, 0.38);
            cairo_rectangle(cr, key->x, key->y, key->width, key->height);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, 0.72, 0.90, 1.0, 0.95);
            cairo_set_line_width(cr, 1.6);
            cairo_stroke(cr);
            break;
        }
    }
    cairo_restore(cr);
    return FALSE;
}

static gboolean key_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
    KgKeyboard *keyboard = user_data;
    int width = gtk_widget_get_allocated_width(widget);
    int height = gtk_widget_get_allocated_height(widget);
    if (width <= 0 || height <= 0) return FALSE;
    double scale = MIN(width / KEYBOARD_CANVAS_WIDTH, height / KEYBOARD_CANVAS_HEIGHT);
    double offset_x = (width - KEYBOARD_CANVAS_WIDTH * scale) / 2.0;
    double offset_y = (height - KEYBOARD_CANVAS_HEIGHT * scale) / 2.0;
    double x = (event->x - offset_x) / scale;
    double y = (event->y - offset_y) / scale;
    if (x < 0 || y < 0 || x >= KEYBOARD_CANVAS_WIDTH || y >= KEYBOARD_CANVAS_HEIGHT)
        return FALSE;

    for (guint i = 0; i < keyboard->keys->len; ++i) {
        KgKey *key = g_ptr_array_index(keyboard->keys, i);
        if (x >= key->x && x <= key->x + key->width &&
            y >= key->y && y <= key->y + key->height) {
            g_free(keyboard->selected_name);
            keyboard->selected_name = g_strdup(key->name);
            keyboard->selected_vk = key->vk;
            keyboard->selected_usage = key->usage;
            gtk_widget_queue_draw(widget);
            GtkWidget *label = g_object_get_data(G_OBJECT(widget), "selection-label");
            if (label) {
                char *text = key->alternate_name
                    ? g_strdup_printf("%s (macro layer) / %s (standard key); vendor key ID %d; USB HID usage %d (0x%02X)",
                        key->alternate_name, key->name, key->vk, key->usage, key->usage)
                    : g_strdup_printf("%s — vendor key ID %d, USB HID usage %d (0x%02X)",
                        key->name, key->vk, key->usage, key->usage);
                gtk_label_set_text(GTK_LABEL(label), text);
                g_free(text);
            }
            return TRUE;
        }
    }
    return FALSE;
}

GtkWidget *kg_keyboard_create_widget(KgKeyboard *keyboard, GtkWidget *selection_label)
{
    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, 600, 291);
    gtk_widget_set_hexpand(area, TRUE);
    gtk_widget_set_vexpand(area, TRUE);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK);
    g_object_set_data(G_OBJECT(area), "selection-label", selection_label);
    g_signal_connect(area, "draw", G_CALLBACK(key_draw), keyboard);
    g_signal_connect(area, "button-press-event", G_CALLBACK(key_press), keyboard);
    return area;
}
