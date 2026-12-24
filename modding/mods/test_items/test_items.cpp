/* test_items: gives the player a subweapon and red jewels for testing.
 * Save data in RAM (SaveStruct_gameplay 0x80389BE4): subweapon s16 at +0x5E,
 * red jewels (ammo) s8 at +0x65. ptr_PlayerData 0x800D7AF8 is NULL outside gameplay. */
#include <windows.h>
#include <stdio.h>
#include "../../host/cv64_mod_api.h"

static const CV64ModAPI* api;
static struct { int subweapon, jewels, refill; } cfg;
static bool s_given;

static void OnInput(int control, uint32_t* keys, void*) {
    (void)keys;
    if (control != 0) return;
    uint8_t* ram = api->GetRDRAM(); if (!ram) return;
    uint32_t pd = cv64_rd32(ram, 0x800D7AF8u);
    if (!cv64_addr_ok(pd, 8)) { s_given = false; return; }          /* outside gameplay: give again next time */
    if (!s_given) {
        s_given = true;
        if (cfg.subweapon >= 1 && cfg.subweapon <= 4) cv64_wr16(ram, 0x80389C42u, (uint16_t)cfg.subweapon);
        if ((int8_t)cv64_rd8(ram, 0x80389C49u) < cfg.jewels) cv64_wr8(ram, 0x80389C49u, (uint8_t)cfg.jewels);
        api->Log("test_items", "subweapon %d, red jewels %d", cfg.subweapon, (int)(int8_t)cv64_rd8(ram, 0x80389C49u));
    } else if (cfg.refill && (int8_t)cv64_rd8(ram, 0x80389C49u) < 5) {
        cv64_wr8(ram, 0x80389C49u, (uint8_t)cfg.jewels);
    }
}

extern "C" __declspec(dllexport) int CV64Mod_Init(const CV64ModAPI* a, const char* dir) {
    api = a;
    if (a->api_version < CV64_MOD_API_VERSION) return 0;
    char ini[MAX_PATH]; snprintf(ini, sizeof(ini), "%s\\mod.ini", dir);
    cfg.subweapon = GetPrivateProfileIntA("Items", "subweapon", 2, ini);
    cfg.jewels = GetPrivateProfileIntA("Items", "red_jewels", 50, ini);
    if (cfg.jewels > 99) cfg.jewels = 99;
    cfg.refill = GetPrivateProfileIntA("Items", "refill", 1, ini);
    a->AddInputCallback(OnInput, nullptr);
    a->Log("test_items", "ready (subweapon %d, jewels %d, refill %d)", cfg.subweapon, cfg.jewels, cfg.refill);
    return 1;
}
