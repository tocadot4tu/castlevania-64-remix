/*
 * translation_ptbr - the game's texts in Brazilian Portuguese, without touching the ROM.
 *
 * Every text box gets its string through textbox_setMessagePtr (0x8012CD38). That small
 * function is replaced by a stub in expansion RAM which hashes the string and, if ptbr.dat
 * has a translation for it, stores the translated string's address instead. The two string
 * lists read by number (item names 0x8016CA80, menu words 0x8016CEB8) are rebuilt translated
 * and the three functions that read them are given the copies.
 * Accented letters: the game's font (segment 6) has unused codes and unused room after its
 * last letter; the new glyphs are written there in the font's own bit-packed format.
 * ptbr.dat: "PTBR", nGlyphs, nHashes, nChars; {u16 code, u16 size, u8[100]}; {u32 hash, u32 index}; u16 text
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "../../host/cv64_mod_api.h"

static const uintptr_t RVA_INVALIDATE_CODE = 0x057440;
static const uintptr_t RVA_G_DEV = 0x7EEFC0;
static const uint32_t STUB_AT = 0x80620000u, TABLE_AT = 0x80621000u, POOL_ITEMS = 0x80626000u, POOL_MENU = 0x80627800u, TEXT_AT = 0x80628000u, SLOTS = 2048, HITS_AT = 0x80620F00u;
static const uint32_t SET_MSG = 0x8012CD38u, ITEMS = 0x8016CA80u, MENU = 0x8016CEB8u, PTR_FONT = 0x80387F44u;
static const CV64ModAPI* api;
struct Glyph { uint16_t code, size; uint8_t d[100]; };
static std::vector<Glyph> glyphs; static std::vector<uint32_t> hashes; static std::vector<uint16_t> text;
static int logOn;

/* a0 state, a1 text, a2 number text, a3 number; leaf, only temporaries used */
static const uint32_t STUB[] = {
    0x10A0001Fu,   /*  0 beq  a1, zero, store          */
    0x00A06025u,   /*  1  or  t4, a1, zero             */
    0x24081505u,   /*  2 addiu t0, zero, 5381          */
    0x340AFFFFu,   /*  3 ori  t2, zero, 0xFFFF         */
    0x95890000u,   /*  4 loop: lhu t1, 0(t4)           */
    0x11200006u,   /*  5 beq  t1, zero, look           */
    0x258C0002u,   /*  6  addiu t4, t4, 2              */
    0x112A0004u,   /*  7 beq  t1, t2, look             */
    0x00085940u,   /*  8  sll t3, t0, 5                */
    0x01684021u,   /*  9 addu t0, t3, t0               */
    0x1000FFF9u,   /* 10 b    loop                     */
    0x01094021u,   /* 11  addu t0, t0, t1              */
    0x00085BC2u,   /* 12 look: srl t3, t0, 15          */
    0x01685826u,   /* 13 xor  t3, t3, t0               */
    0x3C0D8062u,   /* 14 next0: lui t5, 0x8062         */
    0x316B07FFu,   /* 15 next: andi t3, t3, 2047       */
    0x000B48C0u,   /* 16 sll  t1, t3, 3                */
    0x012D4821u,   /* 17 addu t1, t1, t5               */
    0x8D2A1000u,   /* 18 lw   t2, 0x1000(t1)           */
    0x1140000Cu,   /* 19 beq  t2, zero, store          */
    0x00000000u,   /* 20 nop                           */
    0x1548FFF9u,   /* 21 bne  t2, t0, next             */
    0x256B0001u,   /* 22  addiu t3, t3, 1              */
    0x8D251004u,   /* 23 lw   a1, 0x1004(t1)           */
    0x8DAA0F00u,   /* 24 lw   t2, 0xF00(t5)            */
    0x254A0001u,   /* 25 addiu t2, t2, 1               */
    0xADAA0F00u,   /* 26 sw   t2, 0xF00(t5)            */
    0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,   /* 27..31 */
    0xAFA7000Cu,   /* 32 store: sw a3, 12(sp)          */
    0x00073C00u,   /* 33 sll  a3, a3, 16               */
    0x00073C03u,   /* 34 sra  a3, a3, 16               */
    0xAC850008u,   /* 35 sw   a1, 8(a0)                */
    0xAC86000Cu,   /* 36 sw   a2, 12(a0)               */
    0x03E00008u,   /* 37 jr   ra                       */
    0xAC870024u,   /* 38  sw  a3, 36(a0)               */
};
static const uint32_t ENTRY[3] = { 0x3C198062u, 0x03200008u, 0x00000000u };   /* lui t9; jr t9; nop */

