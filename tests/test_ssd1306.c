// Host-side unit tests for the ssd1306 chip layer. Uses the scripted TWI stub
// from fake_avr (same pattern as tests/test_twi.c): the stub returns a
// pre-defined sequence of status codes and records every TWDR write along
// with START/STOP transitions so we can replay the exact bus traffic.

#ifndef F_CPU
#define F_CPU 8000000UL
#endif

#include "unity.h"
#include "avr/io.h"
#include "twi.h"
#include "twi_internal.h"
#include "ssd1306.h"
#include "ssd1306_internal.h"
#include "glcd.h"

void setUp(void) {}
void tearDown(void) {}


#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <avr/pgmspace.h>

#define SCRIPT_MAX  4096
#define LOG_MAX     4096

// Scripted status codes consumed in order.
static uint8_t script[SCRIPT_MAX];
static uint16_t script_length;
static uint16_t script_index;

// Captured TWI traffic. For each twi_write_byte we record the TWDR byte that
// twi.c had just placed on the bus. For every twi_start / twi_stop (detected
// via TWCR), we record a START or STOP marker byte in a parallel event log.
typedef enum { EV_DATA = 0, EV_START = 1, EV_STOP = 2 } log_event_kind;
static log_event_kind log_kind[LOG_MAX];
static uint8_t        log_byte[LOG_MAX];
static uint16_t       log_count;

// Previous TWCR seen by the stub; used to detect START edges.
static uint8_t prev_twcr;

static void log_push(log_event_kind kind, uint8_t byte)
{
    if (log_count < LOG_MAX) {
        log_kind[log_count] = kind;
        log_byte[log_count] = byte;
        log_count++;
    }
}

static uint8_t stub_wait_for_twint(void)
{
    // The TWCR seen here already includes the strobe (TWINT|TWEN|...). If
    // TWSTA is high we just processed a START condition.
    if ((TWCR & _BV(TWSTA)) != 0u && (prev_twcr & _BV(TWSTA)) == 0u) {
        log_push(EV_START, 0u);
    }
    prev_twcr = TWCR;

    // If we're sending data (TWSTA/TWSTO both clear), record the TWDR byte.
    if ((TWCR & (_BV(TWSTA) | _BV(TWSTO))) == 0u) {
        log_push(EV_DATA, TWDR);
    }

    if (script_index >= script_length) {
        return TWI_STATUS_TIMEOUT_SENTINEL;
    }
    uint8_t status = script[script_index++];
    TWSR = status;
    return status;
}

static void script_reset(void)
{
    memset(script, 0, sizeof script);
    script_length = 0;
    script_index = 0;
}

static void log_reset(void)
{
    memset(log_kind, 0, sizeof log_kind);
    memset(log_byte, 0, sizeof log_byte);
    log_count = 0;
}

// Push status codes for one complete twi_write(reg_addr, data[len]) sequence:
// start + sla+w ack + reg ack + data_length * ack.
static void script_push_twi_write(uint16_t data_length)
{
    script[script_length++] = 0x08u;              // start
    script[script_length++] = 0x18u;              // sla+w ack
    script[script_length++] = 0x28u;              // reg (control) ack
    for (uint16_t i = 0; i < data_length; i++) {
        script[script_length++] = 0x28u;          // data ack
    }
}

// Push status codes for the ssd1306 render path: one START + one SLA+W + one
// control byte + full framebuffer ACKs. All streamed in a single TWI
// transaction via twi_start/twi_write_byte/twi_stop.
static void script_push_render_stream(uint16_t fb_size)
{
    script[script_length++] = 0x08u;              // start
    script[script_length++] = 0x18u;              // sla+w ack
    script[script_length++] = 0x28u;              // control byte ack
    for (uint16_t i = 0; i < fb_size; i++) {
        script[script_length++] = 0x28u;          // data ack
    }
}

static void setup(void)
{
    fake_io_reset();
    script_reset();
    log_reset();
    prev_twcr = 0;
    twi_set_wait_function(stub_wait_for_twint);
}

// Count how many START conditions appear in the captured log.
static uint16_t count_starts(void)
{
    uint16_t n = 0;
    for (uint16_t i = 0; i < log_count; i++) {
        if (log_kind[i] == EV_START) n++;
    }
    return n;
}

// Count how many DATA bytes appear.
static uint16_t count_data(void)
{
    uint16_t n = 0;
    for (uint16_t i = 0; i < log_count; i++) {
        if (log_kind[i] == EV_DATA) n++;
    }
    return n;
}

// Return a pointer to the Nth captured data byte (0-indexed), skipping START
// markers. Returns 0xFF if n is out of range.
static uint8_t data_at(uint16_t n)
{
    uint16_t seen = 0;
    for (uint16_t i = 0; i < log_count; i++) {
        if (log_kind[i] == EV_DATA) {
            if (seen == n) return log_byte[i];
            seen++;
        }
    }
    return 0xFFu;
}

static void init_sends_the_expected_command_list(void)
{
    setup();
    // ssd1306_init issues one TWI transaction with the whole init table:
    // SLA+W, control (0x00), then N command bytes.
    script_push_twi_write((uint16_t)ssd1306_init_cmds_length);
    ssd1306_status rc = ssd1306_init();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    // Expect SLA+W (0x3C << 1 = 0x78), control 0x00, then every PROGMEM byte.
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1));
    for (uint8_t i = 0; i < ssd1306_init_cmds_length; i++) {
        uint8_t expected = pgm_read_byte(&ssd1306_init_cmds[i]);
        TEST_ASSERT_EQUAL_UINT8(expected, data_at((uint16_t)(2u + i)));
    }
    // Exactly 1 START condition for the whole init.
    TEST_ASSERT_EQUAL_UINT16(1u, count_starts());
}

