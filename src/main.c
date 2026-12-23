#include <stdint.h>

/* Hardware memory-mapped I/O registers */
#define REG_DISPCNT   (*(volatile uint16_t*)0x04000000)
#define REG_VCOUNT    (*(volatile uint16_t*)0x04000006)
#define REG_KEYINPUT  (*(volatile uint16_t*)0x04000130)
#define VRAM          ((volatile uint16_t*)0x06000000)

/* Display control flags */
#define MODE_3        0x0003
#define BG2_ENABLE    0x0400

/* Key input bitmasks (active-low in hardware, inverted with ~) */
#define KEY_A         0x0001
#define KEY_B         0x0002
#define KEY_SELECT    0x0004
#define KEY_START     0x0008
#define KEY_RIGHT     0x0010
#define KEY_LEFT      0x0020
#define KEY_UP        0x0040
#define KEY_DOWN      0x0080

/* Screen dimensions & 15-bit BGR555 color helper (0..31 per channel) */
#define SCREEN_W      240
#define SCREEN_H      160
#define RGB15(r, g, b) ((uint16_t)(((r) & 31) | (((g) & 31) << 5) | (((b) & 31) << 10)))

/* Wait until the LCD finishes drawing visible scanlines (0..159) */
static inline void vsync(void) {
    while (REG_VCOUNT >= SCREEN_H) {}
    while (REG_VCOUNT < SCREEN_H) {}
}

/* Clipped rectangle fill in Mode 3 (240x160 16-bit framebuffer) */
static void fill_rect(int x, int y, int w, int h, uint16_t color) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;

    if (x1 > SCREEN_W) x1 = SCREEN_W;
    if (y1 > SCREEN_H) y1 = SCREEN_H;
    if (x0 >= x1 || y0 >= y1) return;

    for (int row = y0; row < y1; row++) {
        volatile uint16_t *dst = &VRAM[row * SCREEN_W + x0];
        for (int col = x0; col < x1; col++) {
            *dst++ = color;
        }
    }
}

int main(void) {
    /* Enable Mode 3 bitmap rendering on background layer 2 */
    REG_DISPCNT = MODE_3 | BG2_ENABLE;

    const uint16_t bg_color    = RGB15(2, 4, 8);
    const uint16_t floor_color = RGB15(8, 10, 14);
    const uint16_t box_color   = RGB15(31, 18, 3);
    const uint16_t jump_color  = RGB15(31, 28, 6);

    const int size = 16;
    const int floor_y = SCREEN_H - 24;

    int x = (SCREEN_W - size) / 2;
    int y = floor_y - size;
    int vy = 0;
    int grounded = 1;

    /* Initial static background + floor */
    fill_rect(0, 0, SCREEN_W, floor_y, bg_color);
    fill_rect(0, floor_y, SCREEN_W, SCREEN_H - floor_y, floor_color);

    while (1) {
        vsync();

        /* Erase previous player frame before redrawing */
        fill_rect(x, y, size, size, bg_color);

        uint16_t keys = (uint16_t)(~REG_KEYINPUT);

        /* Horizontal movement */
        if (keys & KEY_RIGHT) x += 2;
        if (keys & KEY_LEFT)  x -= 2;

        if (x < 0) x = 0;
        if (x > SCREEN_W - size) x = SCREEN_W - size;

        /* Jump + gravity */
        if ((keys & KEY_A) && grounded) {
            vy = -6;
            grounded = 0;
        }

        vy += 1;
        if (vy > 6) vy = 6;
        y += vy;

        if (y >= floor_y - size) {
            y = floor_y - size;
            vy = 0;
            grounded = 1;
        }

        /* Draw updated player */
        fill_rect(x, y, size, size, grounded ? box_color : jump_color);
    }
}