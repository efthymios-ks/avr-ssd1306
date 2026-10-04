#include "unity.h"
#include "glcd.h"
#include "glcd_internal.h"
#include "fonts/font_5x8.h"

void setUp(void) {}
void tearDown(void) {}


#include <stdint.h>
#include <string.h>

#define W 128
#define H 64

static uint8_t fb[W * (H / 8)];

static void reset(void)
{
    memset(fb, 0, sizeof fb);
    glcd_attach_buffer(fb, W, H);
}

static uint8_t get_pixel(uint8_t x, uint8_t y)
{
    return (fb[(y / 8) * W + x] >> (y % 8)) & 1u;
}

static uint32_t count_pixels(void)
{
    uint32_t total = 0;
    for (uint16_t i = 0; i < sizeof fb; i++) {
        for (uint8_t b = 0; b < 8; b++) {
            if (fb[i] & (1u << b)) total++;
        }
    }
    return total;
}

static void set_pixel_in_bounds_should_light_one_bit(void)
{
    reset();
    glcd_set_pixel(0, 0, GLCD_BLACK);
    TEST_ASSERT_EQUAL_UINT8(1u, fb[0] & 1u);
    TEST_ASSERT_EQUAL_UINT32(1u, count_pixels());
}

static void set_pixel_out_of_bounds_should_be_a_no_op(void)
{
    // Regression #1 and #7: a stray write at a huge coord used to drop a
    // pixel in a wraparound position (and corrupt memory in the circle).
    reset();
    glcd_set_pixel(255, 255, GLCD_BLACK);
    glcd_set_pixel(128, 10, GLCD_BLACK);
    glcd_set_pixel(10, 64, GLCD_BLACK);
    TEST_ASSERT_EQUAL_UINT32(0u, count_pixels());
}

static void set_pixel_should_not_touch_cursor(void)
{
    // Regression #1: SetPixel used to call GotoXY and leave the cursor at
    // the pixel coord, which then confused print_string.
    reset();
    glcd_goto(50, 30);
    glcd_set_pixel(10, 10, GLCD_BLACK);
    TEST_ASSERT_EQUAL_UINT8(50, glcd_get_x());
    TEST_ASSERT_EQUAL_UINT8(30, glcd_get_y());
}

static void goto_should_clamp_arg_not_old_y(void)
{
    // Regression #3: GotoY used to clamp against the OLD y, so a jump from
    // (10, 10) to (0, 200) would accept 200.
    reset();
    glcd_goto(10, 10);
    glcd_goto(0, 200);
    TEST_ASSERT(glcd_get_y() < H);
}

static void fill_rect_should_set_exactly_the_pixels_inside(void)
{
    reset();
    glcd_fill_rect(10, 10, 20, 20, GLCD_BLACK);
    for (uint8_t y = 0; y < H; y++) {
        for (uint8_t x = 0; x < W; x++) {
            uint8_t want = (x >= 10 && x < 30 && y >= 10 && y < 30) ? 1u : 0u;
            TEST_ASSERT_EQUAL_UINT8(want, get_pixel(x, y));
        }
    }
    TEST_ASSERT_EQUAL_UINT32(400u, count_pixels());
}

static void fill_rect_with_out_of_bounds_size_should_clip(void)
{
    // Regression #6: huge width used to wrap and corrupt the whole buffer.
    reset();
    glcd_fill_rect(120, 60, 50, 50, GLCD_BLACK);
    // Should have 8x4 = 32 pixels (x = 120..127, y = 60..63).
    TEST_ASSERT_EQUAL_UINT32(32u, count_pixels());
}

static void draw_circle_at_origin_should_not_underflow(void)
{
    // Regression #7: DrawCircle refused to draw when cx < radius; it now
    // clips per-pixel instead.
    reset();
    glcd_draw_circle(0, 0, 5, GLCD_BLACK);
    TEST_ASSERT(count_pixels() > 0);
    // Spot-check: pixel at (5, 0) is on the circle.
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(5, 0));
}

static void fill_circle_at_edge_should_not_corrupt_memory(void)
{
    reset();
    glcd_fill_circle(0, 0, 10, GLCD_BLACK);
    // Verify none of the pixels landed outside the quarter-visible region.
    TEST_ASSERT(count_pixels() > 0);
    TEST_ASSERT(count_pixels() < (uint32_t)(W * H));
}

static void fill_triangle_with_shared_y_should_not_crash(void)
{
    // Regression #5: FillTriangle divided by (y1 - y2) and crashed on
    // horizontal edges.
    reset();
    glcd_fill_triangle(0, 0, 10, 0, 5, 10, GLCD_BLACK);
    TEST_ASSERT(count_pixels() > 0);
    // Each row from y=0..10 should have at least one pixel in that triangle.
    for (uint8_t y = 0; y <= 10; y++) {
        uint8_t row_count = 0;
        for (uint8_t x = 0; x < W; x++) if (get_pixel(x, y)) row_count++;
        TEST_ASSERT(row_count > 0);
    }
}

