#pragma once
/* host fake for tests/host/test_detect_service.c */
#include <stddef.h>
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_SPIRAM 4
static inline size_t heap_caps_get_free_size(int caps) { return caps ? 1000U : 0U; }
