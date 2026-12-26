#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "tinygo_wifi_shim.h"

#define MAX_NAMESPACES 16
#define MAX_ENTRIES 128
#define KEY_MAX 16

typedef struct nvs_entry {
    uint32_t ns;
    char key[KEY_MAX];
    uint32_t type;
    uint32_t len;
    uint8_t *data;
    struct nvs_entry *next;
} nvs_entry_t;

typedef struct nvs_namespace {
    bool used;
    char name[KEY_MAX];
} nvs_namespace_t;

static nvs_namespace_t namespaces[MAX_NAMESPACES];
static nvs_entry_t *entries;

static void copy_name(char *dst, const char *src)
{
    size_t i = 0;
    if (src) {
        while (i + 1 < KEY_MAX && src[i]) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

esp_err_t nvs_open(const char *name, nvs_open_mode_t open_mode, nvs_handle_t *out_handle)
{
    if (!name || !out_handle || !name[0]) {
        return ESP_ERR_NVS_INVALID_NAME;
    }
    uint32_t ns;
    for (ns = 0; ns < MAX_NAMESPACES; ns++) {
        if (namespaces[ns].used && strcmp(namespaces[ns].name, name) == 0) {
            break;
        }
    }
    if (ns == MAX_NAMESPACES) {
        if (open_mode == NVS_READONLY) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        for (ns = 0; ns < MAX_NAMESPACES; ns++) {
            if (!namespaces[ns].used) {
                namespaces[ns].used = true;
                copy_name(namespaces[ns].name, name);
                break;
            }
        }
        if (ns == MAX_NAMESPACES) {
            return ESP_ERR_NO_MEM;
        }
    }
    *out_handle = ns + 1;
    return ESP_OK;
}

esp_err_t nvs_close(nvs_handle_t handle)
{
    (void)handle;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    if (handle == 0 || handle > MAX_NAMESPACES) {
        return ESP_ERR_NVS_INVALID_HANDLE;
    }
    return ESP_OK;
}

static nvs_entry_t *find_entry(nvs_handle_t handle, const char *key)
{
    if (handle == 0 || handle > MAX_NAMESPACES || !key || !key[0]) {
        return NULL;
    }
    uint32_t ns = handle - 1;
    for (nvs_entry_t *e = entries; e; e = e->next) {
        if (e->ns == ns && strcmp(e->key, key) == 0) {
            return e;
        }
    }
    return NULL;
}

static esp_err_t set_value(nvs_handle_t handle, const char *key, uint32_t type,
                           const void *value, uint32_t len)
{
    if (handle == 0 || handle > MAX_NAMESPACES || !namespaces[handle - 1].used) {
        return ESP_ERR_NVS_INVALID_HANDLE;
    }
    if (!key || !key[0]) {
        return ESP_ERR_NVS_INVALID_NAME;
    }
    if (strlen(key) >= KEY_MAX) {
        return ESP_ERR_NVS_KEY_TOO_LONG;
    }
    nvs_entry_t *e = find_entry(handle, key);
    if (!e) {
        int count = 0;
        for (nvs_entry_t *it = entries; it; it = it->next) {
            count++;
        }
        if (count >= MAX_ENTRIES) {
            return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
        }
        e = malloc(sizeof(*e));
        if (!e) {
            return ESP_ERR_NO_MEM;
        }
        memset(e, 0, sizeof(*e));
        e->ns = handle - 1;
        copy_name(e->key, key);
        e->next = entries;
        entries = e;
    }
    uint8_t *copy = len ? malloc(len) : NULL;
    if (len && !copy) {
        return ESP_ERR_NO_MEM;
    }
    if (len) {
        memcpy(copy, value, len);
    }
    e->type = type;
    e->len = len;
    e->data = copy;
    return ESP_OK;
}

static esp_err_t get_value(nvs_handle_t handle, const char *key, uint32_t type,
                           void *out_value, uint32_t expected_len)
{
    if (handle == 0 || handle > MAX_NAMESPACES) {
        return ESP_ERR_NVS_INVALID_HANDLE;
    }
    nvs_entry_t *e = find_entry(handle, key);
    if (!e) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (type != 0 && e->type != type) {
        return ESP_ERR_NVS_TYPE_MISMATCH;
    }
    if (e->len != expected_len) {
        return ESP_ERR_NVS_TYPE_MISMATCH;
    }
    if (!out_value) {
        return ESP_OK;
    }
    memcpy(out_value, e->data, expected_len);
    return ESP_OK;
}

esp_err_t nvs_set_i8(nvs_handle_t handle, const char *key, int8_t value)
{
    return set_value(handle, key, 0x11, &value, sizeof(value));
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    return set_value(handle, key, 0x01, &value, sizeof(value));
}

esp_err_t nvs_set_u16(nvs_handle_t handle, const char *key, uint16_t value)
{
    return set_value(handle, key, 0x02, &value, sizeof(value));
}

esp_err_t nvs_set_i16(nvs_handle_t handle, const char *key, int16_t value)
{
    return set_value(handle, key, 0x12, &value, sizeof(value));
}

esp_err_t nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value)
{
    return set_value(handle, key, 0x04, &value, sizeof(value));
}

esp_err_t nvs_set_i32(nvs_handle_t handle, const char *key, int32_t value)
{
    return set_value(handle, key, 0x14, &value, sizeof(value));
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length)
{
    return set_value(handle, key, 0x42, value, (uint32_t)length);
}

esp_err_t nvs_get_i8(nvs_handle_t handle, const char *key, int8_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_u16(nvs_handle_t handle, const char *key, uint16_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_i16(nvs_handle_t handle, const char *key, int16_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_i32(nvs_handle_t handle, const char *key, int32_t *out_value)
{
    return get_value(handle, key, 0, out_value, sizeof(*out_value));
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out_value, size_t *length)
{
    if (!length) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_entry_t *e = find_entry(handle, key);
    if (!e) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (e->type != 0x42) {
        return ESP_ERR_NVS_TYPE_MISMATCH;
    }
    if (!out_value) {
        *length = e->len;
        return ESP_OK;
    }
    if (*length < e->len) {
        *length = e->len;
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(out_value, e->data, e->len);
    *length = e->len;
    return ESP_OK;
}
