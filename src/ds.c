#include <nds.h>

static int tone_id = -1, noise_id = -1, tone_left, noise_left;

void ds_init(void) {
    powerOn(POWER_ALL_2D);
    lcdMainOnTop();
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    soundEnable();
}

void ds_vsync(void) {
    swiWaitForVBlank();
    if (tone_left && !--tone_left) soundKill(tone_id);
    if (noise_left && !--noise_left) soundKill(noise_id);
}

void ds_tone(int hz) {
    if (tone_left) soundKill(tone_id);
    tone_id = soundPlayPSG(DutyCycle_50, hz, 60, 64);
    tone_left = 8;
}

void ds_noise(int hz) {
    if (noise_left) soundKill(noise_id);
    noise_id = soundPlayNoise(hz, 60, 64);
    noise_left = 6;
}