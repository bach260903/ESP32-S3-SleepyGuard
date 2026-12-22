#pragma once
/* host fake for tests/host/test_detect_service.c: log lines only when g_host_log is set */
#include <stdio.h>
extern int g_host_log;
#define HOST_LOG(tag, fmt, ...)                                  \
    do {                                                         \
        if (g_host_log) printf("%s: " fmt "\n", tag, ##__VA_ARGS__); \
        else (void)tag;                                          \
    } while (0)
#define ESP_LOGI(tag, fmt, ...) HOST_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) HOST_LOG(tag, fmt, ##__VA_ARGS__)
#define ESP_LOGE(tag, fmt, ...) HOST_LOG(tag, fmt, ##__VA_ARGS__)
