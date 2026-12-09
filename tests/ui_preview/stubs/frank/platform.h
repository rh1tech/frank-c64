#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
size_t frank_psram_size(void);
void frank_watchdog_feed(void);
int frank_console_poll(void (*on_char)(int), void (*on_cmd)(const char *));
void frank_crumb(uint32_t stage, uint32_t arg);
void frank_reboot_clean(bool bootsel);
void *frank_psram_malloc(size_t n);