static void Invalidate(uint32_t a, size_t n) {
    typedef void (*Fn)(void*, uint32_t, size_t);
    ((Fn)(api->exe_base + RVA_INVALIDATE_CODE))((void*)(api->exe_base + RVA_G_DEV), a, n);
}
static uint32_t Hash(const uint16_t* s, size_t n) { uint32_t h = 5381; for (size_t i = 0; i < n; ++i) h = h * 33 + s[i]; return h; }
static int Find(uint32_t h) { for (size_t i = 0; i < hashes.size(); i += 2) if (hashes[i] == h) return (int)hashes[i + 1]; return -1; }

static void PutData(uint8_t* ram) {
    for (uint32_t i = 0; i < SLOTS * 2; ++i) cv64_wr32(ram, TABLE_AT + i * 4, 0);
    for (size_t i = 0; i < hashes.size(); i += 2) {
        uint32_t h = hashes[i], k = ((h >> 15) ^ h) & (SLOTS - 1);
        while (cv64_rd32(ram, TABLE_AT + k * 8)) k = (k + 1) & (SLOTS - 1);
        cv64_wr32(ram, TABLE_AT + k * 8, h); cv64_wr32(ram, TABLE_AT + k * 8 + 4, TEXT_AT + hashes[i + 1] * 2);
    }
    for (size_t i = 0; i < text.size(); ++i) cv64_wr16(ram, TEXT_AT + (uint32_t)i * 2, text[i]);
    for (size_t i = 0; i < sizeof(STUB) / 4; ++i) cv64_wr32(ram, STUB_AT + (uint32_t)i * 4, STUB[i]);
    Invalidate(STUB_AT, sizeof(STUB));
}
/* a list of strings read by position: same order, translated where known */
static void PutPool(uint8_t* ram, uint32_t from, uint32_t to, uint32_t room) {
    uint32_t o = to, end = to + room - 4; std::vector<uint16_t> s;
    for (uint32_t a = from; a < from + 0x800; a += 2) {
        uint16_t w = cv64_rd16(ram, a); if (!w) break;
        if (w != 0xFFFF) { s.push_back(w); continue; }
        int f = Find(Hash(s.data(), s.size()));
        if (f >= 0) for (size_t i = (size_t)f; text[i] != 0xFFFF && o < end; ++i, o += 2) cv64_wr16(ram, o, text[i]);
        else for (uint16_t c : s) if (o < end) { cv64_wr16(ram, o, c); o += 2; }
        if (o < end) { cv64_wr16(ram, o, 0xFFFF); o += 2; } s.clear();
    }
    cv64_wr16(ram, o, 0);
}
/* The three functions that receive one of those lists: their first instructions jump to a stub
 * that swaps the list's address (argument a0, or the fifth argument on the stack), runs the
 * replaced instructions and continues after them. */
