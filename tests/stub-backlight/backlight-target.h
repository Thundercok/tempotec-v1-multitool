#include <stdbool.h>
bool backlight_hw_init(void);
void backlight_hw_on(void);
void backlight_hw_off(void);
void backlight_hw_brightness(int brightness);
void lcd_awake(void);
void lcd_sleep(void);
