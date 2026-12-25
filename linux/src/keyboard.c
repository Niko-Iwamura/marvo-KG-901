#include "keyboard.h"

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void key_free(gpointer ptr)
{
    KgKey *key = ptr;
    if (!key) return;
    g_free(key->name);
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
        g_ptr_array_add(keyboard->keys, key);
    }
    xmlFreeDoc(doc);
    return keyboard->keys->len > 0;
}

static gboolean key_draw(GtkWidget *widget, cairo_t *cr, gpointer user_data)
{
    KgKeyboard *keyboard = user_data;
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    double sx = allocation.width / 600.0;
    double sy = allocation.height / 291.0;
    cairo_scale(cr, sx, sy);
    cairo_set_line_width(cr, 0.8 / MIN(sx, sy));
    for (guint i = 0; i < keyboard->keys->len; ++i) {
        KgKey *key = g_ptr_array_index(keyboard->keys, i);
        gboolean selected = keyboard->selected_vk == key->vk &&
            keyboard->selected_usage == key->usage &&
            g_strcmp0(keyboard->selected_name, key->name) == 0;
        cairo_set_source_rgb(cr, selected ? 0.22 : 0.15,
                            selected ? 0.48 : 0.17, selected ? 0.75 : 0.20);
        cairo_rectangle(cr, key->x, key->y, key->width, key->height);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.55, 0.58, 0.62);
        cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0.92, 0.93, 0.95);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, 8.5);
        cairo_text_extents_t ext;
        cairo_text_extents(cr, key->name, &ext);
        double tx = key->x + (key->width - ext.width) / 2.0 - ext.x_bearing;
        double ty = key->y + (key->height - ext.height) / 2.0 - ext.y_bearing;
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, key->name);
    }
    return FALSE;
}

static gboolean key_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data)
{
    KgKeyboard *keyboard = user_data;
    double x = event->x * 600.0 / gtk_widget_get_allocated_width(widget);
    double y = event->y * 291.0 / gtk_widget_get_allocated_height(widget);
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
                char *text = g_strdup_printf("%s — Windows VK %d, USB HID usage %d (0x%02X)",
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
