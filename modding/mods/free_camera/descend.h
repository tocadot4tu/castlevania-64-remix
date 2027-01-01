/* Safe way down (included by ledge.h). Walking slowly at an edge, the use button makes the character turn around, kneel, let
 * himself down until he hangs by the hands, and drop the short way that is left. It is the game's own "climb up" played
 * backwards (the frames were measured on each character, descend_data.h) and then its own ledge state (player state 7), so the
 * hanging and the landing are the original ones. Only where there is safe floor close below. */
struct DsF { uint8_t kf, ip, is; float fwd, up; };      /* one frame of the climb: keyframe, step, steps; from the edge */
#include "descend_data.h"
static struct { int on; float maxDrop, hang; } dcfg;
static struct { int phase; LONGLONG t0; uint32_t obj, pd, m; float ex, ey, ez, nx, nz, floor; int16_t yaw, yaw0; float sf, ss; bool low; } ds;   /* sf, ss: where he starts, out of and along the edge */
static volatile LONG s_descHint;
/* 0x80 and up: the game kills on touch (pits, lava); 0x19, 0x1A: water, he would sink */
static bool DsDeadly() { return (s_lgHit & 0x80) || s_lgHit == 0x19 || s_lgHit == 0x1A; }
static float DsHang() { return s_char == 1 ? 15.0f : 20.0f; }
static float DsTime() { LARGE_INTEGER n, f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f); return (float)((double)(n.QuadPart - ds.t0) / f.QuadPart); }
static void DsStamp() { LARGE_INTEGER n; QueryPerformanceCounter(&n); ds.t0 = n.QuadPart; }
/* where the floor at height y ends along (dx, dz); -1 = it does not within reach */
static float DsEdge(float x, float y, float z, float dx, float dz, float reach) {
    for (float l = 0; l <= reach; l += 0.5f) if (LgFloor(x + dx * l, z + dz * l, y + 6) < y - 8) { float a = l - 0.5f, b = l; if (l == 0) return -1; for (int i = 0; i < 5; ++i) { float c = (a + b) / 2; if (LgFloor(x + dx * c, z + dz * c, y + 6) < y - 8) b = c; else a = c; } return a; } return -1;
}
/* an edge ahead of p along (dx, dz) he can go down from; fills ds.e*, ds.n*, ds.floor. LgCollect (with walls) first */
static bool DsFind(uint8_t* ram, const float* p, float dx, float dz, float R, const char** why) {
    float l = DsEdge(p[0], p[1], p[2], dx, dz, 15); *why = "no edge"; if (l < 0) return false; float sx = -dz, sz = dx;
    float a = DsEdge(p[0] + sx * 3, p[1], p[2] + sz * 3, dx, dz, 26), b = DsEdge(p[0] - sx * 3, p[1], p[2] - sz * 3, dx, dz, 26); *why = "corner"; if (a < 0 || b < 0) return false;
    float tx = sx * 6 + dx * (a - b), tz = sz * 6 + dz * (a - b), tl = sqrtf(tx * tx + tz * tz), nx = tz / tl, nz = -tx / tl; if (nx * dx + nz * dz < 0) { nx = -nx; nz = -nz; } if (nx * dx + nz * dz < 0.35f || fabsf((a + b) / 2 - l) > 1.5f) return false;
    const float bx = p[0] + dx * l, bz = p[2] + dz * l, by = LgFloor(p[0] + dx * (l - 0.3f), p[2] + dz * (l - 0.3f), p[1] + 6); const char* first = nullptr; float lmin = 13, lmax = DsHang() + 3; { static float o[2]; static int e = -1; if (e < 0) { char b[24]; e = GetEnvironmentVariableA("CV64_DESCLOW", b, 24) && sscanf(b, "%f,%f", o, o + 1) == 2; } if (e) { lmin = o[0]; lmax = o[1]; } }
    for (int i = 0; i < 11; ++i) {   /* right here, or a little to one side when the floor below is narrower */
        float o = (float)((i + 1) / 2 * 2) * (i & 1 ? 1 : -1), ex = bx - nz * o, ez = bz + nx * o, hx = ex + nx * R, hz = ez + nz * R; if (!first && i) first = *why;
        if (i && (fabsf(LgFloor(ex - nx * 1.2f, ez - nz * 1.2f, by + 6) - by) > 1.5f || LgFloor(ex + nx * 1.2f, ez + nz * 1.2f, by + 6) > by - 8)) continue;
        float f = LgFloor(hx, hz, by - 4); bool dead = DsDeadly(); for (int k = -1; k <= 1; k += 2) { f = min(f, LgFloor(hx - nz * k * 3, hz + nx * k * 3, by - 4)); dead |= DsDeadly(); }
        *why = "deadly floor"; if (dead) continue;
        *why = "too deep"; if (f < by - dcfg.maxDrop) continue; bool low = f > by - lmax; if (low) { *why = "small step"; if (f > by - lmin) continue; float g = LgFloor(hx + nx * 6, hz + nz * 6, by - 4); if (g < f - 6 || DsDeadly()) continue; }   /* low step: he hops off it instead, and needs room in front */
        float A[3] = { ex - nx * 2, by + 9, ez - nz * 2 }, B[3] = { hx + nx * 2, by + 9, hz + nz * 2 }, C[3] = { hx, by + 9, hz }, D[3] = { hx, f + 2, hz }; *why = "blocked"; if (LgCross(A, B) || LgCross(C, D)) continue;
        ds.ex = ex; ds.ez = ez; ds.ey = by; ds.nx = nx; ds.nz = nz; ds.floor = f; ds.low = low; *why = "ok"; return true; }
    *why = first ? first : *why; return false;
}
static uint32_t DsObject(uint8_t* ram, uint32_t m, uint32_t pd) {
    static uint32_t o; if (o && cv64_rd32(ram, o + 0x24) == m && cv64_rd32(ram, o + 0x28) == pd) return o;
    for (int i = 0; i < 384; ++i) { uint32_t q = 0x80342060u + (uint32_t)i * 0x74u; if (cv64_rd16(ram, q) && cv64_rd32(ram, q + 0x24) == m && cv64_rd32(ram, q + 0x28) == pd) return o = q; } return o = 0;
}
static void DsState(uint8_t* ram, int sub) { cv64_wr16(ram, ds.obj + 8, 7); cv64_wr16(ram, ds.obj + 10, (uint16_t)sub); cv64_wr16(ram, ds.obj + 12, 0); }
static void DsEnd(uint8_t* ram, const char* why) {
    float p[3], v[3]; bool k = LgPlayer(ram, p, v); api->Log("free_camera", "descend: %s (state %04X) at (%.0f, %.0f, %.0f), life %d, flags %08X %08X, damage %d type %d, floor %04X", why, cv64_rd16(ram, ds.obj + 8), k ? p[0] : 0, k ? p[1] : 0, k ? p[2] : 0, (int16_t)cv64_rd16(ram, 0x80389C3Eu), cv64_rd32(ram, ds.pd + 4), cv64_rd32(ram, ds.pd + 0x48), (int16_t)cv64_rd16(ram, cv64_rd32(ram, ds.pd + 0x44) + 0x44), ram[(cv64_rd32(ram, ds.pd + 0x44) + 0x4B) & 0x7FFFFF ^ 3], cv64_rd16(ram, ds.pd + 0xA0)); ds.phase = 0; s_descOn = false;
    if (cv64_addr_ok(ds.pd, 0xA4)) cv64_wr32(ram, ds.pd + 0x48, cv64_rd32(ram, ds.pd + 0x48) & ~0x83000000u);   /* never leave him held in the air */
}
/* where the game itself shall hang him (the climb uses the same fields for something else) */
static void DsTarget(uint8_t* ram, uint32_t pd, float R) { cv64_wrf(ram, pd + 0x54, ds.ex + ds.nx * R); cv64_wrf(ram, pd + 0x58, ds.ey - DsHang()); cv64_wrf(ram, pd + 0x5C, ds.ez + ds.nz * R); cv64_wr32(ram, pd + 0x60, (uint32_t)(int32_t)ds.yaw); cv64_wr32(ram, pd + 0x98, 0); }
static void DsBegin(uint8_t* ram, uint32_t pd, uint32_t m, float R) {
    ds.pd = pd; ds.m = m; ds.yaw0 = (int16_t)cv64_rd16(ram, m + MODEL_YAW); ds.yaw = (int16_t)lroundf(atan2f(ds.nz, -ds.nx) * 32768.0f / 3.14159265f); s_descOn = true; ds.phase = 1; DsStamp();
    { float X = cv64_rdf(ram, m + 0x40) - ds.ex, Z = cv64_rdf(ram, m + 0x48) - ds.ez; ds.sf = X * ds.nx + Z * ds.nz; ds.ss = -X * ds.nz + Z * ds.nx; } if (!ds.low) DsTarget(ram, pd, R);
    if (!ds.low) for (int i = 0; i < 3; ++i) cv64_wrf(ram, pd + 0x74 + i * 4, 0);
    api->Log("free_camera", "descend: edge (%.1f, %.1f, %.1f) out (%.2f, %.2f), floor %.1f, drop %.1f%s", ds.ex, ds.ey, ds.ez, ds.nx, ds.nz, ds.floor, ds.ey - ds.floor, ds.low ? " (hop)" : "");
    { char e[8]; if (GetEnvironmentVariableA("CV64_DESCTEST", e, 8)) for (float y = ds.ey + 200; y > -1e8f;) { y = LgFloor(ds.ex + ds.nx * R, ds.ez + ds.nz * R, y - 0.5f); api->Log("free_camera", "descend: surface %.1f kind %02X", y, s_lgHit); } }
}
static void DescendUpdate(uint8_t* ram, uint32_t* keys) {
    static int rec = -1; if (rec < 0) { char e[8]; rec = GetEnvironmentVariableA("CV64_DESCREC", e, 8) ? atoi(e) : 0; }
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0xA4) ? cv64_rd32(ram, pd + PD_MODEL) : 0, par = m ? cv64_rd32(ram, pd + 0x44) : 0;
    if (!dcfg.on || !cv64_addr_ok(m, 0x60) || !cv64_addr_ok(par, 0x28)) { if (ds.phase) { ds.phase = 0; s_descOn = false; } s_descHint = 0; return; }
    float R = cv64_rdf(ram, par + 0x14);
    if (ds.phase) {
        s_descHint = 0; if (pd != ds.pd || m != ds.m) { DsEnd(ram, "stopped"); return; } int st_ = cv64_rd16(ram, ds.obj + 8) & 0xFF; float t = DsTime();
        if (ds.phase == 1 && ds.low) { ds.phase = 5; DsStamp(); return; } if (ds.phase == 1) { ds.phase = rec ? 3 : 2; DsState(ram, rec ? 0 : 5); DsStamp(); t = 0; st_ = 7; if (rec) for (int i = 0; i < 3; ++i) cv64_wrf(ram, m + 0x40 + i * 4, cv64_rdf(ram, pd + 0x54 + i * 4)); }
        if (ds.phase == 5) {   /* low step: face the edge, then the game's own jump kept short, just over the edge */
            *keys = 0; float f = (cv64_rdf(ram, m + 0x40) - ds.ex) * ds.nx + (cv64_rdf(ram, m + 0x48) - ds.ez) * ds.nz, k = min(1.0f, t / 0.14f); static bool air, first; int16_t out = (int16_t)(ds.yaw + 0x8000);
            if (t < 0.14f) { air = false; first = true; cv64_wr16(ram, m + MODEL_YAW, (uint16_t)(int16_t)(ds.yaw0 + (int)lroundf((int16_t)(out - ds.yaw0) * k))); return; }
            float vy = cv64_rdf(ram, pd + 0x78); static int tr = -1; if (tr < 0) { char e[8]; tr = GetEnvironmentVariableA("CV64_DESCTEST", e, 8) ? 1 : 0; } if (tr) api->Log("free_camera", "hop: state %04X %04X f %.2f y %.2f v (%.2f, %.2f, %.2f) g %.3f", cv64_rd16(ram, ds.obj + 8), cv64_rd16(ram, ds.obj + 10), f, cv64_rdf(ram, m + 0x44) - ds.ey, cv64_rdf(ram, pd + 0x74), vy, cv64_rdf(ram, pd + 0x7C), cv64_rdf(ram, pd + 0x84));
            if (!air) { if (st_ == 3 && vy > 0.1f) air = true; else { if (t > 0.9f || (st_ != 1 && st_ != 6 && st_ != 3)) { DsEnd(ram, "no hop"); return; } if ((int)((t - 0.14f) / 0.08f) % 2 == 0) *keys |= CV64_BTN_A; return; } }
            if (st_ != 3 && st_ != 8) { DsEnd(ram, "hopped"); return; } if (t > 3) { DsEnd(ram, "too long in the air"); return; }
            static LONGLONG q0; static bool own; LARGE_INTEGER n, fr; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&fr); if (first) { first = false; own = true; q0 = n.QuadPart; }
            const float G = 228, V = 57; float a = (float)((double)(n.QuadPart - q0) / fr.QuadPart), y = V * a - G * a * a / 2, w = max(32.0f, (R + 1 - ds.sf) / 0.45f), e = min(R + 6, ds.sf + w * a), side = ds.ss; cv64_wr16(ram, m + MODEL_YAW, (uint16_t)out);   /* the arc is ours until he is past the edge */
            if (own) { cv64_wrf(ram, m + 0x40, ds.ex + ds.nx * e - ds.nz * side); cv64_wrf(ram, m + 0x44, ds.ey + y); cv64_wrf(ram, m + 0x48, ds.ez + ds.nz * e + ds.nx * side); float s_ = (V - G * a) / 30; cv64_wrf(ram, pd + 0x78, y < -2 ? s_ : max(0.2f, s_)); if (y < -2) own = false; }
            cv64_wrf(ram, pd + 0x74, 0); cv64_wrf(ram, pd + 0x7C, 0); return; }
        auto hold = [&] { cv64_wr32(ram, pd + 0x48, cv64_rd32(ram, pd + 0x48) | 0x83000000u); };   /* 0x80000000: the state is not left on its own (floor under the feet) */
        if (ds.phase == 2) {   /* turn his back to the drop on the way to the edge, then the climb backwards */
            hold(); *keys = 0; if (st_ != 7) { DsEnd(ram, "interrupted"); return; } const bool c = s_char == 1; const DsF* T = c ? DS_C : DS_R; const int n = c ? (int)(sizeof DS_C / sizeof *DS_C) : (int)(sizeof DS_R / sizeof *DS_R); const float TURN = 0.30f; float f = 0, y = 0, k = min(1.0f, t / TURN); k = k * k * (3 - 2 * k);
            int i = t < TURN ? n - 1 : n - 1 - (int)((t - TURN) * 32.0f); if (i < 0) { ds.phase = 3; DsTarget(ram, pd, R); DsState(ram, 0); DsStamp(); return; } f = T[i].fwd; y = min(0.0f, T[i].up); if (t < TURN) f = ds.sf + (f - ds.sf) * k; float side = ds.ss * (1 - k);
            cv64_wrf(ram, m + 0x40, ds.ex + ds.nx * f - ds.nz * side); cv64_wrf(ram, m + 0x44, ds.ey + y); cv64_wrf(ram, m + 0x48, ds.ez + ds.nz * f + ds.nx * side); int16_t yw = (int16_t)(ds.yaw0 + (int)lroundf((int16_t)(ds.yaw - ds.yaw0) * k)); cv64_wr16(ram, m + MODEL_YAW, (uint16_t)yw);
            for (int q = 0; q < 3; ++q) cv64_wrf(ram, pd + 0x74 + q * 4, 0); if ((cv64_rd16(ram, ds.obj + 10) & 0xFF) != 5) DsState(ram, 5);
            const uint32_t* P = c ? DS_CP : DS_RP; cv64_wr32(ram, pd + 0x14, 0x08001000u | T[i].kf); cv64_wr32(ram, pd + 0x18, (uint32_t)T[i].ip << 24 | (uint32_t)T[i].is << 16 | 0x1000u); cv64_wr32(ram, pd + 0x1C, P[0]); cv64_wr32(ram, pd + 0x20, P[1]); cv64_wr32(ram, pd + 0x24, 0); ram[(pd + 0x3C) & 0x7FFFFF ^ 3] = 0; return; }
        if (ds.phase == 3) { hold(); *keys = 0; if (st_ != 7) { DsEnd(ram, "let go early"); return; }
            if (rec) { if (t > 1.2f && t < 1.6f) *keys = cv64_keys_set_xy(*keys, 0, 80); uint32_t sl = pd + 0x14 + ((ram[(pd + 0x3C) & 0x7FFFFF ^ 3] & 1) ? 0x14 : 0); auto B = [&](uint32_t a) { return (int)ram[a & 0x7FFFFF ^ 3]; };
                api->Log("free_camera", "DREC %d %d %d %.3f %.3f sub %d | %08X %08X %08X %08X %08X blend %02X %d %d dmg %08X %08X", B(sl + 3), B(sl + 4), B(sl + 5), (cv64_rdf(ram, m + 0x40) - ds.ex) * ds.nx + (cv64_rdf(ram, m + 0x48) - ds.ez) * ds.nz, cv64_rdf(ram, m + 0x44) - ds.ey, cv64_rd16(ram, ds.obj + 10) & 0xFF,
                    cv64_rd32(ram, sl), cv64_rd32(ram, sl + 4), cv64_rd32(ram, sl + 8), cv64_rd32(ram, sl + 12), cv64_rd32(ram, sl + 16), B(pd + 0x3C), B(pd + 0x3D), B(pd + 0x3E), cv64_rd32(ram, pd + 4), cv64_rd32(ram, pd + 0x48)); if (t > 4) DsEnd(ram, "recorded"); return; }
            if (t > dcfg.hang && !rec) { ds.phase = 4; DsStamp(); cv64_wr32(ram, pd + 0x48, cv64_rd32(ram, pd + 0x48) & ~0xA3000000u); } return; }
        if (ds.phase == 4) { *keys = 0; float y = cv64_rdf(ram, m + 0x44); if (st_ == 8 || st_ == 7 || st_ == 3) { if (t > 4) DsEnd(ram, "too long in the air"); return; } (void)y; DsEnd(ram, "landed"); }
        return;
    }
    s_descHint = 0; if (DoorOpening(ram) || st.dodgeStart || sp.on || cv64_rd16(ram, ADDR_SYS_CURRENT_MENU) || cv64_rd16(ram, 0x80389CCEu) || (cv64_rd32(ram, ADDR_SYS_CUTSCENE_FLAGS) & 1)) return;
    int sx = cv64_keys_get_x(*keys), sy = cv64_keys_get_y(*keys); float mg = sqrtf((float)(sx * sx + sy * sy)); bool slow = ledge.key && (GetAsyncKeyState(ledge.key) & 0x8000) && GameHasFocus();
    if (InputStyle() != 4) { PadNow pn; if (PadState(&pn) && mg > 4 && mg < 50) slow = true; } static int force = -1; if (force < 0) { char e[8]; force = GetEnvironmentVariableA("CV64_DESCTEST", e, 8) ? atoi(e) : 0; } bool trace = force == 3; if (force && !trace) slow = true; if (!slow) return;
    float p[3], v[3]; if (!LgPlayer(ram, p, v) || fabsf(v[1]) > 0.2f) return; float dx, dz;
    if (mg > 4) { float yaw = s_mmYaw * DEG, ux = sx / mg, uy = sy / mg; dx = cosf(yaw) * ux - sinf(yaw) * uy; dz = -sinf(yaw) * ux - cosf(yaw) * uy; } else { float a = (int16_t)cv64_rd16(ram, m + MODEL_YAW) * 3.14159265f / 32768.0f; dx = cosf(a); dz = -sinf(a); }
    if (force && !trace) { char e[32]; if (GetEnvironmentVariableA("CV64_DESCDIR", e, 32)) sscanf(e, "%f,%f", &dx, &dz); }
    if (force) { static int seen = -1; int mp = cv64_rd16(ram, 0x80389C90u); if (mp != seen) { seen = mp; LgCollect(ram, p[0], p[2], 1e6f); int c[256] = {}; for (int i = 0; i < s_lgN; ++i) c[s_lgT[i].v]++; char b[400]; int l = 0; for (int i = 0; i < 256 && l < 380; ++i) if (c[i]) l += sprintf(b + l, " %02X:%d", i, c[i]); api->Log("free_camera", "descend: map %d floor kinds%s", mp, b); } }
    s_lgWalls = true; LgCollect(ram, p[0], p[2], 40.0f); s_lgWalls = false; if (fabsf(LgFloor(p[0], p[2], p[1] + 6) - p[1]) > 3) return;
    const char* why; bool ok = DsFind(ram, p, dx, dz, R, &why); static const char* last; if (why != last && force) api->Log("free_camera", "descend: %s at (%.0f, %.0f, %.0f) dir (%.2f, %.2f)", why, p[0], p[1], p[2], dx, dz); last = why; if (!ok) return;
    for (int i = 0; i < 384; ++i) { uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(ram, o) & 0x7FF) != 0x27) continue; uint32_t q = cv64_rd32(ram, o + 0x24); if (!cv64_addr_ok(q, 0x50)) continue;   /* an item at hand keeps the button */
        float x = cv64_rdf(ram, q + 0x40) - p[0], y = cv64_rdf(ram, q + 0x44) - p[1], z = cv64_rdf(ram, q + 0x48) - p[2]; if (x * x + z * z < 22 * 22 && fabsf(y) < 20) { if (trace) api->Log("free_camera", "descend: item %08X at (%.0f, %.0f, %.0f)", cv64_rd32(ram, o), x, y, z); return; } }
    ds.obj = DsObject(ram, m, pd); if (!ds.obj) return; int s = cv64_rd16(ram, ds.obj + 8) & 0xFF; if (trace) api->Log("free_camera", "descend: state %d keys %08X", s, *keys); if (s != 1 && s != 6) return; s_descHint = 1;
    static bool was; bool use = (*keys & CV64_BTN_R_C) != 0, go = use && !was; was = use; if (use) *keys &= ~(CV64_BTN_R_C | CV64_BTN_L_C | CV64_BTN_B); static ULONGLONG fa; if (force == 2 && GetTickCount64() - fa > 4500) { fa = GetTickCount64(); go = true; } if (go) DsBegin(ram, pd, m, R);
}
/* "E  Descer": over the bottom of the screen while he stands at an edge he can climb down */
static void DrawDescendHint(int W, int H) {
    static unsigned tex; static int tw, th, seen = -1, seenH; static float a; static ULONGLONG lt; ULONGLONG n = GetTickCount64(); float dt = lt ? (n - lt) * 0.001f : 0; lt = n; if (dt > 0.1f) dt = 0.1f;
    a += (s_descHint && s_meterShow && W > 0 && H > 0 ? dt / 0.15f : -dt / 0.2f); if (a > 1) a = 1; if (a <= 0) { a = 0; return; } HudBarInit(); if (!TutShader()) return; GlKeep keep(W, H); int st_ = InputStyle();
    if (st_ != seen || H != seenH) { seen = st_; seenH = H; std::wstring b = st_ != 4 ? PadAct("use") : L"{" + TutKey(TutBind(9, 'E')) + L"}"; std::swap(tex, s_tutTex); std::swap(tw, s_tutW); std::swap(th, s_tutH); TutPaint(b + (mm.pt ? L" Descer" : L" Climb down"), (int)(H * 0.8f), false); std::swap(tex, s_tutTex); std::swap(tw, s_tutW); std::swap(th, s_tutH); }
    if (!tw) return; pglUseProgram(s_tutProg); pglUniform4f(s_tutLoc, 1, 1, 1, a * a * (3 - 2 * a)); glBindTexture(GL_TEXTURE_2D, tex); float x0 = floorf((W - tw) / 2.0f), y0 = floorf(H * 0.20f); OvQuad(W, H, x0, y0, x0 + tw, y0 + th, 0, 1, 1, 0);
}
