/*
 * overclock — removes the game's own slowdowns (lag of the emulated N64)
 *
 * The display keeps 60 frames per second, but in heavier scenes the game logic misses
 * frames: the emulated N64 CPU does not finish a game frame within one video interrupt.
 * mupen64plus counts cycles with CountPerOp (cycles charged per emulated instruction);
 * the exe sets 2, the real N64 rate. 1 gives the game twice the instructions per video
 * frame, the usual "overclock" fix for N64 lag.
 *
 * The value lives in g_dev.r4300.cp0.count_per_op and is read by the dynarec when it
 * compiles code. This mod finds the field at run time (the cp0 interrupt handler table
 * followed by last_addr / count_per_op / count_per_op_denom_pot), writes the configured
 * values and throws away the compiled code so everything is recompiled with them.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../../host/cv64_mod_api.h"

static const CV64ModAPI* api;
static const uintptr_t RVA_G_DEV           = 0x7EEFC0;  /* struct device g_dev (r4300 core first) */
static const uintptr_t RVA_INVALIDATE_CODE = 0x057440;  /* invalidate_r4300_cached_code(r4300, addr, size); size 0 = all */

static int s_countPerOp = 1, s_denomPot = 0;
static uint32_t* s_field;          /* &cp0.count_per_op (count_per_op_denom_pot follows) */
static bool s_searched;
static unsigned s_polls;

static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof(mi)) || mi.State != MEM_COMMIT) return false;
    if (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mi.BaseAddress + mi.RegionSize;
}

static uint32_t* FindCountPerOp() {
    uint8_t* exe = (uint8_t*)api->exe_base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
    uintptr_t lo = (uintptr_t)exe, hi = lo + nt->OptionalHeader.SizeOfImage;
    uint8_t* dev = exe + RVA_G_DEV;
    const size_t HANDLERS = 17, SPAN = 32u << 20;            /* search the first 32 MB of g_dev */
    for (size_t off = 0; off + 0x200 < SPAN; off += 8) {
        uint8_t* p = dev + off;
        if ((off & 0xFFF) == 0 && !Readable(p, 0x1000 + 0x200)) { off += 0x1000 - 8; continue; }
        bool ok = true;
        for (size_t h = 0; h < HANDLERS && ok; ++h) {
            uintptr_t cb = *(uintptr_t*)(p + h * 16 + 8);
            if (cb < lo || cb >= hi) ok = false;
        }
        if (!ok) continue;
        /* with the new dynarec a hot-state pointer sits between the table and the fields */
        for (size_t extra = 0; extra <= 8; extra += 8) {
            uint32_t* f = (uint32_t*)(p + HANDLERS * 16 + extra + 4);   /* skip last_addr */
            if (f[0] >= 1 && f[0] <= 4 && f[1] <= 20) {
                api->Log("overclock", "count_per_op found at g_dev+0x%zX (value %u, denom %u)",
                         (size_t)((uint8_t*)f - dev), f[0], f[1]);
                return f;
            }
        }
    }
    return nullptr;
}

static void Apply() {
    if (!s_field) return;
    if (s_field[0] == (uint32_t)s_countPerOp && s_field[1] == (uint32_t)s_denomPot) return;
    uint32_t was = s_field[0], wasD = s_field[1];
    s_field[0] = (uint32_t)s_countPerOp;
    s_field[1] = (uint32_t)s_denomPot;
    typedef void (*InvalidateFn)(void* r4300, uint32_t address, size_t size);
    ((InvalidateFn)(api->exe_base + RVA_INVALIDATE_CODE))((void*)(api->exe_base + RVA_G_DEV), 0, 0);
    api->Log("overclock", "CountPerOp %u -> %d, denom %u -> %d (compiled code flushed)", was, s_countPerOp, wasD, s_denomPot);
}

static void OnInput(int control, uint32_t*, void*) {
    if (control != 0) return;
    if (!api->GetRDRAM()) return;
    ++s_polls;
    if (s_polls < 120) return;                     /* let the core finish starting */
    if (!s_searched) { s_searched = true; s_field = FindCountPerOp();
        if (!s_field) api->Log("overclock", "count_per_op not found; nothing changed"); }
    if ((s_polls % 300) == 0 || s_polls == 120) Apply();   /* again after a reset */
}

extern "C" __declspec(dllexport) int CV64Mod_Init(const CV64ModAPI* a, const char* dir) {
    api = a;
    if (a->api_version < CV64_MOD_API_VERSION) return 0;
    if (!a->exe_is_known_build) {
        a->Log("overclock", "CV64_Recomp.exe build %08X is not the one this mod was made for; not enabling", a->exe_timestamp);
        return 0;
    }
    char ini[MAX_PATH];
    snprintf(ini, sizeof(ini), "%s\\mod.ini", dir);
    s_countPerOp = (int)GetPrivateProfileIntA("Overclock", "count_per_op", 1, ini);
    s_denomPot   = (int)GetPrivateProfileIntA("Overclock", "count_per_op_denom_pot", 0, ini);
    if (s_countPerOp < 1) s_countPerOp = 1;
    if (s_countPerOp > 4) s_countPerOp = 4;
    if (s_denomPot < 0) s_denomPot = 0;
    if (s_denomPot > 3) s_denomPot = 3;
    a->AddInputCallback(OnInput, nullptr);
    a->Log("overclock", "loaded: count_per_op=%d denom_pot=%d", s_countPerOp, s_denomPot);
    return 1;
}
