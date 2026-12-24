/*
 * skip_cutscenes - more ways to skip cutscenes in CV64_Recomp.exe
 *
 * Castlevania 64 already lets you skip most cutscenes with START: while a
 * cutscene runs, cutsceneMgr_loop() sets Cutscene.skip_cutscene = TRUE when
 * START is pressed (not for cutscenes 1 and 2, the opening and title), and the
 * cutscene then ends through its own code. This mod triggers exactly that same
 * flag, so the game finishes the cutscene the same way it does for START:
 *   - with extra buttons (configurable), and
 *   - automatically, if auto_skip=1.
 * Addresses from the CV64 decompilation (github.com/k64ret/cv64):
 *   ptr_cutsceneMgr 0x800D5F00, sys 0x80363AB8 (cutscene_ID +0x26440,
 *   cutscene_flags +0x26448), cutscene_settings 0x8016B5C0.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "../../host/cv64_mod_api.h"

static const uint32_t ADDR_PTR_CUTSCENE_MGR = 0x800D5F00;
static const uint32_t ADDR_SYS_CUTSCENE_ID = 0x80389EF8;
static const uint32_t ADDR_SYS_CUTSCENE_FLAGS = 0x80389F00;
static const uint32_t ADDR_CUTSCENE_SETTINGS = 0x8016B5C0;   /* cutscene_parameters[61], 10 bytes each */
static const uint32_t NUM_CUTSCENES = 61;
static const uint32_t CUTSCENE_FLAG_PLAYING = 1u << 0;

/* cutsceneMgr object */
static const uint32_t MGR_CUR_FUNC0 = 0x09;     /* header.current_function[0].function (u8); [i] at +2*i */
static const uint32_t MGR_CUTSCENE_INDEX = 0x44; /* u32, 1-based index into cutscene_settings */
static const uint32_t MGR_CUTSCENE_OBJ = 0x48;  /* Cutscene* */
static const uint8_t  MGR_FUNC_LOOP = 3;        /* CUTSCENEMGR_LOOP */
/* Cutscene object */
static const uint32_t CS_SKIP = 0x70;           /* u8 skip_cutscene */

static const CV64ModAPI* api;

static struct {
    uint32_t skip_buttons;   /* extra N64 buttons that skip (START already does) */
    int auto_skip;
    int auto_skip_delay;     /* polls to wait before auto-skipping */
    int log_ids;
} cfg;

static struct {
    uint32_t prev_keys;
    uint32_t last_id;
    int frames_in_cutscene;
    bool skipped;
    bool hold_buttons;       /* keep the skip buttons from reaching the game until released */
} st;

static uint32_t ParseButtons(const char* s) {
    uint32_t m = 0;
    char buf[256];
    strncpy_s(buf, s, _TRUNCATE);
    char* ctx = nullptr;
    for (char* t = strtok_s(buf, ", ", &ctx); t; t = strtok_s(nullptr, ", ", &ctx)) {
        if (!_stricmp(t, "A")) m |= CV64_BTN_A;
        else if (!_stricmp(t, "B")) m |= CV64_BTN_B;
        else if (!_stricmp(t, "Z")) m |= CV64_BTN_Z;
        else if (!_stricmp(t, "L")) m |= CV64_BTN_L;
        else if (!_stricmp(t, "R")) m |= CV64_BTN_R;
        else if (!_stricmp(t, "START")) m |= CV64_BTN_START;
        else if (!_stricmp(t, "C_UP")) m |= CV64_BTN_U_C;
        else if (!_stricmp(t, "C_DOWN")) m |= CV64_BTN_D_C;
        else if (!_stricmp(t, "C_LEFT")) m |= CV64_BTN_L_C;
        else if (!_stricmp(t, "C_RIGHT")) m |= CV64_BTN_R_C;
    }
    return m;
}

/* Returns the Cutscene object address if a skippable cutscene is in its main loop, else 0.
 * *why tells which check failed (for the log). */
