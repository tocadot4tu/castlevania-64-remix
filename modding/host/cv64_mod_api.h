/*
 * CV64 Mod Host API
 *
 * The mod host is a proxy zlib.dll placed next to CV64_Recomp.exe (the real
 * zlib is renamed to zlib_orig.dll). It loads every enabled mod listed in
 * mods/<name>/mod.ini and gives it this API.
 *
 * A mod is a DLL that exports:
 *     int  CV64Mod_Init(const CV64ModAPI* api, const char* mod_dir);   // return 1 on success
 *     void CV64Mod_Shutdown(void);                                    // optional
 *
 * All input callbacks run on the emulation thread, once per controller poll,
 * right after the game's own input plugin has filled in the N64 buttons.
 */
#pragma once
#include <stdint.h>
#include <string.h>

#define CV64_MOD_API_VERSION 2

/* N64 controller state as the mupen64plus core sees it (BUTTONS.Value). */
#define CV64_BTN_R_DPAD   (1u << 0)
#define CV64_BTN_L_DPAD   (1u << 1)
#define CV64_BTN_D_DPAD   (1u << 2)
#define CV64_BTN_U_DPAD   (1u << 3)
#define CV64_BTN_START    (1u << 4)
#define CV64_BTN_Z        (1u << 5)
#define CV64_BTN_B        (1u << 6)
#define CV64_BTN_A        (1u << 7)
#define CV64_BTN_R_C      (1u << 8)
#define CV64_BTN_L_C      (1u << 9)
#define CV64_BTN_D_C      (1u << 10)
#define CV64_BTN_U_C      (1u << 11)
#define CV64_BTN_R        (1u << 12)
#define CV64_BTN_L        (1u << 13)

static inline int8_t cv64_keys_get_x(uint32_t v) { return (int8_t)((v >> 16) & 0xFF); }
static inline int8_t cv64_keys_get_y(uint32_t v) { return (int8_t)((v >> 24) & 0xFF); }
static inline uint32_t cv64_keys_set_xy(uint32_t v, int x, int y) {
    if (x > 127) x = 127; if (x < -128) x = -128;
    if (y > 127) y = 127; if (y < -128) y = -128;
    return (v & 0x0000FFFFu) | ((uint32_t)(uint8_t)(int8_t)x << 16) | ((uint32_t)(uint8_t)(int8_t)y << 24);
}

typedef void (*CV64_InputCallback)(int control, uint32_t* keys, void* user);

typedef void (*CV64_FrameCallback)(int width, int height, void* user);

typedef struct CV64ModAPI {
    uint32_t api_version;          /* CV64_MOD_API_VERSION */
    uint32_t exe_timestamp;        /* PE timestamp of CV64_Recomp.exe */
    int      exe_is_known_build;   /* 1 if the exe matches the build the symbol RVAs below come from */
    uintptr_t exe_base;            /* image base of CV64_Recomp.exe in memory */

    /* N64 RDRAM (8 MB). 32-bit words are stored host-endian, so read/write
     * aligned u32/f32 directly; for 8/16-bit access use the helpers below. */
    uint8_t* (*GetRDRAM)(void);

    /* Called after the game's input plugin fills the buttons for a controller. */
    void (*AddInputCallback)(CV64_InputCallback cb, void* user);

    /* Writes a line to mods/modhost.log. */
    void (*Log)(const char* mod, const char* fmt, ...);

    /* v2: called once per presented frame, on the render thread, with the game's
     * OpenGL context current, right before the buffer swap (for overlays).
     * width/height = client size of the game window in pixels. */
    void (*AddFrameCallback)(CV64_FrameCallback cb, void* user);
} CV64ModAPI;

/* --- RDRAM helpers (addresses are N64 virtual, e.g. 0x80342230) --- */
static inline int cv64_addr_ok(uint32_t addr, uint32_t size) {
    uint32_t phys = addr & 0x1FFFFFFFu;
    return (addr >= 0x80000000u && addr < 0x80800000u) && phys + size <= 0x800000u;
}
static inline uint32_t cv64_rd32(const uint8_t* ram, uint32_t addr) {
    return *(const uint32_t*)(ram + (addr & 0x1FFFFFFCu));
}
static inline void cv64_wr32(uint8_t* ram, uint32_t addr, uint32_t v) {
    *(uint32_t*)(ram + (addr & 0x1FFFFFFCu)) = v;
}
/* 8/16-bit access: RDRAM words are byte-swapped on the host, so flip the low address bits. */
static inline uint8_t cv64_rd8(const uint8_t* ram, uint32_t addr) {
    return ram[(addr & 0x1FFFFFFFu) ^ 3u];
}
static inline void cv64_wr8(uint8_t* ram, uint32_t addr, uint8_t v) {
    ram[(addr & 0x1FFFFFFFu) ^ 3u] = v;
}
static inline uint16_t cv64_rd16(const uint8_t* ram, uint32_t addr) {
    return *(const uint16_t*)(ram + ((addr & 0x1FFFFFFEu) ^ 2u));
}
static inline void cv64_wr16(uint8_t* ram, uint32_t addr, uint16_t v) {
    *(uint16_t*)(ram + ((addr & 0x1FFFFFFEu) ^ 2u)) = v;
}
static inline float cv64_rdf(const uint8_t* ram, uint32_t addr) {
    uint32_t u = cv64_rd32(ram, addr); float f; memcpy(&f, &u, 4); return f;
}
static inline void cv64_wrf(uint8_t* ram, uint32_t addr, float f) {
    uint32_t u; memcpy(&u, &f, 4); cv64_wr32(ram, addr, u);
}
