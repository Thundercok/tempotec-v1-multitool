/* What a machine must give. plat_v1.c is the V1, plat_host.c a scripted stand-in. */
#ifndef PLAT_H
#define PLAT_H

#include <stdint.h>

#include "pad.h"

int plat_open(void);                   /* 0 ok; before Doom loads: the keys are ours from here */
void plat_close(void);                 /* safe to call twice */
uint32_t plat_ms(void);                /* stands still while asleep */
void plat_wait(uint32_t ms);
uint16_t *plat_page(int *stride);      /* where the next picture goes: 240x320 RGB565 */
void plat_show(void);                  /* it is drawn */
void plat_input(pad_t *p, const pad_ctx_t *c);
void plat_sleep(void);                 /* returns when woken; ends the program after an hour */
int plat_sound(void);                  /* begins to call mix_render; 0 ok */

#endif
