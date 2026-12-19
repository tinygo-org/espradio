#ifndef TINYGO_ESP_LOG_H
#define TINYGO_ESP_LOG_H
#include "tinygo_wifi_shim.h"
#define ESP_LOG_NONE 0
#define ESP_LOG_ERROR 1
#define ESP_LOG_WARN 2
#define ESP_LOG_INFO 3
#define ESP_LOG_DEBUG 4
#define ESP_LOG_VERBOSE 5
#define ESP_LOG_LEVEL_LOCAL(level, tag, format, ...) esp_log_write((level), (tag), format, ##__VA_ARGS__)
#endif
