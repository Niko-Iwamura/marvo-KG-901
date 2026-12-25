#include "device.h"

#include <stdlib.h>
#include <string.h>

static void kg_device_info_free(gpointer ptr)
{
    KgDeviceInfo *info = ptr;
    if (!info) return;
    free(info->path);
    free(info->manufacturer);
    free(info->product);
    free(info->serial);
    free(info);
}

int kg_hid_init(void) { return hid_init(); }
void kg_hid_exit(void) { hid_exit(); }

GPtrArray *kg_device_enumerate(void)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(kg_device_info_free);
    struct hid_device_info *it = hid_enumerate(KG901_VID, KG901_PID);
    for (struct hid_device_info *p = it; p; p = p->next) {
        KgDeviceInfo *info = calloc(1, sizeof(*info));
        if (!info) continue;
        info->path = p->path ? strdup(p->path) : NULL;
        info->manufacturer = p->manufacturer_string ? wcsdup(p->manufacturer_string) : NULL;
        info->product = p->product_string ? wcsdup(p->product_string) : NULL;
        info->serial = p->serial_number ? wcsdup(p->serial_number) : NULL;
        info->interface_number = p->interface_number;
        info->usage_page = p->usage_page;
        info->usage = p->usage;
        if (!info->path) { kg_device_info_free(info); continue; }
        g_ptr_array_add(out, info);
    }
    hid_free_enumeration(it);
    return out;
}

void kg_device_list_free(GPtrArray *devices)
{
    if (devices) g_ptr_array_unref(devices);
}

bool kg_device_open(KgDevice *device, const char *path, wchar_t **error_out)
{
    if (error_out) *error_out = NULL;
    if (!device || !path) return false;
    kg_device_close(device);
    device->handle = hid_open_path(path);
    if (!device->handle) {
        if (error_out) *error_out = wcsdup(L"hid_open_path() failed; check udev permissions and that no other process owns the interface.");
        return false;
    }
    device->path = strdup(path);
    if (!device->path) {
        hid_close(device->handle);
        device->handle = NULL;
        return false;
    }
    (void)hid_set_nonblocking(device->handle, 0);
    return true;
}

void kg_device_close(KgDevice *device)
{
    if (!device) return;
    if (device->handle) hid_close(device->handle);
    device->handle = NULL;
    free(device->path);
    device->path = NULL;
}

/* Static disassembly: 0x41d08c sends 07 F1 00 00 00 00 00 00 with
 * HidD_SetFeature and then reads an 8-byte HidD_GetFeature report.
 * Both vendor helpers use a fixed 8-byte length. */
bool kg_device_query(KgDevice *device, uint8_t response[KG901_REPORT_LEN], wchar_t **error_out)
{
    uint8_t report[KG901_REPORT_LEN] = { KG901_REPORT_ID, 0xF1, 0, 0, 0, 0, 0, 0 };
    if (error_out) *error_out = NULL;
    if (!device || !device->handle || !response) return false;
    if (hid_send_feature_report(device->handle, report, sizeof(report)) < 0) {
        if (error_out) { const wchar_t *e = hid_error(device->handle); *error_out = e ? wcsdup(e) : NULL; }
        return false;
    }
    /* The kernel only accepts a feature-report read whose length is a
     * multiple of 8 (observed: 16, 24, 32, ... succeed; 8 fails with
     * -EINVAL). Read into a padded buffer, then copy the first
     * KG901_REPORT_LEN bytes back out. */
    uint8_t padded[KG901_REPORT_LEN * 8] = { 0 };
    padded[0] = KG901_REPORT_ID;
    int got = hid_get_feature_report(device->handle, padded, sizeof(padded));
    if (got < KG901_REPORT_LEN) {
        if (error_out) { const wchar_t *e = hid_error(device->handle); *error_out = e ? wcsdup(e) : NULL; }
        return false;
    }
    memcpy(response, padded, KG901_REPORT_LEN);
    return true;
}

/* Reconstructed from the vendor function at 0x41fa00:
 * 07 FF direction effect-index speed selection direction brightness.
 * Direction mapping observed in the Windows routine: 1->0, 2->1, 3->2. */
bool kg_device_set_led(KgDevice *device, unsigned effect_index, unsigned speed,
                       unsigned brightness, unsigned direction, unsigned selection,
                       wchar_t **error_out)
{
    uint8_t report[KG901_REPORT_LEN];
    if (error_out) *error_out = NULL;
    if (!device || !device->handle) return false;
    if (effect_index >= 22 || speed > 2 || brightness > 5 || selection > 1 || direction > 3) {
        if (error_out) *error_out = wcsdup(L"LED settings are outside the vendor driver's supported ranges.");
        return false;
    }
    if (direction == 1) direction = 0;
    else if (direction == 2) direction = 1;
    else if (direction == 3) direction = 2;
    report[0] = KG901_REPORT_ID;
    report[1] = 0xFF;
    report[2] = (uint8_t)direction;
    report[3] = (uint8_t)effect_index;
    report[4] = (uint8_t)speed;
    report[5] = (uint8_t)selection;
    report[6] = (uint8_t)direction;
    report[7] = (uint8_t)brightness;
    if (hid_send_feature_report(device->handle, report, sizeof(report)) < 0) {
        if (error_out) { const wchar_t *e = hid_error(device->handle); *error_out = e ? wcsdup(e) : NULL; }
        return false;
    }
    return true;
}
