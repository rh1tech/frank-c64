/* frank-c64 — tools/host_render: the platform's PSRAM heap is malloc */
#pragma once
#include <stdlib.h>
static inline void *frank_psram_malloc(size_t n) { return calloc(1, n); }
