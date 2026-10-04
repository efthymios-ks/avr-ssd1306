#ifndef SSD1306_CONFIG_H
#define SSD1306_CONFIG_H

// Panel geometry. Width is always 128 for SSD1306; height is 32 or 64 on the
// common breakouts (72 and 48 variants exist but are rare).
#ifndef SSD1306_WIDTH
#define SSD1306_WIDTH 128u
#endif
#ifndef SSD1306_HEIGHT
#define SSD1306_HEIGHT 64u
#endif

// 7-bit I2C slave address. The two factory options are 0x3C (default) and
// 0x3D, selected on the module by a solder bridge on the SA0 pad.
#ifndef SSD1306_I2C_ADDRESS
#define SSD1306_I2C_ADDRESS 0x3Cu
#endif

// Optional reset pin. Leave undefined if the module has no RST line, which is
// the case for most 4-pin I2C OLED breakouts (VCC/GND/SCL/SDA only). When
// defined, ssd1306_init() pulses the pin low -> high during startup.
// #define SSD1306_PIN_RST D, 4

#if (SSD1306_HEIGHT != 32u) && (SSD1306_HEIGHT != 64u)
#error "SSD1306_HEIGHT must be 32 or 64"
#endif

#if (SSD1306_WIDTH != 128u)
#error "SSD1306_WIDTH must be 128 (the SSD1306 controller is fixed at 128 columns)"
#endif

#endif