struct Entry { uint32_t at, stub, orig[4]; int n; bool stack; };
static const Entry LISTS[3] = {
    { 0x8012CE7Cu, 0x80620100u, { 0x04A10002u, 0x00801825u, 0x00002825u, 0 }, 3, false },   /* text_getMessageFromPool */
    { 0x8012D100u, 0x80620180u, { 0x27BDFFC8u, 0xAFB60030u, 0x00C0B025u, 0 }, 3, true },    /* menu words  */
    { 0x8012D2A0u, 0x80620200u, { 0x27BDFFC0u, 0xAFBF0024u, 0xAFB20020u, 0 }, 3, true },    /* item names  */
};
static bool ListHooked(uint8_t* ram, const Entry& e) {
    return cv64_rd32(ram, e.at) == (0x08000000u | ((e.stub >> 2) & 0x3FFFFFFu)) && cv64_rd32(ram, e.at + 4) == 0;
}
static void HookList(uint8_t* ram, const Entry& e) {
    for (int i = 0; i < e.n; ++i) if (cv64_rd32(ram, e.at + i * 4) != e.orig[i]) return;
    uint32_t c[32]; int n = 0; const uint32_t r = e.stack ? 8 : 4;                 /* t0 or a0 */
    if (e.stack) c[n++] = 0x8FA80010u;                                             /* lw t0, 16(sp) */
    c[n++] = 0x3C098017u;                                                          /* lui t1, 0x8017 */
    c[n++] = 0x252ACA80u;                                                          /* addiu t2, t1, items */
    c[n++] = 0x14000003u | (r << 21) | (10u << 16);                                /* bne r, t2, +3 */
    c[n++] = 0x252ACEB8u;                                                          /*  addiu t2, t1, menu */
    c[n++] = 0x3C000000u | (r << 16) | (POOL_ITEMS >> 16);  c[n++] = 0x34000000u | (r << 21) | (r << 16) | (POOL_ITEMS & 0xFFFF);
    c[n++] = 0x14000003u | (r << 21) | (10u << 16);  c[n++] = 0;                   /* bne r, t2, +3; nop */
    c[n++] = 0x3C000000u | (r << 16) | (POOL_MENU >> 16);   c[n++] = 0x34000000u | (r << 21) | (r << 16) | (POOL_MENU & 0xFFFF);
    if (e.stack) c[n++] = 0xAFA80010u;                                             /* sw t0, 16(sp) */
    for (int i = 0; i < e.n; ++i) c[n++] = e.orig[i];
    uint32_t back = e.at + e.n * 4;
    c[n++] = 0x3C190000u | (back >> 16); c[n++] = 0x37390000u | (back & 0xFFFF); c[n++] = 0x03200008u; c[n++] = 0;
    for (int i = 0; i < n; ++i) cv64_wr32(ram, e.stub + i * 4, c[i]);
    Invalidate(e.stub, n * 4);
    cv64_wr32(ram, e.at, 0x08000000u | ((e.stub >> 2) & 0x3FFFFFFu)); cv64_wr32(ram, e.at + 4, 0);   /* j stub; nop */
    Invalidate(e.at, 16);
}
static void PutFont(uint8_t* ram) {
    uint32_t b = cv64_rd32(ram, PTR_FONT); if (!cv64_addr_ok(b, 0x10000) || (b & 3)) return;
    uint32_t tab = b + 0xD760, pix = b + 0xA660;
    if (cv64_rd32(ram, tab + 33 * 4) != ((1432u << 16) | 7u) || cv64_rd32(ram, tab + 34 * 4) != ((1503u << 16) | 1u)) return;   /* not the font */
    uint32_t off = 5600, last = (uint32_t)(glyphs.back().code - 2);
    if (cv64_rd32(ram, tab + last * 4) == ((off + (uint32_t)(glyphs.size() - 1) * 100) << 16)) return;                          /* already there */
    for (const Glyph& g : glyphs) { for (uint32_t i = 0; i < 100; ++i) cv64_wr8(ram, pix + off + i, i < g.size ? g.d[i] : 0); cv64_wr32(ram, tab + (g.code - 2u) * 4, off << 16); off += 100; }
    static int n; if (logOn && n++ < 3) api->Log("translation", "accented letters added to the font at %08X", b);
}
/* The stage name shown on arrival is cut to a width listed per stage (made for the English names). The list comes
 * with the name's overlay, at any address: it is recognised by its 13 values and replaced by wider ones. */
static void StageNameWidths(uint8_t* ram) {
    static const uint16_t EN[14] = { 154, 100, 46, 68, 226, 120, 104, 156, 172, 160, 140, 114, 104, 0 }, PT[14] = { 184, 180, 74, 68, 104, 162, 140, 160, 172, 180, 162, 156, 154, 0 };
    const uint32_t w0 = (154u << 16) | 100u, w1 = (46u << 16) | 68u; const uint32_t* m = (const uint32_t*)ram;
    for (uint32_t i = 0x200000 / 4; i < 0x400000 / 4 - 8; ++i) { if (m[i] != w0 || m[i + 1] != w1) continue;
        uint32_t a = 0x80000000u + i * 4; bool same = true; for (int k = 0; k < 13; ++k) if (cv64_rd16(ram, a + k * 2) != EN[k]) same = false; if (!same) continue;
        for (int k = 0; k < 13; ++k) cv64_wr16(ram, a + k * 2, PT[k]);
        static int n; if (logOn && n++ < 10) api->Log("translation", "stage name widths at %08X", a); return; }
}
/* "Iniciar Jogo" is two pictures side by side, spaced for "Game Start". Data menu (object 0x15): the two rectangles
 * are moved in the menu's file, whose address the object keeps at +0x5C. Title (object 0x0F): the pair's figure
 * moves and "Opcoes" gets its own centre. Only touched while still at the game's values. */
