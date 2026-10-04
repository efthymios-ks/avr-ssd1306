#ifndef SSD1306_H
#define SSD1306_H

#ifdef __cplusplus
extern "C" {
#endif

#include "glcd.h"
#include "twi.h"
#include "ssd1306_config.h"

#include <stdint.h>
#include <stdbool.h>

// Return code for every public ssd1306_* call. SSD1306_OK is zero so callers
// can write `if (ssd1306_init() != SSD1306_OK) { ... }`.
typedef enum {
    SSD1306_OK = 0,
    SSD1306_ERROR_I2C,
} ssd1306_status;

// Initialise the TWI hardware (unless already initialised by the caller),
// release the optional reset pin, run the SSD1306 init command list and
// attach the shared framebuffer to the glcd core. Call once at startup.
ssd1306_status ssd1306_init(void);

// Push the shared framebuffer to the panel. Respects glcd_set_inverted().
// Returns SSD1306_ERROR_I2C on any TWI failure during the transaction.
ssd1306_status glcd_render(void);

// 0..255. 0 is dimmest (but display is still on), 255 is brightest.
ssd1306_status ssd1306_set_contrast(uint8_t contrast);

// Scroll the 8-row pages [start_page..end_page] continuously. rate_code is a
// 3-bit frame interval (0..7); see the datasheet 0x26/0x27 command table.
// Call ssd1306_scroll_stop() to halt. Scrolling is a controller-side effect
// that does not touch the framebuffer.
ssd1306_status ssd1306_scroll_left(uint8_t start_page, uint8_t end_page, uint8_t rate_code);
ssd1306_status ssd1306_scroll_right(uint8_t start_page, uint8_t end_page, uint8_t rate_code);
ssd1306_status ssd1306_scroll_stop(void);

// Rev 1.5 fade / blink. interval_frames is a 4-bit value shifted into the
// low nibble of the data byte; the top bits are the enable/blink flags
// mandated by command 0x23.
ssd1306_status ssd1306_set_fade(bool enable, bool blink, uint8_t interval_frames);

// Rev 1.5 zoom-in (command 0xD6). true doubles each row vertically.
ssd1306_status ssd1306_set_zoom(bool enable);

#ifdef __cplusplus
}
#endif

#endif
