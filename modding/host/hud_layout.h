/* HUD size and places (included by frames60.h).
 * The game draws its HUD in a 320x240 picture stretched over the window, so on a big screen
 * everything gets big. Here every HUD piece is drawn smaller towards its own corner, and the
 * boss bar goes to the bottom centre. Only the list being drawn is changed, and put back after. */
static volatile int s_winH; static float s_hudUser = 1.0f; static int s_hudBoss = 1;
extern "C" __declspec(dllexport) float CV64ModHost_HudScale(void) {
    if (s_orig) return 1; int h = s_winH; float k = h > 720 ? 720.0f / h : 1.0f; if (k < 0.6f) k = 0.6f; k *= s_hudUser; return k < 0.4f ? 0.4f : k > 1.3f ? 1.3f : k; }
/* Real wide picture. The game films everything in 4:3 and the picture is stretched over the window, so all looked 33% fatter on a
 * 16:9 screen. Its cameras share one table of lenses (0x80092F78, 11 of: fovy, aspect, near, far, scale): with the window's own
 * proportion there, more of the place is seen at the sides and nothing is stretched. The HUD is narrowed by as much. */
static int s_wideOn = 1; static volatile float s_wideAsp = 4.0f / 3.0f;
extern "C" __declspec(dllexport) float CV64ModHost_HudWide(void) { return (4.0f / 3.0f) / s_wideAsp; }
static void WideApply(uint8_t* ram, int w, int h) {
    if (!ram || w < 64 || h < 64) return; float a = s_wideOn ? (float)w / h : 4.0f / 3.0f; if (a < 4.0f / 3.0f) a = 4.0f / 3.0f; if (a > 2.4f) a = 2.4f; float was = s_wideAsp;
    for (uint32_t i = 0; i < 11; ++i) { uint32_t p = 0x80092F78u + i * 0x14 + 4; float v = cv64_rdf(ram, p); if (v != a && (fabsf(v - 4.0f / 3.0f) < 0.002f || v == was)) cv64_wrf(ram, p, a); }
    if (a != was) { s_wideAsp = a; HostLog(nullptr, "wide picture: %dx%d, lens %.3f", w, h, a); } }
static void HudLayoutInit(const char* host) { s_wideOn = s_orig ? s_origShape == 2 : (int)GetPrivateProfileIntA("Window", "wide", 1, host); int p = GetPrivateProfileIntA("Hud", "size", 100, host); s_hudUser = (p < 50 ? 50 : p > 130 ? 130 : p) / 100.0f; s_hudBoss = !s_orig && GetPrivateProfileIntA("Hud", "boss_center", 1, host); }

struct HlUndo { uint32_t at, old; };
static HlUndo s_hlUndo[4096]; static int s_hlN;
static inline void HlPut(uint8_t* ram, uint32_t at, uint32_t v) { if (s_hlN >= 4096) return; uint32_t* p = (uint32_t*)(ram + at); s_hlUndo[s_hlN++] = { at, *p }; *p = v; }
static void HlUndoAll(uint8_t* ram) { while (s_hlN > 0) { --s_hlN; *(uint32_t*)(ram + s_hlUndo[s_hlN].at) = s_hlUndo[s_hlN].old; } }
static uint32_t HlHud(uint8_t* ram) {
    static uint32_t last; auto is = [&](uint32_t a) { return (cv64_rd16(ram, a) & 0x7FF) == 0x129 && (cv64_rd32(ram, a + 0x24) >> 23) == 0x100 && (cv64_rd32(ram, a + 0x70) >> 23) == 0x100; };
    if (last && is(last)) return last; last = 0; for (uint32_t a = 0x80342060u, n = 0; n < 384; ++n, a += 0x74) if (is(a)) { last = a; break; } return last; }
/* the stage name shown on arrival (object 0x213A): its blue band is not a HUD piece, so the text on it keeps the game's own size and place */
static bool HlStageName(uint8_t* ram) { for (uint32_t a = 0x80342060u, n = 0; n < 384; ++n, a += 0x74) if ((cv64_rd16(ram, a) & 0x7FF) == 0x13A && cv64_rd32(ram, a + 0x10)) return true; return false; }
/* corner or edge a piece belongs to; x,y in the HUD's own units (centre 0,0; 320x240) */
static void HlAnchor(float x, float y, bool model, float* ax, float* ay) {
    if (y > 65) { *ax = x < 0 ? -160.0f : 160.0f; *ay = 120.0f; }                                       /* the HUD proper */
    else { *ax = model && x < -85 && x > -105 && y < -85 ? -160.0f : 0.0f; *ay = -120.0f; } }            /* camera label; text boxes shrink as one piece */

