#include "ssd1306.h"
#include "ssd1306_internal.h"
#include "ssd1306_config.h"
#include "glcd.h"
#include "twi.h"

#include <avr/io.h>
#include <avr/pgmspace.h>
#include <util/delay.h>
#include <stdint.h>
#include <stdbool.h>

#if defined(SSD1306_PIN_RST)
#include "io_macros.h"
#endif

// Control bytes per the SSD1306 datasheet (section 8.1.5.1). Co = 0 and the
// D/C# bit selects whether the following bytes are commands or framebuffer
// data. Co = 0 means "every byte after this control byte is of the same type"
// which lets us stream the whole command list or the whole framebuffer in a
// single TWI transaction.
#define SSD1306_CONTROL_COMMAND 0x00u
#define SSD1306_CONTROL_DATA    0x40u

// Scrolling command opcodes.
#define SSD1306_CMD_SCROLL_RIGHT        0x26u
#define SSD1306_CMD_SCROLL_LEFT         0x27u
#define SSD1306_CMD_SCROLL_DEACTIVATE   0x2Eu

// Rev 1.5 feature opcodes.
#define SSD1306_CMD_FADE                0x23u
#define SSD1306_CMD_ZOOM                0xD6u

// Addressing opcodes used by the render path.
#define SSD1306_CMD_SET_COLUMN_ADDRESS  0x21u
#define SSD1306_CMD_SET_PAGE_ADDRESS    0x22u

// Contrast opcode.
#define SSD1306_CMD_CONTRAST            0x81u

// Display on / off / normal / inverse.
#define SSD1306_CMD_DISPLAY_NORMAL      0xA6u
#define SSD1306_CMD_DISPLAY_INVERSE     0xA7u

#define SSD1306_PAGES   (SSD1306_HEIGHT / 8u)
#define SSD1306_FB_SIZE (SSD1306_WIDTH * SSD1306_PAGES)

// Framebuffer. 128*64/8 = 1024 bytes for the common panel; 512 for the 32-row
// variant. Lives in BSS so it is zero-initialised at startup.
static uint8_t g_fb[SSD1306_FB_SIZE];

// PROGMEM init command table. 25 bytes. Exposed via ssd1306_internal.h so the
// unit test can compare captured TWI traffic against this exact sequence.
const uint8_t ssd1306_init_cmds[] PROGMEM = {
    0xAE,                               // Display off.
    0xD5, 0x80,                         // Clock divide ratio / oscillator freq (default).
    0xA8, (uint8_t)(SSD1306_HEIGHT - 1u), // Multiplex ratio = height - 1.
    0xD3, 0x00,                         // Display offset = 0.
    0x40,                               // Display start line = 0.
    0x8D, 0x14,                         // Charge pump enable.
    0x20, 0x00,                         // Memory addressing mode = horizontal.
    0xA1,                               // Segment remap: column 127 -> SEG0.
    0xC8,                               // COM output scan direction = remapped (top-to-bottom flip).
    0xDA,
#if SSD1306_HEIGHT == 64u
    0x12,                               // COM pins: alternative, no left/right remap (64-row panel).
#else
    0x02,                               // COM pins: sequential (32-row panel).
#endif
    0x81, 0x7F,                         // Contrast = 0x7F.
    0xD9, 0xF1,                         // Pre-charge period.
    0xDB, 0x40,                         // VCOMH deselect level.
    0xA4,                               // Resume display from RAM.
    0xA6,                               // Normal (non-inverted) display.
    0xAF                                // Display on.
};
const uint8_t ssd1306_init_cmds_length = (uint8_t)(sizeof ssd1306_init_cmds);

// Buffer large enough to stage the init command list in RAM. twi_write takes a
// RAM pointer, so we copy the PROGMEM table in one shot and ship it as a
// single I2C transaction (bug fix: the v1 library sent 25 separate ones).
static uint8_t cmd_stage[32];

// Convenience wrapper: send a single-byte command via one TWI transaction.
static ssd1306_status send_command(uint8_t cmd)
{
    twi_status rc = twi_write(SSD1306_I2C_ADDRESS, SSD1306_CONTROL_COMMAND, &cmd, 1u);
    return (rc == TWI_OK) ? SSD1306_OK : SSD1306_ERROR_I2C;
}

// Convenience wrapper: send a command byte followed by its payload.
static ssd1306_status send_command_sequence(const uint8_t *bytes, uint8_t length)
{
    twi_status rc = twi_write(SSD1306_I2C_ADDRESS, SSD1306_CONTROL_COMMAND, bytes, length);
    return (rc == TWI_OK) ? SSD1306_OK : SSD1306_ERROR_I2C;
}

ssd1306_status ssd1306_init(void)
{
    // Bring up TWI unconditionally. twi_init() is idempotent — it just sets
    // the prescaler, TWBR and TWEN. If the application has already called it
    // the second call is harmless.
    twi_init();

#if defined(SSD1306_PIN_RST)
    IO_MODE(SSD1306_PIN_RST, IO_OUTPUT);
    IO_WRITE(SSD1306_PIN_RST, IO_HIGH);
    _delay_ms(1);
    IO_WRITE(SSD1306_PIN_RST, IO_LOW);
    _delay_ms(10);
    IO_WRITE(SSD1306_PIN_RST, IO_HIGH);
#endif

    // Stage the init table in RAM and ship it in one transaction (performance
    // fix: v1 sent 25 separate SLA+W/control/byte sequences).
    for (uint8_t i = 0; i < ssd1306_init_cmds_length; i++) {
        cmd_stage[i] = pgm_read_byte(&ssd1306_init_cmds[i]);
    }
    ssd1306_status rc = send_command_sequence(cmd_stage, ssd1306_init_cmds_length);
    if (rc != SSD1306_OK) {
        return rc;
    }

    glcd_attach_buffer(g_fb, SSD1306_WIDTH, SSD1306_HEIGHT);
    return SSD1306_OK;
}

