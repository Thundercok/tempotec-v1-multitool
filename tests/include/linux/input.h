/* The few <linux/input.h> constants the host tests need, for macOS.
 * Values from the Linux UAPI header. */
#ifndef TEST_LINUX_INPUT_H
#define TEST_LINUX_INPUT_H
#define EV_SYN              0x00
#define EV_KEY              0x01
#define EV_ABS              0x03
#define SYN_REPORT          0
#define SYN_MT_REPORT       2
#define ABS_X               0x00
#define ABS_Y               0x01
#define ABS_MT_TOUCH_MAJOR  0x30
#define ABS_MT_POSITION_X   0x35
#define ABS_MT_POSITION_Y   0x36
#define ABS_MT_TRACKING_ID  0x39
#define ABS_MT_PRESSURE     0x3a
#endif
