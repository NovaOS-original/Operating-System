#include <stddef.h>
#include <stdint.h>
#include "nova/graphics.h"

_Static_assert(sizeof(void *) == 8, "NOVA framebuffer ABI requires x86_64 pointers");
_Static_assert(offsetof(struct limine_framebuffer, address) == 0,
               "Limine framebuffer address must be the first field");
_Static_assert(offsetof(struct limine_framebuffer, width) == 8,
               "Limine framebuffer width offset mismatch");
_Static_assert(offsetof(struct limine_framebuffer, pitch) == 24,
               "Limine framebuffer pitch offset mismatch");
_Static_assert(offsetof(struct limine_framebuffer, bpp) == 32,
               "Limine framebuffer bpp offset mismatch");

#define NOVA_MAX_COLUMNS 90
#define NOVA_MAX_ROWS 24

static struct limine_framebuffer *g_fb;
static uint32_t g_scale = 2;
static uint32_t g_columns = 70;
static uint32_t g_rows = 20;
static uint32_t g_cursor_x;
static uint32_t g_cursor_y;
static char g_lines[NOVA_MAX_ROWS][NOVA_MAX_COLUMNS + 1];
static const uint32_t COLOR_BG = 0x08111f;
static const uint32_t COLOR_PANEL = 0x101d30;
static const uint32_t COLOR_TEXT = 0xdce8f7;
static const uint32_t COLOR_MUTED = 0x8ca2bf;
static const uint32_t COLOR_ACCENT = 0x44d7b6;

static uint32_t channel(uint32_t value, uint8_t bits, uint8_t shift) {
    if (bits == 0) return 0;
    const uint32_t maximum = bits >= 8 ? 255u : ((1u << bits) - 1u);
    const uint32_t scaled = (value * maximum + 127u) / 255u;
    return (scaled & maximum) << shift;
}

static void pixel(uint64_t x, uint64_t y, uint32_t rgb) {
    if (g_fb == NULL || g_fb->address == NULL || x >= g_fb->width || y >= g_fb->height)
        return;
    const uint32_t bytes = ((uint32_t)g_fb->bpp + 7u) / 8u;
    if (bytes != 3u && bytes != 4u) return;

    const uint32_t value =
        channel((rgb >> 16) & 0xffu, g_fb->red_mask_size, g_fb->red_mask_shift) |
        channel((rgb >> 8) & 0xffu, g_fb->green_mask_size, g_fb->green_mask_shift) |
        channel(rgb & 0xffu, g_fb->blue_mask_size, g_fb->blue_mask_shift);
    volatile uint8_t *address = (volatile uint8_t *)g_fb->address + y * g_fb->pitch + x * bytes;
    address[0] = (uint8_t)(value & 0xffu);
    address[1] = (uint8_t)((value >> 8) & 0xffu);
    address[2] = (uint8_t)((value >> 16) & 0xffu);
    if (bytes == 4u) address[3] = (uint8_t)((value >> 24) & 0xffu);
}

static void rect(uint64_t x, uint64_t y, uint64_t width, uint64_t height, uint32_t color) {
    if (g_fb == NULL) return;
    if (x >= g_fb->width || y >= g_fb->height) return;
    if (width > g_fb->width - x) width = g_fb->width - x;
    if (height > g_fb->height - y) height = g_fb->height - y;
    for (uint64_t row = 0; row < height; ++row)
        for (uint64_t col = 0; col < width; ++col)
            pixel(x + col, y + row, color);
}

/* Compact 5x7 uppercase font, represented as seven 5-bit rows per glyph. */
static const uint8_t font_letters[36][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}
};