static uint32_t SkippableCutscene(uint8_t* ram, uint32_t* outId, char* why, size_t whyLen) {
    uint32_t id = cv64_rd32(ram, ADDR_SYS_CUTSCENE_ID);
    *outId = id;
    why[0] = 0;
    if (id <= 2 || id == 0xFFFFFFFFu) { snprintf(why, whyLen, "id %u not skippable", id); return 0; }
    uint32_t flags = cv64_rd32(ram, ADDR_SYS_CUTSCENE_FLAGS);
    if (!(flags & CUTSCENE_FLAG_PLAYING)) { snprintf(why, whyLen, "flags %08X: not playing", flags); return 0; }
    uint32_t mgr = cv64_rd32(ram, ADDR_PTR_CUTSCENE_MGR);
    if (!cv64_addr_ok(mgr, 0x74)) { snprintf(why, whyLen, "cutsceneMgr ptr %08X invalid", mgr); return 0; }
    /* ENTER() runs current_function[function_info_ID + 1]; at rest function_info_ID is -1 */
    int16_t level = (int16_t)cv64_rd16(ram, mgr + 0x0E) + 1;
    if (level < 0 || level > 2) level = 0;
    uint8_t func = cv64_rd8(ram, mgr + MGR_CUR_FUNC0 + 2 * (uint32_t)level);
    uint32_t index = cv64_rd32(ram, mgr + MGR_CUTSCENE_INDEX);
    uint32_t obj = cv64_rd32(ram, mgr + MGR_CUTSCENE_OBJ);
    if (func != MGR_FUNC_LOOP) {
        snprintf(why, whyLen, "mgr %08X func %u (hdr %08X %08X %08X) index %u obj %08X", mgr, func,
                 cv64_rd32(ram, mgr), cv64_rd32(ram, mgr + 4), cv64_rd32(ram, mgr + 8), index, obj);
        return 0;
    }
    if (index == 0 || index > NUM_CUTSCENES) { snprintf(why, whyLen, "mgr index %u invalid", index); return 0; }
    if (!cv64_addr_ok(obj, 0x74)) { snprintf(why, whyLen, "cutscene obj %08X invalid", obj); return 0; }
    uint16_t expectedObjId = cv64_rd16(ram, ADDR_CUTSCENE_SETTINGS + (index - 1) * 10);
    uint16_t objId = cv64_rd16(ram, obj);
    if ((objId & 0x7FF) != (expectedObjId & 0x7FF)) {
        snprintf(why, whyLen, "obj id %04X != settings id %04X (index %u)", objId, expectedObjId, index);
        return 0;
    }
    return obj;
}

static void OnInput(int control, uint32_t* keys, void*) {
    if (control != 0) return;
    uint8_t* ram = api->GetRDRAM();
    if (!ram) return;

    uint32_t v = *keys;
    uint32_t pressed = v & ~st.prev_keys;
    st.prev_keys = v;

    uint32_t id = 0;
    char why[160];
    uint32_t obj = SkippableCutscene(ram, &id, why, sizeof(why));
    if (id > 2 && id != 0xFFFFFFFFu && !obj && !st.skipped && (pressed & (cfg.skip_buttons | CV64_BTN_START)))
        api->Log("skip_cutscenes", "cutscene %u: button pressed but not skippable now: %s", id, why);

    if (id != st.last_id) {
        if (cfg.log_ids && id) api->Log("skip_cutscenes", "cutscene %u started", id);
        st.last_id = id;
        st.frames_in_cutscene = 0;
        st.skipped = false;
    }

    if (obj && !st.skipped) {
        st.frames_in_cutscene++;
        bool byButton = (pressed & cfg.skip_buttons) != 0;
        bool byAuto = cfg.auto_skip && st.frames_in_cutscene >= cfg.auto_skip_delay;
        if (byButton || byAuto) {
            cv64_wr8(ram, obj + CS_SKIP, 1);
            st.skipped = true;
            st.hold_buttons = byButton;
            api->Log("skip_cutscenes", "skipped cutscene %u (%s)", id, byButton ? "button" : "auto");
        }
    }

    /* Don't let the button used to skip also act in gameplay (e.g. A = jump) */
    if (st.hold_buttons) {
        if (v & cfg.skip_buttons) *keys = v & ~cfg.skip_buttons;
        else st.hold_buttons = false;
    }
}

extern "C" __declspec(dllexport) int CV64Mod_Init(const CV64ModAPI* a, const char* dir) {
    api = a;
    if (a->api_version < CV64_MOD_API_VERSION) return 0;
    char ini[MAX_PATH], buf[256];
    snprintf(ini, sizeof(ini), "%s\\mod.ini", dir);
    GetPrivateProfileStringA("Skip", "skip_buttons", "B", buf, sizeof(buf), ini);
    cfg.skip_buttons = ParseButtons(buf);
    cfg.auto_skip = GetPrivateProfileIntA("Skip", "auto_skip", 0, ini);
    cfg.auto_skip_delay = GetPrivateProfileIntA("Skip", "auto_skip_delay_frames", 15, ini);
    cfg.log_ids = GetPrivateProfileIntA("Skip", "log_cutscene_ids", 1, ini);
    a->AddInputCallback(OnInput, nullptr);
    a->Log("skip_cutscenes", "ready (extra buttons mask %04X, auto skip %s)", cfg.skip_buttons, cfg.auto_skip ? "on" : "off");
    return 1;
}
