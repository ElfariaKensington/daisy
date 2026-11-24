/* Input state shared by user32 (messages, GetAsyncKeyState) and dinput8 (device state). */
#pragma once
#include <stdint.h>
extern uint8_t  pe2_dik[256];        /* DirectInput scancode -> 0x80 when down */
extern uint8_t  pe2_vk[256];         /* virtual key -> 0x80 when down */
extern int32_t  pe2_mouse_dx, pe2_mouse_dy, pe2_mouse_dz;   /* accumulated since last DInput read */
extern uint8_t  pe2_mouse_btn[8];
extern uint8_t  pe2_mouse_press[8];  /* pressed since the last DInput read */
extern int      pe2_mouse_captured;  /* DInput exclusive mouse: cursor hidden and decoupled */
void pe2_pump_events(void);
/* buffered DInput keyboard events (scancode, down) */
void pe2_dik_event(uint8_t scan, int down);
int  pe2_dik_pop(uint8_t *scan, int *down, uint32_t *time, uint32_t *seq);
void pe2_set_mouse_capture(int on);
