#include <stdint.h>

typedef uint16_t u16;
typedef uint32_t u32;

#define REG(a)   (*(volatile u16 *)(a))
#define DISPCNT  REG(0x04000000)
#define VCOUNT   REG(0x04000006)
#define BG0CNT   REG(0x04000008)
#define BG0HOFS  REG(0x04000010)
#define KEYINPUT REG(0x04000130)
#define BGPAL    ((volatile u16 *)0x05000000)
#define OBJPAL   ((volatile u16 *)0x05000200)
#define BGTILES  ((volatile u32 *)0x06000000)
#define OBJTILES ((volatile u32 *)0x06010000)
#define MAP      ((volatile u16 *)0x0600F800)
#define OAM      ((volatile u16 *)0x07000000)
#define RGB(r,g,b) ((r) | ((g) << 5) | ((b) << 10))

enum { K_R = 256, K_L = 512, K_A = 1, K_B = 2, K_START = 8, K_RIGHT = 16, K_LEFT = 32,
       K_UP = 64, K_DOWN = 128 };
enum { T_BODY = 0, T_SLASH = 8, T_SHADOW = 12, T_PIP = 14, T_FOOD = 15, T_FONT = 16 };

#define MAX_ENEMIES 4
#define FP(n) ((n) * 256)

typedef struct {
    int x, z, y, vy;               /* 24.8 fixed point */
    int hp, dir, stun, windup, cool, alive, boss, kind;
} Fighter;

static Fighter hero, foe[MAX_ENEMIES];
static u16 shadow_oam[128 * 4];
static int cam, wave, locked, next_at, atk, hitstop, frame, result;
static int title, paused, pick, stage, mp, combo, combo_time, block, cast;

static int xp, level[4], food_x, food_z, food, kills, tap, tap_dir, dash;
static int ax, az, ad, arrow;

#define SRAM ((volatile uint8_t *)0x0E000000)
__attribute__((used, aligned(4))) static const char save_tag[] = "SRAM_V113";

static void load_save(void) {
    int i;
    if (SRAM[0] != 'O' || SRAM[1] != 'H') return;
    for (i = 0; i < 4; i++) level[i] = SRAM[2 + i] > 4 ? 0 : SRAM[2 + i];
}

static void write_save(void) {
    int i;
    SRAM[0] = 'O'; SRAM[1] = 'H';
    for (i = 0; i < 4; i++) SRAM[2 + i] = (uint8_t)level[i];
}

static const u16 HERO_COL[4] = { RGB(29,6,5), RGB(5,12,29), RGB(5,22,8), RGB(31,16,2) };
static const u16 SKY[3] = { RGB(12,20,31), RGB(22,11,18), RGB(3,4,11) };

static int iabs(int v) { return v < 0 ? -v : v; }

/* ---------- sound ---------- */

static void tone(int f) {
    REG(0x04000060) = 0;
    REG(0x04000062) = 0xF180;
    REG(0x04000064) = (u16)(0x8000 | f);
}

static void noise(int f) {
    REG(0x04000078) = 0xF100;
    REG(0x0400007C) = (u16)(0x8000 | f);
}

static void vsync(void) {
    while (VCOUNT >= 160);
    while (VCOUNT < 160);
}

/* ---------- art ---------- */

static void pixel(int base, int wtiles, int x, int y, int c) {
    volatile u32 *row = &OBJTILES[(base + (y / 8) * wtiles + x / 8) * 8 + (y & 7)];
    int s = (x & 7) * 4;
    *row = (*row & ~(15u << s)) | ((u32)c << s);
}

static void rect(int base, int wt, int x0, int y0, int x1, int y1, int c) {
    int x, y;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) pixel(base, wt, x, y, c);
}

static void solid_bg(int t, int c) {
    int i;
    for (i = 0; i < 8; i++) BGTILES[t * 8 + i] = (u32)c * 0x11111111u;
}

