#include "profile.h"

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static const char *effect_names[22] = {
    "Long Bright", "Game Ladder", "Breathe", "Shadows Move Forward",
    "Go With The Flow", "Peak Turn", "Hug Each Other", "Sparkling",
    "Ripples", "No Trace On Snow", "Fast Dusty", "Six Heart Chain",
    "Dragon And Tiger Leap", "Dapeng Spreads Its Wings", "Digital Age",
    "Add Fuel To The Flames", "Stars Twinkle", "Microwave",
    "Meteor Rushing To The Moon", "Flags Flying", "Startup Screen",
    "Custom Button"
};

void kg_macro_event_free(gpointer p)
{
    KgMacroEvent *event = p;
    if (!event) return;
    g_free(event->name);
    g_free(event);
}

static void macro_group_free(gpointer p)
{
    KgMacroGroup *group = p;
    if (!group) return;
    g_free(group->name);
    if (group->events) g_ptr_array_unref(group->events);
    g_free(group);
}

static void record_assignment_free(gpointer p)
{
    KgRecordAssignment *record = p;
    if (!record) return;
    g_free(record->name);
    g_free(record->group);
    if (record->events) g_ptr_array_unref(record->events);
    g_free(record);
}

const char *kg_data_dir(void)
{
    const char *env = g_getenv("MARVO_KG901_DATA_DIR");
    return (env && *env) ? env : DATA_DIR;
}

char *kg_data_path(const char *filename)
{
    char *path = g_build_filename(kg_data_dir(), filename, NULL);
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        g_free(path);
        path = g_build_filename("data", filename, NULL);
    }
    return path;
}

char *kg_user_path(const char *filename)
{
    char *dir = g_build_filename(g_get_user_config_dir(), "marvo-kg901", NULL);
    g_mkdir_with_parents(dir, 0700);
    char *path = g_build_filename(dir, filename, NULL);
    g_free(dir);
    return path;
}

void kg_profile_init(KgProfile *profile)
{
    memset(profile, 0, sizeof(*profile));
    profile->macro_groups = g_ptr_array_new_with_free_func(macro_group_free);
    profile->record_assignments = g_ptr_array_new_with_free_func(record_assignment_free);
    profile->selected_effect = 11;
    profile->side_selected = 0;
    for (int i = 0; i < 12; ++i) profile->side_brightness[i] = 5;
    profile->repeat = 1;
    for (int i = 0; i < 22; ++i) {
        profile->led[i].speed = 1;
        profile->led[i].brightness = 5;
        profile->led[i].direction = 0;
        profile->led[i].selection = 1;
    }
}

void kg_profile_clear(KgProfile *profile)
{
    if (profile->macro_groups) g_ptr_array_unref(profile->macro_groups);
    if (profile->record_assignments) g_ptr_array_unref(profile->record_assignments);
    profile->macro_groups = NULL;
    profile->record_assignments = NULL;
}

static int prop_int(xmlNode *node, const char *name, int fallback)
{
    xmlChar *value = xmlGetProp(node, BAD_CAST name);
    if (!value) return fallback;
    char *end = NULL;
    errno = 0;
    long long parsed = g_ascii_strtoll((const char *)value, &end, 10);
    gboolean valid = end != (char *)value && end && *end == '\0' &&
                     errno != ERANGE && parsed >= G_MININT && parsed <= G_MAXINT;
    int result = valid ? (int)parsed : fallback;
    xmlFree(value);
    return result;
}

static char *prop_string(xmlNode *node, const char *name, const char *fallback)
{
    xmlChar *value = xmlGetProp(node, BAD_CAST name);
    if (!value) return g_strdup(fallback ? fallback : "");
    char *result = g_strdup((const char *)value);
    xmlFree(value);
    return result;
}

/* The vendor macro.xml intentionally has two document elements:
 * <config/> followed by <macro/>. Wrap it before handing it to libxml2. */