// Low-level send helper: open a transaction, push SLA+W + control byte, then
// hand control back to the caller to stream bytes. Used by the render path to
// ship the whole framebuffer in a single I2C transaction without relying on
// twi_write (whose length is a uint8_t and whose data pointer is RAM-only).
static twi_status open_stream(uint8_t control_byte)
{
    twi_status rc = twi_start();
    if (rc != TWI_OK) {
        twi_stop();
        return rc;
    }
    rc = twi_write_byte((uint8_t)(SSD1306_I2C_ADDRESS << 1));
    if (rc != TWI_OK) {
        twi_stop();
        return rc;
    }
    rc = twi_write_byte(control_byte);
    if (rc != TWI_OK) {
        twi_stop();
        return rc;
    }
    return TWI_OK;
}

ssd1306_status glcd_render(void)
{
    uint8_t saved_x = glcd_get_x();
    uint8_t saved_y = glcd_get_y();
    bool invert = glcd_is_inverted();

    // Program the window: full columns, full pages. In horizontal addressing
    // mode the controller auto-increments column then page, so after this
    // single setup we can stream the whole framebuffer.
    uint8_t setup[] = {
        SSD1306_CMD_SET_COLUMN_ADDRESS, 0x00u, (uint8_t)(SSD1306_WIDTH - 1u),
        SSD1306_CMD_SET_PAGE_ADDRESS,   0x00u, (uint8_t)(SSD1306_PAGES - 1u),
    };
    ssd1306_status rc = send_command_sequence(setup, (uint8_t)sizeof setup);
    if (rc != SSD1306_OK) {
        return rc;
    }

    // Stream the whole framebuffer in ONE I2C transaction. The 16-byte split
    // in the v1 library was an Arduino Wire quirk, not an SSD1306 limitation.
    // At 400 kHz the full 1024-byte blit now takes ~26 ms vs ~41 ms for the
    // fragmented version (one START/STOP instead of 64).
    //
    // twi_write would be tidier but caps the data length at 255 bytes, and
    // 1024 > 255, so we drive twi_start/twi_write_byte/twi_stop directly.
    //
    // When inverted mode is active we XOR each byte on the fly; the panel's
    // own 0xA7 command would also do this, but doing it in software keeps
    // the semantics consistent with the glcd core.
    twi_status trc = open_stream(SSD1306_CONTROL_DATA);
    if (trc != TWI_OK) {
        return SSD1306_ERROR_I2C;
    }
    for (uint16_t i = 0; i < SSD1306_FB_SIZE; i++) {
        uint8_t byte = g_fb[i];
        if (invert) byte = (uint8_t)~byte;
        trc = twi_write_byte(byte);
        if (trc != TWI_OK) {
            twi_stop();
            return SSD1306_ERROR_I2C;
        }
    }
    twi_stop();

    glcd_goto(saved_x, saved_y);
    return SSD1306_OK;
}

ssd1306_status ssd1306_set_contrast(uint8_t contrast)
{
    uint8_t bytes[] = { SSD1306_CMD_CONTRAST, contrast };
    return send_command_sequence(bytes, (uint8_t)sizeof bytes);
}

// Horizontal scroll (left or right) over a page range. Datasheet section
// 10.1.1: 7-byte command sequence. rate_code is a 3-bit frame-interval
// selector; the top bits of that byte are reserved as 0.
static ssd1306_status scroll_horizontal(uint8_t opcode, uint8_t start_page, uint8_t end_page, uint8_t rate_code)
{
    uint8_t bytes[] = {
        opcode,
        0x00u,                             // Dummy byte A.
        (uint8_t)(start_page & 0x07u),     // Start page.
        (uint8_t)(rate_code & 0x07u),      // Frame interval.
        (uint8_t)(end_page & 0x07u),       // End page.
        0x00u,                             // Dummy byte B.
        0xFFu,                             // Dummy byte C.
        0x2Fu,                             // Activate scroll.
    };
    return send_command_sequence(bytes, (uint8_t)sizeof bytes);
}

ssd1306_status ssd1306_scroll_left(uint8_t start_page, uint8_t end_page, uint8_t rate_code)
{
    return scroll_horizontal(SSD1306_CMD_SCROLL_LEFT, start_page, end_page, rate_code);
}

ssd1306_status ssd1306_scroll_right(uint8_t start_page, uint8_t end_page, uint8_t rate_code)
{
    return scroll_horizontal(SSD1306_CMD_SCROLL_RIGHT, start_page, end_page, rate_code);
}

ssd1306_status ssd1306_scroll_stop(void)
{
    return send_command(SSD1306_CMD_SCROLL_DEACTIVATE);
}

ssd1306_status ssd1306_set_fade(bool enable, bool blink, uint8_t interval_frames)
{
    // Command 0x23 payload: bit 5 = enable, bit 4 = blink mode, bits 3..0 =
    // frame interval. Rev 1.5 only.
    uint8_t data = (uint8_t)(interval_frames & 0x0Fu);
    if (enable) data |= 0x20u;
    if (blink)  data |= 0x30u;
    uint8_t bytes[] = { SSD1306_CMD_FADE, data };
    return send_command_sequence(bytes, (uint8_t)sizeof bytes);
}

ssd1306_status ssd1306_set_zoom(bool enable)
{
    uint8_t bytes[] = { SSD1306_CMD_ZOOM, (uint8_t)(enable ? 0x01u : 0x00u) };
    return send_command_sequence(bytes, (uint8_t)sizeof bytes);
}