static void load_art(void) {
    int i, x, y;
    for (i = 0; i < 34 * 8; i++) OBJTILES[i] = 0;

    /* fighter, 16x32 */
    rect(T_BODY, 2, 4, 1, 11, 3, 1);    /* helmet */
    rect(T_BODY, 2, 5, 4, 10, 9, 2);    /* face */
    rect(T_BODY, 2, 9, 5, 9, 6, 3);     /* eye */
    rect(T_BODY, 2, 3, 10, 12, 22, 1);  /* armor */
    rect(T_BODY, 2, 3, 19, 12, 20, 3);  /* belt */
    rect(T_BODY, 2, 10, 13, 14, 15, 2); /* arm */
    rect(T_BODY, 2, 4, 23, 6, 31, 3);   /* legs */
    rect(T_BODY, 2, 9, 23, 11, 31, 3);

    /* slash, 16x16 */
    for (i = 0; i < 14; i++) {
        x = 14 - iabs(i - 7);
        rect(T_SLASH, 2, x - 3, i + 1, x, i + 1, 4);
    }
    rect(T_SHADOW, 2, 2, 2, 13, 5, 5);  /* shadow, 16x8 */
    rect(T_PIP, 1, 1, 1, 6, 6, 6);      /* health pip */

    rect(T_FOOD, 1, 1, 2, 6, 5, 2);
    rect(T_FOOD, 1, 5, 6, 7, 7, 4);
    {
        static const u16 glyph[18] = { 025755, 074447, 074747, 074557, 055755,
            072227, 044447, 057755, 065555, 075557, 075744, 065655, 034216,
            072222, 055557, 055552, 055775, 055222 };
        static const int row[8] = { 0, 0, 1, 2, 2, 3, 4, 4 };
        for (i = 0; i < 18; i++)
            for (y = 0; y < 8; y++)
                for (x = 0; x < 6; x++)
                    if (glyph[i] & (1 << (14 - row[y] * 3 - x / 2)))
                        pixel(T_FONT + i, 1, x, y, 4);
    }
    OBJPAL[1] = RGB(5, 12, 29);         /* hero */
    OBJPAL[17] = RGB(26, 5, 5);         /* enemy */
    for (i = 0; i < 2; i++) {
        OBJPAL[i * 16 + 2] = RGB(30, 23, 17);
        OBJPAL[i * 16 + 3] = RGB(4, 3, 5);
    }
    for (i = 1; i < 16; i++) OBJPAL[32 + i] = RGB(31, 31, 28); /* flash */
    OBJPAL[4] = RGB(31, 31, 12);
    OBJPAL[5] = RGB(3, 3, 4);
    OBJPAL[6] = RGB(6, 29, 8);

    BGPAL[6] = RGB(9, 11, 19);          /* mountains */
    BGPAL[2] = RGB(14, 13, 12);         /* road */
    BGPAL[3] = RGB(10, 9, 11);          /* wall */
    BGPAL[4] = RGB(7, 6, 7);            /* lines */
    BGPAL[5] = RGB(30, 22, 6);          /* window */
    solid_bg(1, 1); solid_bg(2, 2); solid_bg(3, 3);
    solid_bg(4, 2); solid_bg(5, 5); solid_bg(6, 6);
    for (i = 0; i < 8; i++) BGTILES[i] = 0;
    BGTILES[3 * 8 + 7] = 0x44444444;    /* brick line */
    for (i = 0; i < 7; i++) BGTILES[3 * 8 + i] = 0x33333334;
    BGTILES[4 * 8 + 3] = 0x22444222;    /* crack */

    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            int t = 0, peak = iabs((x & 15) - 8) / 2 + 1;
            ((volatile u16 *)0x0600F000)[y * 32 + x] = (y >= peak) ? 6 : 0;
            if (y >= 6) t = 3;
            if (y == 5 && (x & 3) < 2) t = 3;               /* battlements */
            if ((y == 8 || y == 9) && (x & 7) == 3) t = 5;  /* windows */
            if (y >= 12) t = ((x * 7 + y * 3) % 11 == 0) ? 4 : 2;
            MAP[y * 32 + x] = t;
        }
}