static const uint8_t *glyph(char c, uint8_t punctuation[7]) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return font_letters[(unsigned)(c - 'A')];
    if (c >= '0' && c <= '9') return font_letters[26u + (unsigned)(c - '0')];
    for (size_t i = 0; i < 7; ++i) punctuation[i] = 0;
    switch (c) {
        case '-': punctuation[3] = 31; break;
        case '_': punctuation[6] = 31; break;
        case '.': punctuation[6] = 4; break;
        case ':': punctuation[2] = 4; punctuation[5] = 4; break;
        case '!': punctuation[0]=4; punctuation[1]=4; punctuation[2]=4; punctuation[3]=4; punctuation[6]=4; break;
        case '?': punctuation[0]=14; punctuation[1]=17; punctuation[2]=1; punctuation[3]=2; punctuation[4]=4; punctuation[6]=4; break;
        case '/': punctuation[0]=1; punctuation[1]=2; punctuation[2]=2; punctuation[3]=4; punctuation[4]=8; punctuation[5]=8; punctuation[6]=16; break;
        case '\\': punctuation[0]=16; punctuation[1]=8; punctuation[2]=8; punctuation[3]=4; punctuation[4]=2; punctuation[5]=2; punctuation[6]=1; break;
        case '[': punctuation[0]=14; punctuation[1]=8; punctuation[2]=8; punctuation[3]=8; punctuation[4]=8; punctuation[5]=8; punctuation[6]=14; break;
        case ']': punctuation[0]=14; punctuation[1]=2; punctuation[2]=2; punctuation[3]=2; punctuation[4]=2; punctuation[5]=2; punctuation[6]=14; break;
        case '(': punctuation[0]=2; punctuation[1]=4; punctuation[2]=8; punctuation[3]=8; punctuation[4]=8; punctuation[5]=4; punctuation[6]=2; break;
        case ')': punctuation[0]=8; punctuation[1]=4; punctuation[2]=2; punctuation[3]=2; punctuation[4]=2; punctuation[5]=4; punctuation[6]=8; break;
        case '+': punctuation[1]=4; punctuation[2]=4; punctuation[3]=31; punctuation[4]=4; punctuation[5]=4; break;
        case '=': punctuation[2]=31; punctuation[4]=31; break;
        case '#': punctuation[0]=10; punctuation[1]=31; punctuation[2]=10; punctuation[3]=10; punctuation[4]=31; punctuation[5]=10; break;
        case '*': punctuation[1]=21; punctuation[2]=14; punctuation[3]=31; punctuation[4]=14; punctuation[5]=21; break;
        case '>': punctuation[1]=16; punctuation[2]=8; punctuation[3]=4; punctuation[4]=8; punctuation[5]=16; break;
        case '<': punctuation[1]=1; punctuation[2]=2; punctuation[3]=4; punctuation[4]=2; punctuation[5]=1; break;
        case '"': punctuation[0]=10; punctuation[1]=10; break;
        case '\'': punctuation[0]=4; punctuation[1]=4; punctuation[2]=2; break;
        case ',': punctuation[5]=4; punctuation[6]=8; break;
        case ' ': break;
        default: punctuation[0]=31; punctuation[1]=17; punctuation[2]=5; punctuation[3]=5; punctuation[4]=17; punctuation[5]=17; punctuation[6]=31; break;
    }
    return punctuation;
}

static void draw_char(uint64_t x, uint64_t y, char c, uint32_t color) {
    uint8_t temporary[7];
    const uint8_t *rows = glyph(c, temporary);
    const uint32_t cell_width = 6u * g_scale;
    const uint32_t cell_height = 9u * g_scale;
    rect(x, y, cell_width, cell_height, COLOR_PANEL);
    for (uint32_t row = 0; row < 7; ++row) {
        for (uint32_t col = 0; col < 5; ++col) {
            if ((rows[row] & (1u << (4u - col))) == 0) continue;
            rect(x + col * g_scale, y + row * g_scale,
                 g_scale, g_scale, color);
        }
    }
}

static void draw_text(uint64_t x, uint64_t y, const char *text, uint32_t scale, uint32_t color) {
    const uint32_t old_scale = g_scale;
    g_scale = scale;
    while (*text != '\0') {
        uint8_t temporary[7];
        const uint8_t *rows = glyph(*text++, temporary);
        for (uint32_t row = 0; row < 7; ++row)
            for (uint32_t col = 0; col < 5; ++col)
                if ((rows[row] & (1u << (4u - col))) != 0)
                    rect(x + col * scale, y + row * scale, scale, scale, color);
        x += 6u * scale;
    }
    g_scale = old_scale;
}

static void render_terminal_frame(void) {
    const uint64_t top = 142;
    rect(28, top, g_fb->width > 56 ? g_fb->width - 56 : g_fb->width,
         g_fb->height > top + 24 ? g_fb->height - top - 24 : 1, COLOR_PANEL);
    draw_text(42, 120, "NOVA SYSTEM TERMINAL", 1, COLOR_MUTED);
    const uint32_t line_height = 9u * g_scale;
    for (uint32_t row = 0; row < g_rows; ++row) {
        for (uint32_t col = 0; col < g_columns; ++col) {
            const char c = g_lines[row][col] ? g_lines[row][col] : ' ';
            draw_char(42u + col * 6u * g_scale,
                      154u + row * line_height, c, COLOR_TEXT);
        }
    }
}

int nova_gfx_ready(void) { return g_fb != NULL; }

