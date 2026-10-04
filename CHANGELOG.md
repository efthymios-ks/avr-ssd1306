# Changelog

## v2.0.0 — 2026-10-04

Complete rewrite.  
The whole public API has been renamed and the chip layer has been split from the shared drawing core (`glcd.c`, `glcd.h`, also used by `avr-ks0108` and `avr-pcd8544`) and the shared TWI master (`twi.c`, `twi.h`, also used by `avr-ds3232`).  
Portfolio project, no backward-compatibility shims.

### Renames

| v1 | v2 |
|---|---|
| `GLCD_Setup()` | `ssd1306_init()` |
| `GLCD_Render()` | `glcd_render()` (returns `ssd1306_status`) |
| `GLCD_Reset()` | internal; triggered by `ssd1306_init()` when `SSD1306_PIN_RST` is defined |
| `GLCD_SendCommand()` / `GLCD_SendData()` | internal; use the typed `ssd1306_*` wrappers |
| `GLCD_SetContrast()` | `ssd1306_set_contrast(contrast)` |
| `GLCD_SetDisplay(on)` | folded into init; use `ssd1306_set_contrast(0)` to dim |
| `GLCD_ScrollLeft(start, end)` | `ssd1306_scroll_left(start_page, end_page, rate_code)` |
| `GLCD_ScrollRight(start, end)` | `ssd1306_scroll_right(...)` |
| `GLCD_ScrollDiagonalLeft/Right()` | removed; raw command available via `twi_write()` |
| `GLCD_ScrollStop()` | `ssd1306_scroll_stop()` |
| `GLCD_InvertScreen()` | `glcd_set_inverted(bool)` / `glcd_is_inverted()` |
| `GLCD_InvertRect()` | `glcd_invert_rect(x, y, w, h)` |
| `GLCD_Clear()` / `ClearLine()` / `FillScreen()` | `glcd_clear()` / `glcd_clear_line()` / `glcd_fill_screen()` |
| `GLCD_GotoXY()` / `GotoLine()` / `GetX/Y/Line()` | `glcd_goto()` / `goto_line()` / `get_x/y/line()` |
| `GLCD_SetPixel()` / `SetPixels()` | `glcd_set_pixel()` / `glcd_fill_rect()` |
| `GLCD_Draw*()` family | `glcd_draw_line/rect/round_rect/triangle/circle/bitmap()` |
| `GLCD_Fill*()` family | `glcd_fill_rect/round_rect/triangle/circle()` |
| `GLCD_SetFont(name, w, h, mode)` | `glcd_set_font(&font_tahoma_11x13, GLCD_OVERWRITE)` |
| `GLCD_GetWidthChar/String/String_P()` | `glcd_get_char_width/get_string_width/get_string_width_p()` |
| `GLCD_PrintChar/String/String_P/Integer/Double()` | `glcd_print_char/string/string_p/int/float()` |
| `GLCD_White/Black/Overwrite/Merge` | `GLCD_WHITE/BLACK/OVERWRITE/MERGE` |
| `__GLCD_I2C_Address` | `SSD1306_I2C_ADDRESS` |
| `__GLCD_Screen_Width/Height` | `SSD1306_WIDTH` / `SSD1306_HEIGHT` |
| `GLCD_RST` | `SSD1306_PIN_RST` |
| `Font_t Tahoma11x13` et al as `uint8_t[]` | `font_tahoma_11x13` as `const glcd_font` with PROGMEM data |

### New in Rev 1.5

- `ssd1306_set_fade(enable, blink, interval_frames)` — command 0x23.
- `ssd1306_set_zoom(enable)` — command 0xD6.

### Fixes — SSD1306 chip layer

1. **Build error.**  
   `#ifdef defined(GLCD_RST)` and `#if define(GLCD_RST)` are invalid preprocessor syntax (confusion of `#ifdef X` with `#if defined(X)`).  
   The v1 library did not compile.  
   v2 uses `#if defined(SSD1306_PIN_RST)` consistently.
2. **Link error.**  
   `GLCD_Reset` was declared in the header but defined only when `GLCD_RST` was configured.  
   Calling it with the pin undefined caused a link error.  
   v2 makes the reset logic entirely conditional and does not expose it as a public symbol.
3. **Undefined behaviour.**  
   `GLCD_PrintDouble` called `pow()` without `#include <math.h>` — undefined behaviour that often linked to a wrong implicit `int pow(int, int)`.  
   v2's shared `glcd_print_float()` uses integer scaling with no libm dependency.
4. **Silently swallowed I2C errors.**  
   The v1 `GLCD_Send` had the same break-swallows-error and NACK-accepted bugs as the v1 TWI library (plan §8.1 bugs X3/X4):  
   a NACK during data transfer was logged but the function still returned success.  
   v2 routes everything through `twi_write()` / the low-level TWI primitives,  
   which propagate the first failure as a `twi_status`.
5. **Unbounded `GLCD_SendData`.**  
   The v1 call accepted any `(x, y)` without bounds-checking the framebuffer index.  
   v2 writes through the shared glcd core, which bounds every write.
6. All GLCD core bugs enumerated in the `avr-ks0108` v2.0.0 changelog (§8.8 of the plan) are already fixed in the shared `glcd.c`.

### Performance

- `glcd_render()` ships the whole 1024-byte framebuffer in a single I2C transaction (1 START + SLA+W + control byte + 1024 data bytes).  
  v1 split it into 64 × 16-byte transactions;  
  at 400 kHz that's a ~37% reduction in blit time.
- `ssd1306_init()` batches all 25 init commands into one transaction via a PROGMEM-staged table.  
  v1 issued 25 separate SLA+W/control/byte sequences.
- The chip layer sits on top of `twi_write()` / `twi_write_byte()` instead of hand-rolling its own TWI sequencing,  
  so a future SPI port or DMA path only needs a different transport.

### Project changes

- Repo renamed `AVR-SSD1306` → `avr-ssd1306`.
- Restructured to `src/ examples/ tests/ sim/ docs/ scripts/`.
- Added `Build.ps1`, `Simulate.ps1`, `scripts/Common.psm1` for Windows + Linux build/test automation;  
  prerequisites auto-install into a per-user cache.
- Added host-side Unity tests under `tests/` with the TWI stub, fake AVR registers, and a bus-op capture seam (`src/ssd1306_internal.h`).
- Added GitHub Actions CI running the matrix build + tests on Ubuntu.
- Fonts (`font_5x8`, `font_tahoma_11x13`, `font_tekton_pro_ext_27x28`) are repackaged into `glcd_font` structs with PROGMEM data;  
  glyph bytes are byte-identical to the original mikroC exports.
- Datasheet moved to `docs/datasheets/ssd1306.pdf`; demo screenshots to `docs/images/demonstration_{1,2}.png`.
- Shared files (`io_macros.h`, `twi.*`, `glcd.*`, fonts, unity, fake_avr, scripts, workflows) are byte-identical copies of the versions in `avr-io-macros`, `avr-twi`, `avr-ks0108`;  
  `Build.ps1 -CheckSync` verifies.

## v1 — initial release

Original Arduino-style driver (`GLCD_Setup`, `GLCD_PrintChar`, `Tahoma11x13`, ...).  
Did not build due to `#ifdef defined(...)` typos.