static void load_colors(void) {
    int b;
    for (b = 3; b < 9; b++) {
        OBJPAL[b * 16 + 2] = RGB(30, 23, 17);
        OBJPAL[b * 16 + 3] = RGB(4, 3, 5);
        if (b > 4) OBJPAL[b * 16 + 1] = HERO_COL[b - 5];
    }
    OBJPAL[3 * 16 + 1] = RGB(19, 4, 24);   /* boss */
    OBJPAL[4 * 16 + 6] = RGB(8, 18, 31);   /* magic pips */
    for (b = 9; b < 12; b++) {
        OBJPAL[b * 16 + 2] = RGB(30, 23, 17);
        OBJPAL[b * 16 + 3] = RGB(4, 3, 5);
    }
    OBJPAL[9 * 16 + 1] = RGB(6, 24, 20);    /* runner */
    OBJPAL[10 * 16 + 1] = RGB(13, 13, 14);  /* brute */
    OBJPAL[11 * 16 + 1] = RGB(20, 13, 5);   /* archer */
}

/* ---------- game ---------- */

static void spawn_wave(void) {
    int i;
    for (i = 0; i < wave + 2; i++) {
        Fighter *e = &foe[i];
        e->x = FP(cam + ((i & 1) ? -20 - i * 8 : 244 + i * 12));
        e->z = FP(108 + i * 14);
        e->y = e->vy = e->stun = e->windup = 0;
        e->cool = 40 + i * 20;
        e->boss = (wave == 2 && i == 0);
        e->kind = e->boss ? 0 : (i + wave + stage) % 4;
        e->hp = e->boss ? 14 + stage * 6 : 3 + stage + (e->kind == 2 ? 3 : 0) - (e->kind == 1);
        e->dir = 1;
        e->alive = 1;
    }
    locked = 1;
}

static void reset(void) {
    int i;
    for (i = 0; i < MAX_ENEMIES; i++) foe[i].alive = 0;
    hero.x = FP(60); hero.z = FP(130); hero.y = hero.vy = 0;
    mp = 3; combo = combo_time = block = cast = stage = paused = 0;
    OBJPAL[1] = HERO_COL[pick];
    food = arrow = dash = tap = 0;
    hero.hp = 8 + level[pick]; hero.dir = 1; hero.stun = 0; hero.alive = 1;
    cam = wave = atk = hitstop = result = 0;
    BGPAL[0] = SKY[0];
    spawn_wave();
}

static void update_hero(int held, int hit) {
    if (hero.stun) hero.stun--;
    if (cast) cast--;
    if (combo_time) combo_time--;
    block = (held & K_L) && !hero.y && !atk;
    if (block) return;
    if (held & K_LEFT)  { hero.x -= 384; if (!atk) hero.dir = -1; }
    if (held & K_RIGHT) { hero.x += 384; if (!atk) hero.dir = 1; }
    if (tap) tap--;
    if (dash) { dash--; hero.x += 768 * hero.dir; }
    if (hit & (K_LEFT | K_RIGHT)) {
        int d = (hit & K_LEFT) ? -1 : 1;
        if (tap && d == tap_dir) dash = 12;
        tap = 14;
        tap_dir = d;
    }
    if (held & K_UP)    hero.z -= 256;
    if (held & K_DOWN)  hero.z += 256;
    if (hero.z < FP(104)) hero.z = FP(104);
    if (hero.z > FP(156)) hero.z = FP(156);
    if (hero.x < FP(cam)) hero.x = FP(cam);
    if (hero.x > FP(cam + 224)) hero.x = FP(cam + 224);

    if ((hit & K_A) && hero.y == 0) hero.vy = 1100;
    hero.y += hero.vy;
    if (hero.y > 0) hero.vy -= 64;
    else hero.y = hero.vy = 0;

    if (atk) atk--;
    else if (hit & K_B) {
        combo = combo_time ? combo % 3 + 1 : 1;
        combo_time = 32;
        atk = 16;
        noise(0x52);
    }
}