static void StartGameWords(uint8_t* ram) {
    static float titleX = -1000; if (titleX == -1000) { char e[16]; titleX = GetEnvironmentVariableA("CV64_TITLEX", e, sizeof e) ? (float)atof(e) : 0.92f; }
    for (int i = 0; i < 24; ++i) {
        uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; int id = cv64_rd16(ram, o) & 0x7FF;
        if (id == 0x15) {
            uint32_t f = cv64_rd32(ram, o + 0x5C); if (!cv64_addr_ok(f, 0x18000)) continue; f += 0x13410;
            static const int16_t X[10] = { -75, -12, -75, -12, -5, -5, 64, 64, -12, -12 }; static const int D[8] = { 19, 19, 19, 19, 14, 14, 14, 14 };
            bool same = true; for (int k = 0; k < 8; ++k) if ((int16_t)cv64_rd16(ram, f + k * 16) != X[k] || abs((int16_t)cv64_rd16(ram, f + k * 16 + 2)) != 13) same = false;
            if (same) { for (int k = 0; k < 8; ++k) cv64_wr16(ram, f + k * 16, (uint16_t)(int16_t)(X[k] + D[k])); if (logOn) api->Log("translation", "data menu words centred"); }
        } else if (id == 0x0F) {
            uint32_t a = cv64_rd32(ram, o + 0x28), b = cv64_rd32(ram, o + 0x2C); if (!cv64_addr_ok(a, 0xA8) || !cv64_addr_ok(b, 0xA8)) continue;
            if (cv64_rd32(ram, a + 0x34) != 0x06026FD0u || cv64_rd32(ram, b + 0x34) != 0x060270D0u || cv64_rdf(ram, a + 0x40) != 0.0f || cv64_rdf(ram, b + 0x40) != 3.0f) continue;
            cv64_wrf(ram, a + 0x40, titleX); cv64_wrf(ram, b + 0x40, 3.45f); if (logOn) api->Log("translation", "title words centred");
        }
    }
}
static void OnInput(int control, uint32_t*, void*) {
    if (control != 0) return; uint8_t* ram = api->GetRDRAM(); if (!ram) return;
    PutFont(ram); StageNameWidths(ram); StartGameWords(ram);
    if (cv64_rd32(ram, SET_MSG) == ENTRY[0]) for (const Entry& e : LISTS) if (!ListHooked(ram, e)) HookList(ram, e);
    static uint32_t hits; uint32_t h = cv64_rd32(ram, HITS_AT); static int hl; if (logOn && h != hits && hl++ < 20) api->Log("translation", "texts replaced: %u", h); hits = h;
    if (cv64_rd32(ram, SET_MSG) == ENTRY[0] && cv64_rd32(ram, SET_MSG + 4) == ENTRY[1] && cv64_rd32(ram, STUB_AT) == STUB[0]) return;
    if (cv64_rd32(ram, SET_MSG) != 0xAFA7000Cu || cv64_rd32(ram, SET_MSG + 12) != 0xAC850008u || cv64_rd32(ram, SET_MSG + 24) != 0xAC870024u) return;   /* not loaded yet */
    PutData(ram); PutPool(ram, ITEMS, POOL_ITEMS, 0x1800); PutPool(ram, MENU, POOL_MENU, 0x800);
    for (int i = 0; i < 3; ++i) cv64_wr32(ram, SET_MSG + i * 4, ENTRY[i]);
    Invalidate(SET_MSG, 12);
    static int n; if (logOn && n++ < 5) api->Log("translation", "installed: %d texts", (int)hashes.size() / 2);
}
extern "C" __declspec(dllexport) int CV64Mod_Init(const CV64ModAPI* a, const char* dir) {
    api = a; if (a->api_version < CV64_MOD_API_VERSION || !a->exe_is_known_build) return 0;
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\mod.ini", dir); logOn = GetPrivateProfileIntA("Translation", "log", 1, p);
    snprintf(p, sizeof p, "%s\\ptbr.dat", dir); FILE* f = nullptr; if (fopen_s(&f, p, "rb") || !f) { a->Log("translation", "ptbr.dat not found"); return 0; }
    uint32_t h[4] = {}; bool ok = fread(h, 4, 4, f) == 4 && h[0] == 0x52425450u && h[1] < 64 && h[2] < SLOTS * 3 / 4 && h[3] < 400000;
    if (ok) { glyphs.resize(h[1]); static_assert(sizeof(Glyph) == 104, "glyph"); hashes.resize(h[2] * 2); text.resize(h[3]);
        ok = fread(glyphs.data(), 104, h[1], f) == h[1] && fread(hashes.data(), 8, h[2], f) == h[2] && fread(text.data(), 2, h[3], f) == h[3]; }
    fclose(f); if (!ok || glyphs.empty()) { a->Log("translation", "ptbr.dat is damaged"); return 0; }
    a->AddInputCallback(OnInput, nullptr); a->Log("translation", "PT-BR ready (%u texts)", h[2]); return 1;
}
