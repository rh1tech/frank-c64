#pragma once
#include <stdint.h>
typedef struct { struct { uint32_t timing; } m[2]; } qmi_hw_t;
extern qmi_hw_t *qmi_hw;
#define QMI_M1_TIMING_CLKDIV_BITS 0xFF
#define QMI_M1_TIMING_CLKDIV_LSB 0
