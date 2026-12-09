#pragma once
#include "pico.h"
#include <stdint.h>
typedef uint64_t absolute_time_t;
uint32_t to_ms_since_boot(absolute_time_t t);
absolute_time_t get_absolute_time(void);
void busy_wait_us_32(uint32_t us);
absolute_time_t make_timeout_time_ms(uint32_t ms);
int time_reached(absolute_time_t t);
int getchar_timeout_us(uint32_t timeout_us);
#define tight_loop_contents() ((void)0)