static void damage(Fighter *e, int amount, int stun, int push) {
    e->hp -= amount;
    if (!e->boss && e->kind != 2 && (combo == 3 || e->y > 0)) e->vy = 900;
    if ((!e->boss && e->kind != 2) || amount > 1) {
        e->stun = e->boss ? stun / 2 : stun;
        e->windup = 0;
        e->x += FP(e->boss ? push / 2 : push);
    }
    if (e->hp <= 0) {
        e->alive = 0;
        if (mp < 3) mp++;
        tone(1750);
        if (++kills % 3 == 0) { food = 1; food_x = e->x; food_z = e->z; }
        if (++xp >= 6 && level[pick] < 4) {
            xp = 0;
            level[pick]++;
            hero.hp = 8 + level[pick];
            write_save();
            tone(1900);
        }
    }
    hitstop = 5;
    noise(0x34);
}

static void magic(void) {
    int i;
    if (!mp) return;
    mp--;
    cast = 20;
    tone(1400 + pick * 100);
    if (pick == 2) {                 /* green: heal */
        hero.hp += 3;
        if (hero.hp > 8 + level[pick]) hero.hp = 8 + level[pick];
        return;
    }
    for (i = 0; i < MAX_ENEMIES; i++) {
        Fighter *e = &foe[i];
        int dx, dz;
        if (!e->alive) continue;
        dx = (e->x - hero.x) >> 8;
        dz = (e->z - hero.z) >> 8;
        if (pick == 0 && iabs(dx) < 56 && iabs(dz) < 28)      /* red: burst */
            damage(e, 4, 40, dx < 0 ? -20 : 20);
        if (pick == 1) damage(e, 1, 120, 0);                  /* blue: freeze all */
        if (pick == 3 && dx * hero.dir > 0 && iabs(dz) < 16)  /* orange: long blast */
            damage(e, 5, 30, hero.dir * 16);
    }
}

static void hero_strike(void) {
    int i;
    if (atk != 11) return;
    for (i = 0; i < MAX_ENEMIES; i++) {
        Fighter *e = &foe[i];
        int dx, dz;
        if (!e->alive) continue;
        dx = ((e->x - hero.x) >> 8) * hero.dir;
        dz = (e->z - hero.z) >> 8;
        if (dx >= -4 && dx <= 28 && iabs(dz) <= 10 && iabs((hero.y - e->y) >> 8) < 30) {
            damage(e, (combo == 3 ? 2 : 1) + (level[pick] > 1), 24, (combo == 3 ? 22 : 8) * hero.dir);
        }
    }
}

static void update_enemies(void) {
    int i, attackers = 0;
    for (i = 0; i < MAX_ENEMIES; i++)
        if (foe[i].alive && foe[i].windup) attackers++;

    for (i = 0; i < MAX_ENEMIES; i++) {
        Fighter *e = &foe[i];
        int side, dx, dz, tx;
        if (!e->alive) continue;
        if (e->y > 0 || e->vy > 0) {          /* airborne */
            e->y += e->vy;
            e->vy -= 56;
            if (e->y <= 0) { e->y = e->vy = 0; e->stun = 20; }
            continue;
        }
        if (e->cool) e->cool--;
        if (e->stun) { e->stun--; continue; }

        dx = (hero.x - e->x) >> 8;
        dz = (hero.z - e->z) >> 8;

        if (e->windup) {
            if (--e->windup == 0) {
                if (e->kind == 3) {
                    arrow = 90; ax = e->x; az = e->z; ad = e->dir;
                } else if (iabs(dx) < 26 && iabs(dz) < 10 &&
                    (hero.y >> 8) < 16 && !hero.stun) {
                    if (block && dx * hero.dir <= 0) {
                        tone(1900);
                    } else {
                        hero.hp -= e->boss ? 2 : 1;
                        hero.stun = 45;    /* also invulnerable */
                        noise(0x63);
                    }
                }
                e->cool = 70;
            }
            continue;
        }

        e->dir = dx < 0 ? -1 : 1;
        side = dx < 0 ? 18 : -18;
        if (e->kind == 3) side *= 5;
        if (e->cool) side *= 3;        /* back off while waiting */
        tx = hero.x + FP(side);
        {
            int sp = e->kind == 1 ? 240 : e->kind == 2 ? 96 : 144;
            if (e->x < tx - 256) e->x += sp;
            if (e->x > tx + 256) e->x -= sp;
        }
        if (dz > 2) e->z += 112;
        if (dz < -2) e->z -= 112;

        if (!e->cool && iabs(dx) < (e->kind == 3 ? 130 : 22) && iabs(dz) < 6 && attackers < 2) {
            e->windup = 30;
            attackers++;
        }
    }
}

