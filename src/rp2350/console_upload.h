/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <stdbool.h>

/* True when a transfer started and the audio pacing needs restarting. */
bool console_upload(const char *args);
/* The upload asked for on the console (main.c), if there is one; the same result. */
bool console_upload_poll(void);