static xmlDoc *read_wrapped_vendor_xml(const char *path, GError **error)
{
    gchar *contents = NULL;
    gsize length = 0;
    if (!g_file_get_contents(path, &contents, &length, error)) return NULL;
    const char *payload = contents;
    if (length >= 3 && (unsigned char)payload[0] == 0xEF &&
        (unsigned char)payload[1] == 0xBB && (unsigned char)payload[2] == 0xBF)
        payload += 3;
    while (*payload && g_ascii_isspace(*payload)) payload++;
    if (g_str_has_prefix(payload, "<?xml")) {
        const char *end_decl = strstr(payload, "?>");
        if (end_decl) payload = end_decl + 2;
    }
    GString *wrapped = g_string_new("<kg901-root>");
    g_string_append(wrapped, payload);
    g_string_append(wrapped, "</kg901-root>");
    xmlDoc *doc = xmlReadMemory(wrapped->str, (int)wrapped->len, path, "UTF-8",
                                XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    g_string_free(wrapped, TRUE);
    g_free(contents);
    if (!doc && error && !*error)
        g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "Could not parse vendor XML: %s", path);
    return doc;
}

static void load_macro_groups(KgProfile *profile)
{
    char *user = kg_user_path("macro.xml");
    char *source = g_file_test(user, G_FILE_TEST_EXISTS)
        ? g_strdup(user) : kg_data_path("macro-default.xml");
    GError *error = NULL;
    xmlDoc *doc = read_wrapped_vendor_xml(source, &error);
    if (doc) {
        xmlNode *root = xmlDocGetRootElement(doc);
        for (xmlNode *node = root->children; node; node = node->next) {
            if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "config") != 0) continue;
            profile->repeat = prop_int(node, "repeat", 1);
            profile->delay_mode = prop_int(node, "mode", 0);
            profile->delay_ms = prop_int(node, "delay", 0);
        }
        for (xmlNode *node = root->children; node; node = node->next) {
            if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "macro") != 0) continue;
            for (xmlNode *gn = node->children; gn; gn = gn->next) {
                if (gn->type != XML_ELEMENT_NODE || xmlStrcmp(gn->name, BAD_CAST "group") != 0) continue;
                KgMacroGroup *group = g_new0(KgMacroGroup, 1);
                group->name = prop_string(gn, "name", "Group");
                group->events = g_ptr_array_new_with_free_func(kg_macro_event_free);
                for (xmlNode *en = gn->children; en; en = en->next) {
                    if (en->type != XML_ELEMENT_NODE || xmlStrcmp(en->name, BAD_CAST "item") != 0) continue;
                    KgMacroEvent *event = g_new0(KgMacroEvent, 1);
                    event->code = prop_int(en, "code", 0);
                    event->state = prop_int(en, "state", 0);
                    event->delay_ms = prop_int(en, "delay", 0);
                    event->name = prop_string(en, "name", "");
                    g_ptr_array_add(group->events, event);
                }
                g_ptr_array_add(profile->macro_groups, group);
            }
        }
        xmlFreeDoc(doc);
    }
    g_clear_error(&error);
    g_free(source);
    g_free(user);
    if (profile->macro_groups->len == 0) {
        KgMacroGroup *group = g_new0(KgMacroGroup, 1);
        group->name = g_strdup("Group 0");
        group->events = g_ptr_array_new_with_free_func(kg_macro_event_free);
        g_ptr_array_add(profile->macro_groups, group);
    }
}

static void load_record_assignments(KgProfile *profile)
{
    char *user = kg_user_path("record.xml");
    char *source = g_file_test(user, G_FILE_TEST_EXISTS) ? g_strdup(user) : kg_data_path("record-default.xml");
    GError *error = NULL;
    xmlDoc *doc = read_wrapped_vendor_xml(source, &error);
    if (doc) {
        xmlNode *root = xmlDocGetRootElement(doc);
        for (xmlNode *node = root ? root->children : NULL; node; node = node->next) {
            if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "record") != 0) continue;
            KgRecordAssignment *record = g_new0(KgRecordAssignment, 1);
            record->target_code = prop_int(node, "code", 0);
            record->type = prop_int(node, "type", 3);
            record->repeat = prop_int(node, "repeat", 0);
            record->name = prop_string(node, "name", "");
            record->group = prop_string(node, "group", "");
            record->events = g_ptr_array_new_with_free_func(kg_macro_event_free);
            for (xmlNode *en = node->children; en; en = en->next) {
                if (en->type != XML_ELEMENT_NODE || xmlStrcmp(en->name, BAD_CAST "item") != 0) continue;
                KgMacroEvent *event = g_new0(KgMacroEvent, 1);
                event->code = prop_int(en, "code", 0);
                event->state = prop_int(en, "state", 0);
                event->delay_ms = prop_int(en, "delay", 0);
                event->name = prop_string(en, "name", "");
                g_ptr_array_add(record->events, event);
            }
            g_ptr_array_add(profile->record_assignments, record);
        }
        xmlFreeDoc(doc);
    }
    g_clear_error(&error);
    g_free(source);
    g_free(user);
}

