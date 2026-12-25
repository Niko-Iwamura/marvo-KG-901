#ifndef KG901_PROFILE_H
#define KG901_PROFILE_H
#include <gtk/gtk.h>
#include <stdbool.h>
typedef struct { int speed, brightness, direction, selection; } KgLedSetting;
typedef struct { int code, state, delay_ms; char *name; } KgMacroEvent;
typedef struct { char *name; GPtrArray *events; } KgMacroGroup;
typedef struct {
    KgLedSetting led[22];
    GPtrArray *macro_groups;
    int repeat, delay_mode, delay_ms;
} KgProfile;
const char *kg_data_dir(void);
char *kg_data_path(const char *filename);
char *kg_user_path(const char *filename);
const char *kg_effect_name(unsigned index);
void kg_macro_event_free(gpointer event);
void kg_profile_init(KgProfile *profile);
void kg_profile_clear(KgProfile *profile);
bool kg_profile_load(KgProfile *profile, GError **error);
bool kg_profile_save_led(KgProfile *profile, GError **error);
bool kg_profile_save_macros(KgProfile *profile, GError **error);
#endif