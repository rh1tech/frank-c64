/*
 *  input.h - keyboards and pads, frank-sdk's, as the C64 and the UI see them
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void input_init(void);

/* Pump frank-sdk's inputs and sort the key events: to the C64's keyboard
 * matrix and joysticks, or, while a window is open, to the UI's queue.
 * Hotkeys (F9..F12, Ctrl+Alt+Del) are acted on here either way. Called
 * once a frame by the emulation (Display::PollKeyboard) and by the UI. */
void input_poll(void);

/* The C64's view: the keyboard matrix (both orientations) and the two
 * joystick ports, active low. */
void input_c64_state(uint8_t *key_matrix, uint8_t *rev_matrix, uint8_t *joystick1, uint8_t *joystick2);

/* The menus are shown: keys go to them (input_ui_key; the pads they read
 * themselves), nothing reaches the C64. */
void input_set_ui_mode(bool ui);
bool input_ui_key(uint8_t *usage, bool *down);

/* The hotkeys' requests, read and cleared by the main loop. */
bool input_take_files_request(void);
bool input_take_settings_request(void);

/* A key event from the console (~C key ...~, the bench): delivered through
 * the keyboards' path, one per poll, after `wait_polls` further polls.
 * False when the queue is full. */
bool input_inject(uint8_t usage, bool down, uint8_t wait_polls);

/* Settings (ui_cfg): the port the first pad and the arrow keys drive (1 or
 * 2), and whether the arrow keys are a joystick at all. */
void input_set_joy_port(int port);
int input_get_joy_port(void);
void input_set_arrows_joystick(bool on);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_H */