static void update_items(void) {
    if (arrow) {
        arrow--;
        ax += 640 * ad;
        if (iabs((ax - hero.x) >> 8) < 8 && iabs((az - hero.z) >> 8) < 9 &&
            (hero.y >> 8) < 14 && !hero.stun) {
            arrow = 0;
            if (block && ad * hero.dir < 0) tone(1900);
            else { hero.hp--; hero.stun = 45; noise(0x63); }
        }
    }
    if (food && iabs((food_x - hero.x) >> 8) < 12 && iabs((food_z - hero.z) >> 8) < 10) {
        food = 0;
        hero.hp += 3;
        if (hero.hp > 8 + level[pick]) hero.hp = 8 + level[pick];
        tone(1850);
    }
}

static void update_stage(void) {
    int i, left = 0, target;
    for (i = 0; i < MAX_ENEMIES; i++) left += foe[i].alive;

    if (locked && !left) {
        locked = 0;
        wave++;
        next_at = cam + 160;
        if (wave == 3) {
            if (stage == 2) { result = 1; BGPAL[0] = RGB(31, 24, 6); }
            else {
                stage++;
                wave = 0;
                hero.hp = 8 + level[pick];
                BGPAL[0] = SKY[stage];
            }
        }
    }
    if (!locked && !result) {
        target = (hero.x >> 8) - 112;
        if (target > cam) cam = target;
        if (cam >= next_at) { cam = next_at; spawn_wave(); }
    }
    if (hero.hp <= 0) { result = -1; BGPAL[0] = RGB(20, 4, 4); }
}

/* ---------- drawing ---------- */

static int slot;

static void put(int x, int y, int a0, int a1, int a2) {
    if (slot >= 128 || x <= -16 || x >= 240 || y <= -32 || y >= 160) return;
    shadow_oam[slot * 4 + 0] = (u16)((y & 0xFF) | a0);
    shadow_oam[slot * 4 + 1] = (u16)((x & 0x1FF) | a1);
    shadow_oam[slot * 4 + 2] = (u16)a2;
    slot++;
}

static void text(int x, int y, const char *t) {
    static const char set[] = "ACEGHILMNOPRSTUVWY";
    int i;
    for (; *t; t++, x += 8)
        for (i = 0; set[i]; i++)
            if (set[i] == *t) put(x, y, 0, 0, (T_FONT + i) | (2 << 12));
}

