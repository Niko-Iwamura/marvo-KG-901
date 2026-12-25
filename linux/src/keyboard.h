#ifndef KG901_KEYBOARD_H
#define KG901_KEYBOARD_H
#include <gtk/gtk.h>
#include <stdbool.h>
typedef struct { int x,y,width,height,vk,usage; char *name; char *alternate_name; } KgKey;
typedef struct { GPtrArray *keys; char *selected_name; int selected_vk, selected_usage; cairo_surface_t *background; } KgKeyboard;
void kg_keyboard_init(KgKeyboard *keyboard);
void kg_keyboard_clear(KgKeyboard *keyboard);
bool kg_keyboard_load(KgKeyboard *keyboard, const char *path, GError **error);
GtkWidget *kg_keyboard_create_widget(KgKeyboard *keyboard, GtkWidget *selection_label);
#endif