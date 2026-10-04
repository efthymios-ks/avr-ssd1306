#ifndef SSD1306_INTERNAL_H
#define SSD1306_INTERNAL_H

// Internal API. Not for application code — subject to change without notice.
// Included only by src/ssd1306.c and tests/test_ssd1306.c.

#include <stdint.h>
#include <avr/pgmspace.h>

// Expose the PROGMEM init command table so the test can compare captured TWI
// traffic against the exact byte sequence the chip layer sends.
extern const uint8_t ssd1306_init_cmds[] PROGMEM;
extern const uint8_t ssd1306_init_cmds_length;

#endif