static void draw(void) {
    Fighter *list[MAX_ENEMIES + 1];
    int i, j, n = 0;
    slot = 0;

    if (title) {
        text(104, 24, "OH NO");
        text(76, 130, "PRESS START");
        for (i = 0; i < level[pick]; i++) put(106 + i * 8, 116, 0, 0, T_PIP);
        put(52 + pick * 40, 60, 0, 0, T_PIP);
        for (i = 0; i < 4; i++)
            put(48 + i * 40, 76, 0x8000, 0x8000, T_BODY | ((5 + i) << 12));
        while (slot < 128) shadow_oam[slot++ * 4] = 0x0200;
        return;
    }
    if (paused) text(100, 60, "PAUSE");
    if (result == 1) text(92, 60, "YOU WIN");
    if (result == -1) text(84, 60, "GAME OVER");
    for (i = 0; i < level[pick]; i++) put(232 - i * 8, 4, 0, 0, T_PIP | (4 << 12));
    if (arrow) put((ax >> 8) - cam + 4, (az >> 8) - 20, 0x4000, 0, T_SHADOW);
    if (food) put((food_x >> 8) - cam + 4, (food_z >> 8) - 8, 0, 0, T_FOOD);
    for (i = 0; i < mp; i++)
        put(4 + i * 8, 13, 0, 0, T_PIP | (4 << 12));
    if (cast)
        for (i = 0; i < 6; i++)
            put((hero.x >> 8) - cam + (pick == 3 ? hero.dir * (i * 20 + 12) : (i - 3) * 18 + 8),
                (hero.z >> 8) - 28 + (i & 1) * 10,
                0, 0x4000 | (hero.dir < 0 ? 0x1000 : 0), T_SLASH);
    for (i = 0; i < hero.hp; i++)
        put(4 + i * 8, 4, 0, 0, T_PIP);
    if (!locked && !result && (frame & 16))   /* go marker */
        put(218, 60, 0, 0x4000, T_SLASH);
    if (atk > 5 && atk < 13)
        put((hero.x >> 8) - cam + hero.dir * 14,
            (hero.z >> 8) - (hero.y >> 8) - 24,
            0, 0x4000 | (hero.dir < 0 ? 0x1000 : 0), T_SLASH);

    list[n++] = &hero;
    for (i = 0; i < MAX_ENEMIES; i++)
        if (foe[i].alive) list[n++] = &foe[i];

    for (i = 1; i < n; i++) {          /* nearest first */
        Fighter *f = list[i];
        for (j = i; j > 0 && list[j - 1]->z < f->z; j--) list[j] = list[j - 1];
        list[j] = f;
    }

    for (i = 0; i < n; i++) {
        Fighter *f = list[i];
        int pal = (f == &hero) ? 0 : 1;
        if (f != &hero && f->kind) pal = 8 + f->kind;
        if (f != &hero && f->boss) pal = 3;
        if (f != &hero && (f->stun > 18 || (f->windup & 4))) pal = 2;
        if (f == &hero && ((f->stun & 4) || block)) pal = 2;
        put((f->x >> 8) - cam, (f->z >> 8) - (f->y >> 8) - 32,
            0x8000, 0x8000 | (f->dir < 0 ? 0x1000 : 0),
            T_BODY | (pal << 12));
    }
    for (i = 0; i < n; i++)            /* shadows go behind */
        put((list[i]->x >> 8) - cam, (list[i]->z >> 8) - 5,
            0x4000, 0, T_SHADOW);

    while (slot < 128) shadow_oam[slot++ * 4] = 0x0200;
}

int main(void) {
    int i, held, hit, last = 0;

    for (i = 0; i < 128; i++) OAM[i * 4] = 0x0200;
    load_art();
    load_colors();
    REG(0x04000084) = 0x0080;
    REG(0x04000080) = 0xFF77;
    REG(0x04000082) = 0x0002;
    BGPAL[0] = SKY[0];
    title = 1;
    draw();
    load_save();
    BG0CNT = 31 << 8;
    REG(0x0400000A) = (30 << 8) | 1;
    DISPCNT = 0x0100 | 0x0200 | 0x1000 | 0x0040;

    while (1) {
        vsync();
        for (i = 0; i < 128 * 4; i++) OAM[i] = shadow_oam[i];
        BG0HOFS = (u16)cam;
        REG(0x04000014) = (u16)(cam >> 2);

        held = ~KEYINPUT & 0x3FF;
        hit = held & ~last;
        last = held;
        frame++;

        if (title) {
            if ((hit & K_LEFT) && pick) pick--;
            if ((hit & K_RIGHT) && pick < 3) pick++;
            if (hit & (K_START | K_A)) { title = 0; reset(); }
        } else if (result) {
            if (hit & K_START) { title = 1; cam = 0; BGPAL[0] = SKY[0]; }
        } else if (hit & K_START) {
            paused = !paused;
        } else if (paused) {
            /* frozen */
        } else if (hitstop) {
            hitstop--;
        } else {
            update_hero(held, hit);
            if (hit & K_R) magic();
            hero_strike();
            update_enemies();
            update_items();
            update_stage();
        }
        draw();
    }
}