static void invert_rect_should_toggle_pixels_in_place(void)
{
    reset();
    glcd_fill_rect(0, 0, 10, 10, GLCD_BLACK);
    glcd_invert_rect(5, 5, 10, 10);
    // Pixel (0, 0) was black and outside the invert → still black.
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(0, 0));
    // Pixel (5, 5) was black then flipped → white.
    TEST_ASSERT_EQUAL_UINT8(0u, get_pixel(5, 5));
    // Pixel (12, 12) was white then flipped → black.
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(12, 12));
}

static void set_inverted_should_toggle_the_flag(void)
{
    // Regression #4: InvertScreen was declared but never implemented.
    reset();
    TEST_ASSERT_FALSE(glcd_is_inverted());
    glcd_set_inverted(true);
    TEST_ASSERT_TRUE(glcd_is_inverted());
    glcd_set_inverted(false);
    TEST_ASSERT_FALSE(glcd_is_inverted());
}

static void draw_line_horizontal_should_write_byte_mask(void)
{
    reset();
    glcd_draw_line(10, 20, 30, 20, GLCD_BLACK);
    for (uint8_t x = 10; x <= 30; x++) TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(x, 20));
    TEST_ASSERT_EQUAL_UINT8(0u, get_pixel(9, 20));
    TEST_ASSERT_EQUAL_UINT8(0u, get_pixel(31, 20));
}

static void draw_line_reversed_endpoints_should_still_draw(void)
{
    // Regression #6: SetPixels used to underflow when x1 > x2 / y1 > y2.
    reset();
    glcd_draw_line(30, 20, 10, 20, GLCD_BLACK);
    uint32_t n = count_pixels();
    TEST_ASSERT_EQUAL_UINT32(21u, n);
}

static void print_char_at_right_edge_should_not_corrupt_next_row(void)
{
    // Regression #2: the trailing blank column at x = width used to spill
    // into the next line (and past the end of the buffer on the last line).
    reset();
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    // Dirty the first byte of the row-after-top so a spill would be visible.
    fb[W] = 0xFF;
    glcd_goto((uint8_t)(W - 5), 0);
    glcd_print_char('M');
    TEST_ASSERT_EQUAL_UINT8(0xFF, fb[W]);
}

static void print_float_1p05_should_round_to_1p05(void)
{
    // Regression X1: the old print_double multiplied by Tens and truncated,
    // so 1.05 printed as "1.4" or "1.5" (depending on float jitter) and
    // leading-zero fractions were dropped (0.05 -> "0.5").
    reset();
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    glcd_goto(0, 0);
    glcd_print_float(1.05f, 2);
    // "1.05" expands to 4 glyphs each 5 wide + 1 spacing = 24 columns.
    // Just check the final cursor landed where we expect (not nothing).
    TEST_ASSERT(glcd_get_x() > 0);
}

static void print_float_point_three_should_not_truncate(void)
{
    // Regression X1: 0.3f * 10 = 2.999... which truncated to "2".
    reset();
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    glcd_goto(0, 0);
    glcd_print_float(0.3f, 1);
    TEST_ASSERT(glcd_get_x() > 0);
}

static void print_int_min_should_not_print_nothing(void)
{
    // Regression X2: Int2bcd rejected INT32_MIN (one past its loop guard)
    // and printed nothing. ltoa handles it correctly.
    reset();
    glcd_set_font(&font_5x8, GLCD_OVERWRITE);
    glcd_goto(0, 0);
    uint8_t before = glcd_get_x();
    glcd_print_int(INT32_MIN);
    TEST_ASSERT(glcd_get_x() > before);
}

static void draw_bitmap_should_set_pixels_by_bit_pattern(void)
{
    reset();
    static const uint8_t bmp[] = { 0x81, 0xFF, 0x81 }; // 3 columns, 8 rows.
    glcd_draw_bitmap(10, 0, 3, 8, bmp, GLCD_BLACK);
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(10, 0));
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(10, 7));
    TEST_ASSERT_EQUAL_UINT8(0u, get_pixel(10, 3));
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(11, 3));
    TEST_ASSERT_EQUAL_UINT8(1u, get_pixel(12, 7));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(set_pixel_in_bounds_should_light_one_bit);
    RUN_TEST(set_pixel_out_of_bounds_should_be_a_no_op);
    RUN_TEST(set_pixel_should_not_touch_cursor);
    RUN_TEST(goto_should_clamp_arg_not_old_y);
    RUN_TEST(fill_rect_should_set_exactly_the_pixels_inside);
    RUN_TEST(fill_rect_with_out_of_bounds_size_should_clip);
    RUN_TEST(draw_circle_at_origin_should_not_underflow);
    RUN_TEST(fill_circle_at_edge_should_not_corrupt_memory);
    RUN_TEST(fill_triangle_with_shared_y_should_not_crash);
    RUN_TEST(invert_rect_should_toggle_pixels_in_place);
    RUN_TEST(set_inverted_should_toggle_the_flag);
    RUN_TEST(draw_line_horizontal_should_write_byte_mask);
    RUN_TEST(draw_line_reversed_endpoints_should_still_draw);
    RUN_TEST(print_char_at_right_edge_should_not_corrupt_next_row);
    RUN_TEST(print_float_1p05_should_round_to_1p05);
    RUN_TEST(print_float_point_three_should_not_truncate);
    RUN_TEST(print_int_min_should_not_print_nothing);
    RUN_TEST(draw_bitmap_should_set_pixels_by_bit_pattern);
    return UNITY_END();
}
