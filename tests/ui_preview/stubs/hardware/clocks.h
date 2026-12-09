#pragma once
#include <stdint.h>
enum { clk_sys = 5 };
uint32_t clock_get_hz(int clk);