static void load_side_model(KgProfile *profile)
{
    char *user = kg_user_path("sidemodel.xml");
    char *source = g_file_test(user, G_FILE_TEST_EXISTS) ? g_strdup(user) : kg_data_path("sidemodel-default.xml");
    xmlDoc *doc = xmlReadFile(source, NULL, XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (doc) {
        xmlNode *root = xmlDocGetRootElement(doc);
        profile->side_selected = CLAMP(prop_int(root, "sel", 0), 0, 11);
        int index = 0;
        for (xmlNode *node = root ? root->children : NULL; node && index < 12; node = node->next) {
            if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "item") != 0) continue;
            profile->side_brightness[index++] = CLAMP(prop_int(node, "brightness", 5), 0, 7);
        }
        profile->side_count = index;
        xmlFreeDoc(doc);
    }
    g_free(source);
    g_free(user);
}

bool kg_profile_load(KgProfile *profile, GError **error)
{
    char *user_led = kg_user_path("ledeffect.xml");
    char *source = g_file_test(user_led, G_FILE_TEST_EXISTS)
        ? g_strdup(user_led) : kg_data_path("ledeffect-default.xml");
    xmlDoc *doc = xmlReadFile(source, NULL, XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (doc) {
        xmlNode *root = xmlDocGetRootElement(doc);
        int index = 0;
        for (xmlNode *node = root ? root->children : NULL; node && index < 22; node = node->next) {
            if (node->type != XML_ELEMENT_NODE || xmlStrcmp(node->name, BAD_CAST "item") != 0) continue;
            profile->led[index].speed = CLAMP(prop_int(node, "speed", 1), 0, 2);
            profile->led[index].brightness = CLAMP(prop_int(node, "brightness", 5), 0, 5);
            profile->led[index].direction = CLAMP(prop_int(node, "deriction", 0), 0, 3);
            profile->led[index].selection = CLAMP(prop_int(node, "selection", 0), 0, 1);
            ++index;
        }
        profile->led_count = index;
        xmlChar *selected = xmlGetProp(root, BAD_CAST "sel");
        if (selected) { profile->selected_effect = CLAMP(atoi((const char *)selected), 0, 21); xmlFree(selected); }
        xmlFreeDoc(doc);
    }
    g_free(source);
    g_free(user_led);
    load_macro_groups(profile);
    load_record_assignments(profile);
    load_side_model(profile);
    (void)error;
    return true;
}

bool kg_profile_save_led(KgProfile *profile, GError **error)
{
    GString *xml = g_string_new("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    g_string_append_printf(xml, "<effect sel=\"%d\">\n", CLAMP(profile->selected_effect, 0, 21));
    for (int i = 0; i < 22; ++i) {
        KgLedSetting *s = &profile->led[i];
        g_string_append_printf(xml,
            "  <item speed=\"%d\" brightness=\"%d\" deriction=\"%d\" selection=\"%d\" />\n",
            CLAMP(s->speed, 0, 2), CLAMP(s->brightness, 0, 5),
            CLAMP(s->direction, 0, 3), CLAMP(s->selection, 0, 1));
    }
    g_string_append(xml, "</effect>\n");
    char *path = kg_user_path("ledeffect.xml");
    bool ok = g_file_set_contents(path, xml->str, xml->len, error);
    g_free(path);
    g_string_free(xml, TRUE);
    return ok;
}

bool kg_profile_save_macros(KgProfile *profile, GError **error)
{
    GString *xml = g_string_new("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    g_string_append_printf(xml,
        "<config type=\"3\" repeat=\"%d\" mode=\"%d\" delay=\"%d\" media=\"1\" function=\"3\" group=\"0\" skcode=\"84\" />\n<macro>\n",
        MAX(1, profile->repeat), CLAMP(profile->delay_mode, 0, 2), MAX(0, profile->delay_ms));
    for (guint i = 0; i < profile->macro_groups->len; ++i) {
        KgMacroGroup *group = g_ptr_array_index(profile->macro_groups, i);
        char *gname = g_markup_escape_text(group->name ? group->name : "Group", -1);
        g_string_append_printf(xml, "  <group name=\"%s\">\n", gname);
        g_free(gname);
        for (guint j = 0; j < group->events->len; ++j) {
            KgMacroEvent *event = g_ptr_array_index(group->events, j);
            char *ename = g_markup_escape_text(event->name ? event->name : "", -1);
            g_string_append_printf(xml,
                "    <item code=\"%d\" state=\"%d\" delay=\"%d\" name=\"%s\" />\n",
                CLAMP(event->code, 0, 65535), CLAMP(event->state, 0, 1), CLAMP(event->delay_ms, 0, 60000), ename);
            g_free(ename);
        }
        g_string_append(xml, "  </group>\n");
    }
    g_string_append(xml, "</macro>\n");
    char *path = kg_user_path("macro.xml");
    bool ok = g_file_set_contents(path, xml->str, xml->len, error);
    g_free(path);
    g_string_free(xml, TRUE);
    return ok;
}

bool kg_profile_save_records(KgProfile *profile, GError **error)
{
    GString *xml = g_string_new("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    for (guint i = 0; i < profile->record_assignments->len; ++i) {
        KgRecordAssignment *record = g_ptr_array_index(profile->record_assignments, i);
        char *name = g_markup_escape_text(record->name ? record->name : "", -1);
        char *group = g_markup_escape_text(record->group ? record->group : "", -1);
        g_string_append_printf(xml, "<record code=\"%d\" type=\"%d\" repeat=\"%d\" name=\"%s\" group=\"%s\">\n",
            CLAMP(record->target_code, 0, 65535), CLAMP(record->type, 0, 255),
            CLAMP(record->repeat, 0, 65535), name, group);
        g_free(name); g_free(group);
        for (guint j = 0; j < record->events->len; ++j) {
            KgMacroEvent *event = g_ptr_array_index(record->events, j);
            char *ename = g_markup_escape_text(event->name ? event->name : "", -1);
            g_string_append_printf(xml, "  <item code=\"%d\" state=\"%d\" delay=\"%d\" name=\"%s\" />\n",
                CLAMP(event->code, 0, 65535), CLAMP(event->state, 0, 1),
                CLAMP(event->delay_ms, 0, 60000), ename);
            g_free(ename);
        }
        g_string_append(xml, "</record>\n");
    }
    char *path = kg_user_path("record.xml");
    bool ok = g_file_set_contents(path, xml->str, xml->len, error);
    g_free(path); g_string_free(xml, TRUE);
    return ok;
}

bool kg_profile_save_side_model(KgProfile *profile, GError **error)
{
    GString *xml = g_string_new("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    g_string_append_printf(xml, "<effect sel=\"%d\">\n", CLAMP(profile->side_selected, 0, 11));
    for (int i = 0; i < 12; ++i)
        g_string_append_printf(xml, "  <item brightness=\"%d\" />\n", CLAMP(profile->side_brightness[i], 0, 7));
    g_string_append(xml, "</effect>\n");
    char *path = kg_user_path("sidemodel.xml");
    bool ok = g_file_set_contents(path, xml->str, xml->len, error);
    g_free(path); g_string_free(xml, TRUE);
    return ok;
}

const char *kg_effect_name(unsigned index)
{
    return index < 22 ? effect_names[index] : "Unknown";
}
