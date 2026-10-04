# avr-ssd1306

I2C SSD1306 OLED driver (128x64 and 128x32) for AVR microcontrollers.

[![ci](https://github.com/efthymios-ks/avr-ssd1306/actions/workflows/ci.yml/badge.svg)](https://github.com/efthymios-ks/avr-ssd1306/actions/workflows/ci.yml)

![Demonstration 1](docs/images/demonstration_1.png)
![Demonstration 2](docs/images/demonstration_2.png)

## Features
- Shared `glcd.c` drawing core: lines, rects, round rects, triangles, circles, bitmaps, text — all into a 1 KiB framebuffer.
- Pluggable fonts via the `glcd_font` struct; three bundled.
- Shared `twi.c` master-mode driver with timeout, NACK propagation, and a scripted-test seam.
- One I2C transaction per full-frame blit (1 START + 1026 bytes vs 64 fragmented transactions in v1).
- Init sent as a single PROGMEM-staged command list — 25 opcodes in one transaction.
- Status-return API: every public call returns `ssd1306_status`.
- Rev 1.5 commands: fade/blink (`0x23`) and zoom (`0xD6`).
- Builds clean at `-Wall -Wextra -Werror` on both `-Os` and `-O0`.
- Host-side Unity tests cover the chip layer, the shared GLCD core, and the TWI stub.

## Supported MCUs and toolchain
Verified on ATmega328P (default, DIP-28) and ATmega32.  
Toolchain is avr-gcc with `-std=gnu99`.

## Wiring (default demo, ATmega328P DIP-28)
The common 4-pin I2C OLED module exposes VCC, GND, SCL, SDA — no RESET.  
Most modules carry their own 4.7 kΩ pull-ups on SDA/SCL;  
the TWI driver still enables the internal pull-ups as a safety net.

| Signal | Module pin | AVR pin | DIP-28 | Config macro         | Description |
|--------|------------|---------|--------|----------------------|-------------|
| VCC    | 1          | +3.3/5V | 7      | —                    | Logic supply (most modules are 3.3-5 V tolerant) |
| GND    | 2          | GND     | 8      | —                    | Ground |
| SCL    | 3          | PC5     | 28     | hardware-fixed       | I2C clock (ATmega328P TWI SCL) |
| SDA    | 4          | PC4     | 27     | hardware-fixed       | I2C data (ATmega328P TWI SDA) |
| RST    | optional   | PD4     | 6      | `SSD1306_PIN_RST`    | Optional reset; most 4-pin boards omit it |

On the ATmega32 the TWI pins live on PC0 (SCL / DIP 22) and PC1 (SDA / DIP 23).  
The `twi.c` module enables the correct pull-ups automatically based on `__AVR_ATmega32__`.

7-bit addresses 0x3C (default) and 0x3D are selected by a solder bridge on the SA0 pad of the module.  
Set `SSD1306_I2C_ADDRESS` in your build to match.

## Quick start

```c
#include "ssd1306.h"
#include "glcd.h"
#include "fonts/font_5x8.h"

int main(void)
{
    // Bring up TWI and the panel; bail out on I2C bring-up failure.
    ssd1306_status status = ssd1306_init();
    if (status != SSD1306_OK) {
        while (1) { } // Usually a missing module or wrong I2C address.
    }

    // Clear and paint the whole framebuffer black for a solid background.
    glcd_fill_screen(GLCD_BLACK);

    // Print a label in white using the 5x8 font (overwrite mode clears glyph background).
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    glcd_goto(10, 2);
    glcd_print_string("Hello, OLED!");

    // Push the framebuffer to the panel in one I2C transaction.
    glcd_render();

    while (1) { }
}
```

## API

### ssd1306_init
- `ssd1306_status ssd1306_init(void)`
- Does: initialises TWI (unless already up), releases the optional reset pin, runs the init command list, and attaches the shared framebuffer to the glcd core.
- Returns: `SSD1306_OK`, or `SSD1306_ERROR_I2C` on any TWI failure.
- Notes: call once at startup before any `glcd_*` drawing calls.

### glcd_render
- `ssd1306_status glcd_render(void)`
- Does: pushes the shared framebuffer to the panel in a single I2C transaction.
- Returns: `SSD1306_OK`, or `SSD1306_ERROR_I2C` on any TWI failure.
- Notes: respects `glcd_set_inverted()`; the whole 1024-byte frame ships as one 1025-byte write.

### ssd1306_set_contrast
- `ssd1306_status ssd1306_set_contrast(uint8_t contrast)`
- Does: writes the datasheet contrast register (command `0x81`).
- Params: `contrast` 0..255; 0 is dimmest (display still on), 255 is brightest.
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.

### ssd1306_scroll_left
- `ssd1306_status ssd1306_scroll_left(uint8_t start_page, uint8_t end_page, uint8_t rate_code)`
- Does: starts a continuous horizontal left-scroll across pages `[start_page..end_page]`.
- Params: `rate_code` is a 3-bit frame interval (0..7); see the datasheet 0x27 command table.
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.
- Notes: scrolling is a controller-side effect and does not touch the framebuffer; call `ssd1306_scroll_stop()` to halt.

### ssd1306_scroll_right
- `ssd1306_status ssd1306_scroll_right(uint8_t start_page, uint8_t end_page, uint8_t rate_code)`
- Does: starts a continuous horizontal right-scroll across pages `[start_page..end_page]`.
- Params: `rate_code` is a 3-bit frame interval (0..7); see the datasheet 0x26 command table.
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.
- Notes: same framebuffer-free semantics as `ssd1306_scroll_left`.

### ssd1306_scroll_stop
- `ssd1306_status ssd1306_scroll_stop(void)`
- Does: deactivates scroll (command `0x2E`).
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.

### ssd1306_set_fade
- `ssd1306_status ssd1306_set_fade(bool enable, bool blink, uint8_t interval_frames)`
- Does: configures the Rev 1.5 fade/blink feature (command `0x23`).
- Params: `interval_frames` is a 4-bit value shifted into the low nibble; `enable` and `blink` set the top bits mandated by the command.
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.

### ssd1306_set_zoom
- `ssd1306_status ssd1306_set_zoom(bool enable)`
- Does: toggles the Rev 1.5 vertical zoom-in (command `0xD6`).
- Params: `true` doubles each row vertically.
- Returns: `SSD1306_OK` or `SSD1306_ERROR_I2C`.

### ssd1306_status
- `typedef enum { SSD1306_OK = 0, SSD1306_ERROR_I2C } ssd1306_status`
- Does: return code for every public `ssd1306_*` call.
- Notes: `SSD1306_OK` is zero so callers can write `if (ssd1306_init() != SSD1306_OK) { ... }`.

### glcd_attach_buffer
- `void glcd_attach_buffer(uint8_t *buffer, uint8_t width_px, uint8_t height_px)`
- Does: attaches the chip-specific framebuffer to the shared drawing core.
- Params: `buffer` must be `width_px * height_px / 8` bytes and persist for the lifetime of the program.
- Notes: called once by `ssd1306_init()`; also usable by other chip layers.

### glcd_clear
- `void glcd_clear(void)`
- Does: zeros the framebuffer and moves the cursor to `(0, 0)`.

### glcd_clear_line
- `void glcd_clear_line(uint8_t row)`
- Does: zeros one 8-row page.

### glcd_fill_screen
- `void glcd_fill_screen(glcd_color color)`
- Does: fills the whole framebuffer with `GLCD_WHITE` or `GLCD_BLACK`.

### glcd_goto
- `void glcd_goto(uint8_t x, uint8_t y)`
- Does: moves the cursor to the given pixel coordinate.
- Notes: both axes are clamped against the attached panel size.

### glcd_goto_line
- `void glcd_goto_line(uint8_t row)`
- Does: moves the cursor to the start of the given 8-row page.

### glcd_get_x
- `uint8_t glcd_get_x(void)`
- Does: returns the cached cursor X coordinate.
- Returns: current pixel X.

### glcd_get_y
- `uint8_t glcd_get_y(void)`
- Does: returns the cached cursor Y coordinate.
- Returns: current pixel Y.

### glcd_get_line
- `uint8_t glcd_get_line(void)`
- Does: returns the cached cursor page row.
- Returns: current 8-row page index.

### glcd_set_pixel
- `void glcd_set_pixel(uint8_t x, uint8_t y, glcd_color color)`
- Does: sets a single pixel in the framebuffer.
- Notes: out-of-bounds writes are silently dropped; the cursor is not touched.

### glcd_draw_line
- `void glcd_draw_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, glcd_color color)`
- Does: draws a Bresenham line between the two endpoints.

### glcd_draw_rect
- `void glcd_draw_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, glcd_color color)`
- Does: draws a rectangle outline anchored at `(x, y)`.

### glcd_draw_round_rect
- `void glcd_draw_round_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, uint8_t radius, glcd_color color)`
- Does: draws a rounded-rectangle outline.

### glcd_draw_triangle
- `void glcd_draw_triangle(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2, glcd_color color)`
- Does: draws a triangle outline through the three given vertices.

### glcd_draw_circle
- `void glcd_draw_circle(uint8_t cx, uint8_t cy, uint8_t radius, glcd_color color)`
- Does: draws a Bresenham mid-point circle centred on `(cx, cy)`.

### glcd_draw_bitmap
- `void glcd_draw_bitmap(uint8_t x, uint8_t y, uint8_t width, uint8_t height, const uint8_t *bitmap_pgm, glcd_color color)`
- Does: blits a column-major PROGMEM bitmap at `(x, y)`.

### glcd_fill_rect
- `void glcd_fill_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, glcd_color color)`
- Does: fills a rectangle using an 8-pixel column-mask fast path.

### glcd_fill_round_rect
- `void glcd_fill_round_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, uint8_t radius, glcd_color color)`
- Does: fills a rounded rectangle.

### glcd_fill_triangle
- `void glcd_fill_triangle(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2, glcd_color color)`
- Does: fills a triangle using an integer scanline algorithm.
- Notes: handles horizontal edges without divide-by-zero; no libm dependency.

### glcd_fill_circle
- `void glcd_fill_circle(uint8_t cx, uint8_t cy, uint8_t radius, glcd_color color)`
- Does: fills a circle using horizontal scanlines.

### glcd_set_inverted
- `void glcd_set_inverted(bool inverted)`
- Does: flips the global render-inversion flag.
- Notes: the framebuffer is left untouched; `glcd_render()` pushes the bitwise complement when the flag is set.

### glcd_is_inverted
- `bool glcd_is_inverted(void)`
- Does: returns the cached render-inversion flag.
- Returns: `true` when inversion is active.

### glcd_invert_rect
- `void glcd_invert_rect(uint8_t x, uint8_t y, uint8_t width, uint8_t height)`
- Does: inverts the pixels inside the rectangle in-place in the framebuffer.

### glcd_set_font
- `void glcd_set_font(const glcd_font *font, glcd_text_mode mode)`
- Does: selects the current font and the glyph blending mode.
- Params: `mode` is `GLCD_OVERWRITE` (clear background) or `GLCD_MERGE` (OR-blend into existing contents).

### glcd_get_char_width
- `uint8_t glcd_get_char_width(char c)`
- Does: returns the rendered width of one glyph in the current font.
- Returns: width in pixels, or `0` when the glyph is outside the font range.

### glcd_get_string_width
- `uint8_t glcd_get_string_width(const char *s)`
- Does: returns the total pixel width of a RAM string in the current font.

### glcd_get_string_width_p
- `uint8_t glcd_get_string_width_p(const char *s_pgm)`
- Does: returns the total pixel width of a PROGMEM string in the current font.

### glcd_print_char
- `void glcd_print_char(char c)`
- Does: draws one glyph at the cursor and advances the cursor by the glyph width plus one trailing column.

### glcd_print_string
- `void glcd_print_string(const char *s)`
- Does: draws a RAM-resident string one glyph at a time.

### glcd_print_string_p
- `void glcd_print_string_p(const char *s_pgm)`
- Does: draws a PROGMEM-resident string one glyph at a time.

### glcd_print_int
- `void glcd_print_int(int32_t value)`
- Does: formats and draws a signed 32-bit integer.
- Notes: handles `INT32_MIN` correctly via `ltoa`.

### glcd_print_float
- `void glcd_print_float(float value, uint8_t decimals)`
- Does: formats and draws a fixed-decimal float.
- Notes: uses integer scaling, round-half-to-even, and zero-padded decimals; no libm dependency.

### glcd_color
- `typedef enum { GLCD_WHITE = 0, GLCD_BLACK = 1 } glcd_color`
- Does: 1-bit pixel color used across the drawing core.
- Notes: `GLCD_BLACK` is "pixel on" (ink), `GLCD_WHITE` is "pixel off", regardless of panel electrical polarity.

### glcd_text_mode
- `typedef enum { GLCD_OVERWRITE = 0, GLCD_MERGE = 1 } glcd_text_mode`
- Does: blending mode for text and bitmap draws.
- Notes: `GLCD_OVERWRITE` clears background pixels first; `GLCD_MERGE` OR-blends into the existing buffer.

### glcd_font
- `typedef struct { const uint8_t *data; uint8_t width; uint8_t height; uint8_t first; uint8_t count; } glcd_font`
- Does: font descriptor with glyph bytes in PROGMEM.
- Notes: layout matches the mikroC X-GLCD exporter — one width byte followed by `width * ceil(height / 8)` column bytes per glyph; `first` is the ASCII code of the first glyph (usually `0x20`).

### Fonts bundled
- `font_5x8` — compact proportional 5x8 default.
- `font_tahoma_11x13` — Tahoma 11x13 proportional.
- `font_tekton_pro_ext_27x28` — Tekton Pro Ext 27x28 display face.

Low-level TWI primitives are also exposed via `twi.h` for applications that need raw bus access.  
See the `avr-twi` repository for the full TWI API reference.

## Configuration

### SSD1306_WIDTH
- `#define SSD1306_WIDTH 128u`
- Does: panel column count in pixels.
- Notes: the SSD1306 controller is fixed at 128 columns; other values trigger a build error.

### SSD1306_HEIGHT
- `#define SSD1306_HEIGHT 64u`
- Does: panel row count in pixels.
- Notes: must be `32u` or `64u`; other values trigger a build error.

### SSD1306_I2C_ADDRESS
- `#define SSD1306_I2C_ADDRESS 0x3Cu`
- Does: 7-bit I2C slave address.
- Notes: the factory options are `0x3C` (default) and `0x3D`, selected by the module's SA0 solder bridge.

### SSD1306_PIN_RST
- `// #define SSD1306_PIN_RST D, 4` (undefined by default)
- Does: optional reset pin as a port/bit pair.
- Notes: leave undefined for the common 4-pin OLED breakouts; when defined, `ssd1306_init()` pulses the pin low then high during startup.

## Memory usage
Before/after comparison on ATmega32 (v1's historical target).

| Build | Flash / RAM |
|-------|------------:|
| v1 (ATmega32, -Os) | did not build |
| v2 (ATmega32, -Os) | 4282 B / 1068 B |

## Build, test, simulate

```powershell
.\Build.ps1
.\Build.ps1 -AllMcus -DebugBuild
.\Build.ps1 -Test
.\Simulate.ps1
.\Simulate.ps1 -NoLaunch
```

`Build.ps1` auto-installs the AVR toolchain (and host gcc for `-Test`) into a per-user cache on first run.  
`-RemoveTools` removes only what the script installed;  
`-NoInstall` fails loudly instead of downloading.  
`Simulate.ps1` runs the SimulIDE visual demo on Windows.

## Limitations
- Read-back from the display is not exposed; drawing goes through the shared framebuffer. The SSD1306 does not support I2C read anyway.
- `glcd_render()` ships the whole frame; dirty-rectangle rendering is not implemented.
- Vertical/diagonal scroll commands (0x29/0x2A) are not wrapped — they can be issued manually via a direct `twi_write()` if needed.
- The optional `SSD1306_PIN_RST` requires a module that exposes the RST line; 4-pin boards cannot be hardware-reset.

## Changelog and license
See [CHANGELOG.md](CHANGELOG.md).  
MIT — see [LICENSE](LICENSE).
