// SSD1306 demo: text, shapes, horizontal scroll, inversion toggle. Target
// ATmega328P DIP-28, 4-pin I2C OLED on address 0x3C. SDA = PC4 (DIP 27),
// SCL = PC5 (DIP 28); most modules carry their own I2C pull-ups. Also
// builds for ATmega32 (SDA = PC1 / DIP 23, SCL = PC0 / DIP 22).
//
// Wiring: see README.md for the full table. No RST pin is wired because the
// common 4-pin OLED modules omit it.

#include <util/delay.h>
#include <avr/pgmspace.h>
#include <stdbool.h>

#include "ssd1306.h"
#include "glcd.h"
#include "fonts/font_5x8.h"

static const char PROGMEM msg_title[] = "avr-ssd1306 v2";

int main(void)
{
    ssd1306_init();
    glcd_clear();

    // Title in the small 5x8 font.
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    glcd_goto(10, 2);
    glcd_print_string_p(msg_title);

    // Shape sampler across the middle.
    glcd_draw_rect(2, 20, 24, 20, GLCD_BLACK);
    glcd_draw_circle(50, 30, 10, GLCD_BLACK);
    glcd_draw_triangle(80, 40, 110, 40, 95, 20, GLCD_BLACK);

    // Border around the whole screen.
    glcd_draw_rect(0, 0, 128, 64, GLCD_BLACK);

    glcd_render();

    // Horizontal left scroll over the whole screen for 2 seconds.
    ssd1306_scroll_left(0, (uint8_t)(SSD1306_HEIGHT / 8u - 1u), 7);
    _delay_ms(2000);
    ssd1306_scroll_stop();

    // Re-render after scrolling (the controller's scroll offset persists
    // until the next addressing command).
    glcd_render();

    // Inversion toggle every 1 second.
    bool invert = false;
    while (1) {
        _delay_ms(1000);
        invert = !invert;
        glcd_set_inverted(invert);
        glcd_render();
    }
}
