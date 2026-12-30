#pragma once
#include <cstdio>
#define ESP_LOGW(tag, fmt, ...) printf("[W][%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(...) ((void) 0)
#define ESP_LOGV(tag, fmt, ...) do {} while (0)