static void HudLayout(uint8_t* ram, uint32_t list) {
    s_hlN = 0; if (s_orig && !s_wideOn) return; float k = CV64ModHost_HudScale(), kw = k * CV64ModHost_HudWide(); uint32_t hud = HlHud(ram); if (!hud) return;
    uint32_t par = cv64_rd32(ram, hud + 0x70); if (ram[(par & 0x7FFFFF) ^ 3] & 0xC3) return;          /* paused, hidden or going away */
    auto slot = [&](uint32_t off) { uint32_t m = cv64_rd32(ram, hud + off); return m >= 0x8034EAB8u && m < 0x8034EAB8u + 512 * 0xA8 ? (int)((m - 0x8034EAB8u) / 0xA8) : -1; };
    int boss[3] = { slot(0x28), slot(0x4C), slot(0x50) }; uint32_t tab = list + SCN_MTX, seg[16] = {}, stack[18], pc = list; int sp = 0; bool flat = false; uint8_t done[64] = {};
    struct Rc { uint32_t at; }; static Rc rc[600]; int rn = 0; float bx0 = 1e9f, bx1 = -1e9f, by0 = 1e9f, by1 = -1e9f;
    bool stage = HlStageName(ram);
    auto flush = [&] { if (!rn) return; float cx = (bx0 + bx1) / 2 - 160, cy = 120 - (by0 + by1) / 2, ax, ay; if (stage && cy < -34 && cy > -62) { rn = 0; bx0 = by0 = 1e9f; bx1 = by1 = -1e9f; return; } HlAnchor(cx, cy, false, &ax, &ay); float px = (160 + ax) * 4, py = (120 - ay) * 4;
        for (int i = 0; i < rn; ++i) { uint32_t a = rc[i].at; const uint32_t* w = (const uint32_t*)(ram + a); float v[4] = { (float)(w[0] >> 12 & 0xFFF), (float)(w[0] & 0xFFF), (float)(w[1] >> 12 & 0xFFF), (float)(w[1] & 0xFFF) };
            for (int j = 0; j < 4; ++j) { float o = (j & 1) ? py : px; v[j] = o + (v[j] - o) * ((j & 1) ? k : kw); if (v[j] < 0) v[j] = 0; if (v[j] > 4095) v[j] = 4095; }
            uint32_t d = w[5]; float dx = (int16_t)(d >> 16) / kw, dy = (int16_t)(d & 0xFFFF) / k; if (dx > 32767) dx = 32767; if (dy > 32767) dy = 32767;
            HlPut(ram, a, (w[0] & 0xFF000000) | (uint32_t)(v[0] + 0.5f) << 12 | (uint32_t)(v[1] + 0.5f)); HlPut(ram, a + 4, (w[1] & 0xFF000000) | (uint32_t)(v[2] + 0.5f) << 12 | (uint32_t)(v[3] + 0.5f));
            HlPut(ram, a + 20, (uint32_t)(uint16_t)(int16_t)lrintf(dx) << 16 | (uint16_t)(int16_t)lrintf(dy)); }
        rn = 0; bx0 = by0 = 1e9f; bx1 = by1 = -1e9f; };
    for (int n = 0; n < 60000; ++n) {
        if (pc > 0x7FFFF0) break; const uint32_t* w = (const uint32_t*)(ram + pc); uint32_t w0 = w[0], w1 = w[1], at = pc, op = w0 >> 24; pc += 8;
        auto res = [&](uint32_t a) { return (seg[a >> 24 & 15] + (a & 0xFFFFFF)) & 0x7FFFFF; };
        if (op == 0xDB && (w0 >> 16 & 0xFF) == 6) seg[(w0 & 0xFFFF) >> 2 & 15] = w1 & 0x1FFFFFFF;
        else if (op == 0xDE) { if (!(w0 >> 16 & 0xFF)) { if (sp >= 18) break; stack[sp++] = pc; } pc = res(w1); }
        else if (op == 0xDF) { if (!sp) break; pc = stack[--sp]; }
        else if (op == 0xDA) {
            uint32_t m = res(w1); int id = m >= tab && m < tab + 512 * 64 ? (int)((m - tab) / 64) : -1; bool proj = ((w0 ^ 1) & 4) != 0; flush();
            if (proj) { const uint32_t* q = (const uint32_t*)(ram + m); flat = id > 1 && fabsf(MtxGet(q, 3)) + fabsf(MtxGet(q, 7)) + fabsf(MtxGet(q, 11)) < 0.01f && fabsf(MtxGet(q, 0) - 0.00625f) < 0.0004f; continue; }
            if (!flat || id < 0 || (done[id >> 3] >> (id & 7) & 1)) continue; done[id >> 3] |= 1 << (id & 7);
            const uint32_t* q = (const uint32_t*)(ram + m); float x = MtxGet(q, 12), y = MtxGet(q, 13); if (fabsf(x) + fabsf(y) < 0.5f) continue;       /* text: moved by its rectangles */
            float kx = kw, nx, ny; if (s_hudBoss && (id == boss[0] || id == boss[1] || id == boss[2])) { kx = min(1.5f, (160.0f - 102.0f * kw) / 58.0f);   /* up to the camera label */ nx = (x - 75.0f) * kx; ny = -120.0f + (y + 120.0f) * k; }
            else { float ax, ay; HlAnchor(x, y, true, &ax, &ay); nx = ax + (x - ax) * kw; ny = ay + (y - ay) * k; }
            uint32_t t[16]; memcpy(t, q, 64); for (int r = 0; r < 3; ++r) { MtxPut(t, r * 4, MtxGet(q, r * 4) * kx); MtxPut(t, r * 4 + 1, MtxGet(q, r * 4 + 1) * k); } MtxPut(t, 12, nx); MtxPut(t, 13, ny);
            for (int i = 0; i < 16; ++i) if (t[i] != q[i]) HlPut(ram, m + i * 4, t[i]);
        } else if ((op == 0xE4 || op == 0xE5)) {
            if (flat && rn < 600) { rc[rn++].at = at; float x1 = (w0 >> 12 & 0xFFF) / 4.0f, y1 = (w0 & 0xFFF) / 4.0f, x0 = (w1 >> 12 & 0xFFF) / 4.0f, y0 = (w1 & 0xFFF) / 4.0f; if (x0 < bx0) bx0 = x0; if (x1 > bx1) bx1 = x1; if (y0 < by0) by0 = y0; if (y1 > by1) by1 = y1; }
            pc += 16; }
    }
    flush();
}
