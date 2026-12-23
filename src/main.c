#include <stdint.h>

#define REG(a)   (*(volatile uint16_t *)(a))
#define DISPCNT  REG(0x04000000)
#define BG0CNT   REG(0x04000008)
#define VCOUNT   REG(0x04000006)
#define PAL      ((volatile uint16_t *)0x05000000)
#define TILES    ((volatile uint32_t *)0x06000000)
#define MAP      ((volatile uint16_t *)0x0600F800)
#define OAM      ((volatile uint16_t *)0x07000000)
#define RGB(r,g,b) ((r) | ((g) << 5) | ((b) << 10))

static void vsync(void) {
    while (VCOUNT >= 160);
    while (VCOUNT < 160);
}

int main(void) {
    int i;
    for (i = 0; i < 128; i++) OAM[i * 4] = 0x0200; /* hide sprites */

    PAL[1] = RGB(12, 20, 31);   /* sky */
    PAL[2] = RGB(14, 13, 12);   /* road */

    for (i = 0; i < 8; i++) {
        TILES[8 + i]  = 0x11111111;  /* tile 1 */
        TILES[16 + i] = 0x22222222;  /* tile 2 */
    }
    for (i = 0; i < 32 * 32; i++)
        MAP[i] = (i / 32 < 11) ? 1 : 2;

    BG0CNT = 31 << 8;                 /* map in screenblock 31 */
    DISPCNT = 0x0100 | 0x1000 | 0x0040;  /* mode 0, BG0, sprites, 1D */

    while (1) vsync();
}