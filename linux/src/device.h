#ifndef KG901_DEVICE_H
#define KG901_DEVICE_H
#include <glib.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#include <hidapi/hidapi.h>
#define KG901_VID 0x1a2c
#define KG901_PID 0x99f4
#define KG901_INTERFACE 1
#define KG901_USAGE 7
#define KG901_REPORT_LEN 8
#define KG901_REPORT_ID 0x07
typedef struct {
    char *path;
    wchar_t *manufacturer;
    wchar_t *product;
    wchar_t *serial;
    int interface_number;
    unsigned short usage_page;
    unsigned short usage;
} KgDeviceInfo;
typedef struct { hid_device *handle; char *path; } KgDevice;
int kg_hid_init(void);
void kg_hid_exit(void);
GPtrArray *kg_device_enumerate(void);
void kg_device_list_free(GPtrArray *devices);
bool kg_device_open(KgDevice *device, const char *path, wchar_t **error_out);
void kg_device_close(KgDevice *device);
bool kg_device_query(KgDevice *device, uint8_t response[KG901_REPORT_LEN], wchar_t **error_out);
bool kg_device_set_led(KgDevice *device, unsigned effect_index, unsigned speed,
                       unsigned brightness, unsigned direction, unsigned selection,
                       wchar_t **error_out);
#endif