void nova_gfx_init(struct limine_framebuffer *framebuffer) {
    if (framebuffer == NULL || framebuffer->address == NULL ||
        (framebuffer->bpp != 24 && framebuffer->bpp != 32) ||
        framebuffer->memory_model != LIMINE_FRAMEBUFFER_RGB ||
        framebuffer->width < 320 || framebuffer->height < 240)
        return;

    const uint64_t bytes_per_pixel = (uint64_t)framebuffer->bpp / 8u;
    if (framebuffer->width > UINT64_MAX / bytes_per_pixel ||
        framebuffer->pitch < framebuffer->width * bytes_per_pixel ||
        framebuffer->red_mask_size == 0u ||
        framebuffer->green_mask_size == 0u ||
        framebuffer->blue_mask_size == 0u ||
        framebuffer->red_mask_size > 8u ||
        framebuffer->green_mask_size > 8u ||
        framebuffer->blue_mask_size > 8u ||
        (uint16_t)framebuffer->red_mask_shift + framebuffer->red_mask_size >
            framebuffer->bpp ||
        (uint16_t)framebuffer->green_mask_shift + framebuffer->green_mask_size >
            framebuffer->bpp ||
        (uint16_t)framebuffer->blue_mask_shift + framebuffer->blue_mask_size >
            framebuffer->bpp)
        return;

    g_fb = framebuffer;
    g_scale = framebuffer->height >= 600 ? 2u : 1u;
    g_columns = (uint32_t)((framebuffer->width > 88 ? framebuffer->width - 88 : 1) / (6u * g_scale));
    if (g_columns > NOVA_MAX_COLUMNS) g_columns = NOVA_MAX_COLUMNS;
    if (g_columns < 20) g_columns = 20;
    g_rows = (uint32_t)((framebuffer->height > 190 ? framebuffer->height - 190 : 1) / (9u * g_scale));
    if (g_rows > NOVA_MAX_ROWS) g_rows = NOVA_MAX_ROWS;
    if (g_rows == 0) g_rows = 1;
    nova_gfx_clear();
}

void nova_gfx_clear(void) {
    if (g_fb == NULL) return;
    for (uint32_t r = 0; r < NOVA_MAX_ROWS; ++r)
        for (uint32_t c = 0; c <= NOVA_MAX_COLUMNS; ++c)
            g_lines[r][c] = '\0';
    g_cursor_x = 0;
    g_cursor_y = 0;

    rect(0, 0, g_fb->width, g_fb->height, COLOR_BG);
    rect(0, 0, g_fb->width, 48, 0x111f33);
    rect(0, 47, g_fb->width, 2, COLOR_ACCENT);
    draw_text(26, 16, "NOVA OS", 2, COLOR_TEXT);
    draw_text(145, 21, "SECURE COMPUTING FOUNDATION", 1, COLOR_MUTED);
    rect(g_fb->width > 110 ? g_fb->width - 104 : 8, 18, 8, 8, COLOR_ACCENT);
    draw_text(g_fb->width > 90 ? g_fb->width - 88 : 20, 18, "READY", 1, COLOR_TEXT);
    rect(28, 68, g_fb->width > 56 ? g_fb->width - 56 : g_fb->width,
         38, 0x14263a);
    rect(28, 68, 4, 38, COLOR_ACCENT);
    draw_text(44, 82, "KERNEL CONSOLE ONLINE", 1, COLOR_TEXT);
    rect(28, 142, g_fb->width > 56 ? g_fb->width - 56 : g_fb->width,
         g_fb->height > 166 ? g_fb->height - 166 : 1, COLOR_PANEL);
    draw_text(42, 120, "NOVA SYSTEM TERMINAL", 1, COLOR_MUTED);
}

static void scroll_if_needed(void) {
    if (g_cursor_y < g_rows) return;
    for (uint32_t row = 1; row < g_rows; ++row)
        for (uint32_t col = 0; col <= NOVA_MAX_COLUMNS; ++col)
            g_lines[row - 1][col] = g_lines[row][col];
    for (uint32_t col = 0; col <= NOVA_MAX_COLUMNS; ++col)
        g_lines[g_rows - 1][col] = '\0';
    g_cursor_y = g_rows - 1;
    g_cursor_x = 0;
    render_terminal_frame();
}

void nova_gfx_putc(char c) {
    if (g_fb == NULL) return;
    if (c == '\r') return;
    if (c == '\n') {
        g_cursor_x = 0;
        ++g_cursor_y;
        scroll_if_needed();
    } else if (c == '\b') {
        if (g_cursor_x > 0) --g_cursor_x;
        g_lines[g_cursor_y][g_cursor_x] = '\0';
        draw_char(42u + g_cursor_x * 6u * g_scale,
                  154u + g_cursor_y * 9u * g_scale, ' ', COLOR_TEXT);
        return;
    } else if ((unsigned char)c >= 32u && (unsigned char)c <= 126u) {
        if (g_cursor_x >= g_columns) {
            g_cursor_x = 0;
            ++g_cursor_y;
            scroll_if_needed();
        }
        g_lines[g_cursor_y][g_cursor_x] = c;
        draw_char(42u + g_cursor_x * 6u * g_scale,
                  154u + g_cursor_y * 9u * g_scale, c, COLOR_TEXT);
        ++g_cursor_x;
    }
}

void nova_gfx_write(const char *text) {
    if (text == NULL) return;
    while (*text != '\0') nova_gfx_putc(*text++);
}