static void set_contrast_sends_0x00_0x81_value(void)
{
    setup();
    script_push_twi_write(2u); // control + opcode + value
    ssd1306_status rc = ssd1306_set_contrast(0x7Fu);
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0)); // SLA+W
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1)); // control byte
    TEST_ASSERT_EQUAL_UINT8(0x81u, data_at(2)); // opcode
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, data_at(3)); // value
}

static void scroll_left_sends_the_seven_byte_sequence(void)
{
    setup();
    // Payload: control + 8 command bytes (opcode + 6 params + activate).
    script_push_twi_write(8u);
    ssd1306_status rc = ssd1306_scroll_left(0u, 7u, 7u);
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    // Opcode 0x27 (left), then dummy, start_page, rate, end_page, dummies,
    // 0x2F activate.
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1));
    TEST_ASSERT_EQUAL_UINT8(0x27u, data_at(2));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(3));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(4)); // start_page
    TEST_ASSERT_EQUAL_UINT8(0x07u, data_at(5)); // rate
    TEST_ASSERT_EQUAL_UINT8(0x07u, data_at(6)); // end_page
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(7));
    TEST_ASSERT_EQUAL_UINT8(0xFFu, data_at(8));
    TEST_ASSERT_EQUAL_UINT8(0x2Fu, data_at(9)); // activate
}

static void scroll_stop_sends_0x2E(void)
{
    setup();
    script_push_twi_write(1u);
    ssd1306_status rc = ssd1306_scroll_stop();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1));
    TEST_ASSERT_EQUAL_UINT8(0x2Eu, data_at(2));
}

static void set_fade_enable_no_blink_sends_0x23_0x28(void)
{
    setup();
    script_push_twi_write(2u);
    ssd1306_status rc = ssd1306_set_fade(true, false, 8u);
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1));
    TEST_ASSERT_EQUAL_UINT8(0x23u, data_at(2));
    // bit5=1 (enable), bit4=0 (no blink), interval=8 → 0x20 | 0x08 = 0x28.
    TEST_ASSERT_EQUAL_UINT8(0x28u, data_at(3));
}

static void set_zoom_enable_sends_0xD6_0x01(void)
{
    setup();
    script_push_twi_write(2u);
    ssd1306_status rc = ssd1306_set_zoom(true);
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);
    TEST_ASSERT_EQUAL_UINT8(0x78u, data_at(0));
    TEST_ASSERT_EQUAL_UINT8(0x00u, data_at(1));
    TEST_ASSERT_EQUAL_UINT8(0xD6u, data_at(2));
    TEST_ASSERT_EQUAL_UINT8(0x01u, data_at(3));
}

static void render_streams_the_whole_framebuffer_in_one_transaction(void)
{
    setup();
    // ssd1306_init runs first (one TWI transaction with the whole init list).
    script_push_twi_write((uint16_t)ssd1306_init_cmds_length);
    ssd1306_status rc = ssd1306_init();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    // Reset the log so we only count render traffic.
    log_reset();
    prev_twcr = 0;

    // glcd_render sends:
    //   (1) a command transaction with 6 setup bytes (col range + page range)
    //   (2) one data transaction streaming SSD1306_WIDTH * SSD1306_HEIGHT / 8
    //       framebuffer bytes.
    script_push_twi_write(6u);
    script_push_render_stream((uint16_t)(SSD1306_WIDTH * (SSD1306_HEIGHT / 8u)));

    rc = glcd_render();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    // Exactly 2 STARTs: one for the setup command block, one for the data.
    TEST_ASSERT_EQUAL_UINT16(2u, count_starts());

    // Data bytes: setup transaction has SLA+W + control + 6 cmd bytes = 8
    // bytes. Render transaction has SLA+W + control + FB_SIZE bytes.
    uint16_t fb = (uint16_t)(SSD1306_WIDTH * (SSD1306_HEIGHT / 8u));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(8u + 2u + fb), count_data());
}

static void render_of_black_screen_streams_all_0xFF(void)
{
    setup();
    // Init.
    script_push_twi_write((uint16_t)ssd1306_init_cmds_length);
    ssd1306_status rc = ssd1306_init();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    glcd_fill_screen(GLCD_BLACK);

    log_reset();
    prev_twcr = 0;

    // Setup transaction + render stream.
    script_push_twi_write(6u);
    uint16_t fb = (uint16_t)(SSD1306_WIDTH * (SSD1306_HEIGHT / 8u));
    script_push_render_stream(fb);

    rc = glcd_render();
    TEST_ASSERT_EQUAL_INT(SSD1306_OK, rc);

    // Find the start of the data payload. Layout:
    //   [SLA+W][ctrl=0x00][col_opcode][col_start][col_end][page_opcode][page_start][page_end]
    //   [SLA+W][ctrl=0x40][fb[0]][fb[1]]...[fb[N-1]]
    // Skip past the 8 setup bytes and the SLA+W + control = 2 header bytes of
    // the render stream.
    for (uint16_t i = 0; i < fb; i++) {
        TEST_ASSERT_EQUAL_UINT8(0xFFu, data_at((uint16_t)(8u + 2u + i)));
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(init_sends_the_expected_command_list);
    RUN_TEST(set_contrast_sends_0x00_0x81_value);
    RUN_TEST(scroll_left_sends_the_seven_byte_sequence);
    RUN_TEST(scroll_stop_sends_0x2E);
    RUN_TEST(set_fade_enable_no_blink_sends_0x23_0x28);
    RUN_TEST(set_zoom_enable_sends_0xD6_0x01);
    RUN_TEST(render_streams_the_whole_framebuffer_in_one_transaction);
    RUN_TEST(render_of_black_screen_streams_all_0xFF);
    return UNITY_END();
}
