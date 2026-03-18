/* Screen backlight on the V1 (PWM brightness in sysfs). Host builds do nothing. */
#ifndef PLAYER_BACKLIGHT_H
#define PLAYER_BACKLIGHT_H

/* Remembers the current brightness so it can be restored. */
void backlight_init(void);
/* on = 1 restores the remembered brightness; on = 0 turns the light off. */
void backlight_set(int on);
/* Sets the brightness (sysfs value, 1..101 on the V1) used while lit. */
void backlight_level(int v);
/* Restores the light. Call before exit. */
void backlight_close(void);

#endif
