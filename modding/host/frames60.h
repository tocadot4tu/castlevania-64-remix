/* Smooth picture (included by cv64_modhost.cpp).
 * The game builds a new scene every second refresh (30/s) and each one is shown twice.
 * Every scene keeps its positions in a table of 512 matrices (one slot per camera, bone or
 * piece) and the previous scene's table stays intact in the other buffer. So each scene is
 * drawn twice: first halfway between the previous scene and the new one, then as it is.
 * The game's logic is not touched: same speed, same jumps, 60 pictures per second. */
static const uintptr_t RVA_CORE_GFX_TABLE = 0x01A73CA0;      /* gfx_plugin_functions gfx */
static const uintptr_t RVA_GL_DMEM = 0x0022BF30, RVA_GL_REG = 0x0022CF40;
static const uint32_t SCN_BUF = 0x00363AC0u, SCN_SIZE = 0xA000u + 512u * 64u, SCN_MTX = 0xA000u;
typedef void (__cdecl *GfxFn)(void);
#include <GL/gl.h>
#pragma comment(lib, "opengl32.lib")
#include "prof.h"
static GfxFn s_origDList, s_origUpdate;
static struct { bool ready, on; int prevBuf; LONGLONG tLast; int nScene, nLate, nMid, nCut; double msMax, msSum; } s_f6 = { false, true, -1 };
static uint32_t s_f6Save[512 * 16];
/* who owns each slot: a piece that has just appeared, or took another one's slot, must not
 * start from the old owner's place */
static uint32_t s_f6Own[2][512]; static uint8_t s_f6Same[512];
static void F6Owners(const uint8_t* ram, int b) {
    for (int n = 0; n < 512; ++n) { uint32_t a = 0x34EAB8u + (uint32_t)n * 0xA8; const uint32_t* w = (const uint32_t*)(ram + a); uint32_t type = w[0] >> 16, h = 0;
        if (type && !(type & 0x8000)) { h = (type & 0x7FFF) * 2654435761u; h = (h ^ w[4]) * 16777619u; h = (h ^ w[0x34 / 4]) * 16777619u; h = (h ^ w[0x3C / 4]) * 16777619u; h |= 1; }
        s_f6Own[b][n] = h; s_f6Same[n] = h && h == s_f6Own[1 - b][n]; } }

static inline float MtxGet(const uint32_t* m, int i) { uint32_t h = m[i >> 1], l = m[8 + (i >> 1)]; int s = (i & 1) ? 0 : 16; return (float)(int32_t)(((h >> s) & 0xFFFF) << 16 | ((l >> s) & 0xFFFF)) / 65536.0f; }
static inline void MtxPut(uint32_t* m, int i, float v) { int32_t f = (int32_t)(v * 65536.0f); uint32_t hi = (uint32_t)f >> 16, lo = (uint32_t)f & 0xFFFF; int s = (i & 1) ? 0 : 16; uint32_t k = ~(0xFFFFu << s);
    m[i >> 1] = (m[i >> 1] & k) | hi << s; m[8 + (i >> 1)] = (m[8 + (i >> 1)] & k) | lo << s; }
static bool MtxEye(const float* m, float* e) {    /* the point seen as x = y = w = 0 */
    float a[3][4]; const int col[3] = { 0, 1, 3 }; for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) a[r][c] = m[c * 4 + col[r]];
    auto det = [&](int p, int q, int s) { return a[0][p] * (a[1][q] * a[2][s] - a[1][s] * a[2][q]) - a[0][q] * (a[1][p] * a[2][s] - a[1][s] * a[2][p]) + a[0][s] * (a[1][p] * a[2][q] - a[1][q] * a[2][p]); };
    float d = det(0, 1, 2); if (fabsf(d) < 1e-6f) return false;
    e[0] = -det(3, 1, 2) / d; e[1] = -det(0, 3, 2) / d; e[2] = -det(0, 1, 3) / d; return true; }

/* halfway tables; false when the camera jumped (a cut must stay a cut) */
static int s_f6Moved;
static bool F6Blend(uint32_t* cur, const uint32_t* old) {
    s_f6Moved = 0;
    memcpy(s_f6Save, cur, sizeof s_f6Save);
    for (int n = 0; n < 512; ++n) {
        uint32_t* c = cur + n * 16; const uint32_t* o = old + n * 16; if (!s_f6Same[n] || !memcmp(c, o, 64)) continue;
        float a[16], b[16]; for (int i = 0; i < 16; ++i) { a[i] = MtxGet(c, i); b[i] = MtxGet(o, i); }
        bool cam = fabsf(a[3]) + fabsf(a[7]) + fabsf(a[11]) > 0.2f, camO = fabsf(b[3]) + fabsf(b[7]) + fabsf(b[11]) > 0.2f; if (cam != camO) continue;
        if (cam) {
            float la = sqrtf(a[3] * a[3] + a[7] * a[7] + a[11] * a[11]), lb = sqrtf(b[3] * b[3] + b[7] * b[7] + b[11] * b[11]), d = (a[3] * b[3] + a[7] * b[7] + a[11] * b[11]) / (la * lb), ea[3], eb[3];
            float mv = MtxEye(a, ea) && MtxEye(b, eb) ? sqrtf((ea[0] - eb[0]) * (ea[0] - eb[0]) + (ea[1] - eb[1]) * (ea[1] - eb[1]) + (ea[2] - eb[2]) * (ea[2] - eb[2])) : 0;
            if (d < 0.80f || mv > 45.0f) { memcpy(cur, s_f6Save, sizeof s_f6Save); return false; }
        } else {
            if (fabsf(a[15] - 1) > 0.01f || fabsf(b[15] - 1) > 0.01f) continue;       /* flat pictures and unused slots */
            float dx = a[12] - b[12], dy = a[13] - b[13], dz = a[14] - b[14]; if (dx * dx + dy * dy + dz * dz > 30.0f * 30.0f) continue;   /* another object took the slot */
            float na = 0, nb = 0, dt = 0; for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) { float p = a[r * 4 + k], q = b[r * 4 + k]; na += p * p; nb += q * q; dt += p * q; }
            if (na <= 0 || nb <= 0 || na > nb * 2.5f || nb > na * 2.5f || dt < 0.35f * sqrtf(na * nb)) continue;
        }
        ++s_f6Moved; for (int i = 0; i < 16; ++i) if (a[i] != b[i]) MtxPut(c, i, (a[i] + b[i]) * 0.5f);
    }
    return s_f6Moved > 0;
}
static uint32_t F6ColorImage(uint8_t* ram, uint32_t at) {    /* where this scene is drawn: the last colour buffer set before the cameras */
    const uint32_t* w = (const uint32_t*)(ram + at); uint32_t a = 0; for (int i = 0; i < 96; i += 2) { uint32_t op = w[i] >> 24; if (op == 0xFF) a = w[i + 1] & 0x7FFFFF; else if (op == 0xDF || op == 0xDE) { if (a) break; } } return a; }
#include "hud_layout.h"

/* Both pictures of a scene (halfway, then as it is) are drawn at once, while the game's data still belongs to
 * them, and wait in a short queue: every refresh of the monitor takes the next one. With many enemies the game
 * delivers scenes after 1, then 3 refreshes instead of 2 and 2; the queue gives the even pace back.
 * The game's own buffers are left exactly as the game expects them (some screens draw over the last picture). */
enum { F6Q = 6, F6PRE = 6, F6TMP = 7, F6LAST = 8, F6N = 9 };
static struct { bool tried, ok; unsigned fbo[F6N], tex[F6N], of[2]; uint32_t addr[2]; int w, h, smp; int head, n; bool have; int idle, low, lowT, nRep, nDrop; } s_q;
typedef void (WINAPI *F6Gen)(int, unsigned*); typedef void (WINAPI *F6Bind)(unsigned, unsigned); typedef void (WINAPI *F6Blit)(int, int, int, int, int, int, int, int, unsigned, unsigned);
typedef void (WINAPI *F6Att)(unsigned, unsigned, unsigned, int*); typedef void (WINAPI *F6Tex2D)(unsigned, unsigned, unsigned, unsigned, int); typedef void (WINAPI *F6TexMS)(unsigned, int, unsigned, int, int, unsigned char); typedef unsigned (WINAPI *F6Chk)(unsigned);
static F6Gen f6Gen; static F6Bind f6Bind; static F6Blit f6Blit; static F6Att f6Att; static F6Tex2D f6Tex2D; static F6TexMS f6TexMS; static F6Chk f6Chk, f6IsFb;
static void F6Copy(unsigned from, unsigned to) {
    GLint r = 0, d = 0; glGetIntegerv(0x8CAA, &r); glGetIntegerv(0x8CA6, &d); GLboolean sc = glIsEnabled(GL_SCISSOR_TEST); GLboolean m[4]; glGetBooleanv(GL_COLOR_WRITEMASK, m); glDisable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1);
    f6Bind(0x8CA8, from); f6Bind(0x8CA9, to); f6Blit(0, 0, s_q.w, s_q.h, 0, 0, s_q.w, s_q.h, GL_COLOR_BUFFER_BIT, GL_NEAREST); f6Bind(0x8CA8, (unsigned)r); f6Bind(0x8CA9, (unsigned)d); glColorMask(m[0], m[1], m[2], m[3]); if (sc) glEnable(GL_SCISSOR_TEST); }
static void F6Flush() { s_q.n = 0; s_q.have = false; s_q.low = 99; s_q.lowT = 0; }
/* the buffer the scene has just been drawn into; makes the copies' textures when its size is new. 0: cannot */
static unsigned F6Target() {
    auto& g = s_q; if (!g.tried) { g.tried = true;
        f6Gen = (F6Gen)wglGetProcAddress("glGenFramebuffers"); f6Bind = (F6Bind)wglGetProcAddress("glBindFramebuffer"); f6Blit = (F6Blit)wglGetProcAddress("glBlitFramebuffer"); f6Att = (F6Att)wglGetProcAddress("glGetFramebufferAttachmentParameteriv"); f6IsFb = (F6Chk)wglGetProcAddress("glIsFramebuffer");
        f6Tex2D = (F6Tex2D)wglGetProcAddress("glFramebufferTexture2D"); f6TexMS = (F6TexMS)wglGetProcAddress("glTexImage2DMultisample"); f6Chk = (F6Chk)wglGetProcAddress("glCheckFramebufferStatus"); g.ok = f6Gen && f6Bind && f6Blit && f6Att && f6Tex2D && f6Chk && f6IsFb; }
    if (!g.ok) return 0; GLint fb = 0; glGetIntegerv(0x8CA6, &fb); if (!fb) return 0;
    int type = 0, name = 0, smp = 0, w = 0, h = 0, fmt = 0; f6Att(0x8CA9, 0x8CE0, 0x8CD0, &type); f6Att(0x8CA9, 0x8CE0, 0x8CD1, &name); if (type != 0x1702 || !name) return 0; glGetIntegerv(0x80A9, &smp);
    unsigned tg = smp > 1 ? 0x9100 : GL_TEXTURE_2D, q = smp > 1 ? 0x9104 : 0x8069; if (smp > 1 && !f6TexMS) return 0; GLint old = 0; glGetIntegerv(q, &old); glBindTexture(tg, (unsigned)name);
    glGetTexLevelParameteriv(tg, 0, GL_TEXTURE_WIDTH, &w); glGetTexLevelParameteriv(tg, 0, GL_TEXTURE_HEIGHT, &h); glGetTexLevelParameteriv(tg, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt); bool ok = w > 0 && h > 0;
    if (ok && (g.w != w || g.h != h || g.smp != smp || !g.tex[0])) {
        F6Flush(); g.of[0] = g.of[1] = 0;
        for (int k = 0; k < F6N && ok; ++k) { if (g.tex[k]) glDeleteTextures(1, &g.tex[k]); glGenTextures(1, &g.tex[k]); glBindTexture(tg, g.tex[k]); while (glGetError()) {} if (smp > 1) f6TexMS(tg, smp, fmt, w, h, 1); else { glTexImage2D(tg, 0, fmt, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL); glTexParameteri(tg, GL_TEXTURE_MIN_FILTER, GL_NEAREST); }
            if (!g.fbo[k]) f6Gen(1, &g.fbo[k]); f6Bind(0x8CA9, g.fbo[k]); f6Tex2D(0x8CA9, 0x8CE0, tg, g.tex[k], 0); ok = f6Chk(0x8CA9) == 0x8CD5; f6Bind(0x8CA9, (unsigned)fb); }
        g.w = w; g.h = h; g.smp = smp; HostLog(nullptr, "scene: pictures of %dx%d, format %X, %d samples, %s", w, h, fmt, smp, ok ? "ok" : "refused"); if (!ok) g.ok = false; }
    glBindTexture(tg, (unsigned)old); return ok ? (unsigned)fb : 0; }
static void F6Push(unsigned from) { auto& g = s_q; if (g.n == F6Q) { g.head = (g.head + 1) % F6Q; --g.n; ++g.nDrop; } F6Copy(from, g.fbo[(g.head + g.n) % F6Q]); ++g.n; }

static int s_f6Vi, s_f6Hist[6];     /* refreshes between two scenes: 2 every time is an even pace */
static void __cdecl HookedDList(void) {
    uint8_t* ram = HostGetRDRAM(); uint8_t* dmem = *(uint8_t**)(s_exe_base + RVA_GL_DMEM); auto& f = s_f6; auto& g = s_q;
    uint32_t at = ram && dmem ? *(uint32_t*)(dmem + 0xFF0) & 0x7FFFFF : 0; int b = at == SCN_BUF ? 0 : at == SCN_BUF + SCN_SIZE ? 1 : -1;
    if (b < 0) { f.prevBuf = -1; F6Flush(); s_origDList(); return; }
    LARGE_INTEGER t0, t1, fr; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&fr);
    bool half = (int16_t)cv64_rd16(ram, 0x80387AD0u) == 1; double gap = f.tLast ? (t0.QuadPart - f.tLast) * 1000.0 / fr.QuadPart : 0; f.tLast = t0.QuadPart;
    ++s_f6Hist[s_f6Vi > 5 ? 5 : s_f6Vi]; s_f6Vi = 0; ++f.nScene; if (half && gap > 42.0) ++f.nLate;
    uint32_t* cur = (uint32_t*)(ram + at + SCN_MTX); bool mid = false; F6Owners(ram, b); bool run = f.on && half && gap < 90.0 && f.prevBuf == 1 - b;
    if (run) { mid = F6Blend(cur, (const uint32_t*)(ram + SCN_BUF + (uint32_t)(1 - b) * SCN_SIZE + SCN_MTX)); mid ? ++f.nMid : ++f.nCut; }
    if (!run) { F6Flush(); HudLayout(ram, at); s_origDList(); HlUndoAll(ram); g.of[b] = 0; if (f.on && half) { unsigned fb = F6Target(); g.of[b] = fb; g.addr[b] = F6ColorImage(ram, at); } }
    else {
        static uint32_t blend[512 * 16]; uint32_t task[16]; memcpy(task, dmem + 0xFC0, 64); uint32_t** reg = (uint32_t**)(s_exe_base + RVA_GL_REG); uint32_t mi = *reg[0], dpc = *reg[4], sp = *reg[23];
        if (mid) { memcpy(blend, cur, sizeof blend); memcpy(cur, s_f6Save, sizeof blend); }
        bool pre = mid && g.ok && g.of[b] && f6IsFb(g.of[b]); if (pre) F6Copy(g.of[b], g.fbo[F6PRE]);
        HudLayout(ram, at); ProfIn(); s_origDList(); ProfOut(); HlUndoAll(ram);
        unsigned was = g.of[b], fb = F6Target(); g.of[b] = fb; g.addr[b] = F6ColorImage(ram, at);
        if (!fb || !g.addr[b]) F6Flush();
        else if (mid && pre && was == fb) {
            F6Copy(fb, g.fbo[F6TMP]); F6Copy(g.fbo[F6PRE], fb);
            *reg[0] = mi; *reg[4] = dpc; *reg[23] = sp; memcpy(dmem + 0xFC0, task, 64); memcpy(cur, blend, sizeof blend); HudLayout(ram, at); s_origDList(); HlUndoAll(ram); memcpy(cur, s_f6Save, sizeof blend);
            F6Push(fb); F6Push(g.fbo[F6TMP]); F6Copy(g.fbo[F6TMP], fb);
        } else { F6Push(fb); F6Push(fb); }
        g.idle = 0;
    }
    f.prevBuf = b; QueryPerformanceCounter(&t1); double ms = (t1.QuadPart - t0.QuadPart) * 1000.0 / fr.QuadPart; f.msSum += ms; if (ms > f.msMax) f.msMax = ms;
}
static void __cdecl HookedUpdate(void) {
    ++s_f6Vi; auto& g = s_q; if (!g.n && !g.have) { s_origUpdate(); return; }
    uint32_t org = *((uint32_t**)(s_exe_base + RVA_GL_REG))[10] & 0x7FFFFF; int b = -1; for (int i = 0; i < 2; ++i) if (g.of[i] && g.addr[i] && org >= g.addr[i] && org < g.addr[i] + 0x2000) b = i;
    if (b < 0 || !f6IsFb(g.of[b]) || ++g.idle > 6) { F6Flush(); s_origUpdate(); return; }      /* another kind of screen, or the game has stopped drawing */
    if (g.n) { F6Copy(g.fbo[g.head], g.fbo[F6LAST]); g.head = (g.head + 1) % F6Q; --g.n; g.have = true; } else ++g.nRep;
    /* never more waiting than the game's own unevenness needs: one picture goes if there was always one to spare */
    if (g.n < g.low) g.low = g.n; if (++g.lowT >= 120) { if (g.low >= 1) { g.head = (g.head + 1) % F6Q; --g.n; ++g.nDrop; } g.low = 99; g.lowT = 0; }
    unsigned fb = g.of[b]; F6Copy(fb, g.fbo[F6TMP]); F6Copy(g.fbo[F6LAST], fb); s_origUpdate(); F6Copy(g.fbo[F6TMP], fb);
}
static void F6HookSlot() {
    if (s_f6.ready) return; GfxFn volatile* t = (GfxFn volatile*)(s_exe_base + RVA_CORE_GFX_TABLE);
    if (t[4] != (GfxFn)(s_exe_base + 0xA55C0) || t[9] != (GfxFn)(s_exe_base + 0xA58C0)) return;
    std::string host = std::string(s_game_dir) + "\\mods\\host.ini"; s_f6.on = !s_orig && GetPrivateProfileIntA("Pacing", "smooth_60", 1, host.c_str()) != 0; char e[8]; if (GetEnvironmentVariableA("CV64_NO60", e, sizeof e)) s_f6.on = false;
    if (GetPrivateProfileIntA("FrameBuffer", "buffer_swap_mode", 0, (std::string(s_game_dir) + "\\patches\\cv64_graphics.ini").c_str())) s_f6.on = false;   /* shows only new scenes */
    HudLayoutInit(host.c_str());
    s_origDList = t[4]; s_origUpdate = t[9]; s_f6.ready = true;
    InterlockedExchangePointer((PVOID volatile*)&t[4], (PVOID)&HookedDList); InterlockedExchangePointer((PVOID volatile*)&t[9], (PVOID)&HookedUpdate);
    HostLog(nullptr, "scene: hooked, 60 pictures/s %s", s_f6.on ? "on" : "off");
}
static void F6Report() { auto& f = s_f6; if (!f.ready) return; auto& g = s_q;
    HostLog(nullptr, "scene: %d built in 5 s, %d late, %d halfway, %d cuts, draw %.1f ms avg (longest %.1f), waiting %.1f ms a refresh, %d caught up, refreshes per scene 1:%d 2:%d 3:%d 4+:%d | queue %d, %d repeated, %d dropped", f.nScene, f.nLate, f.nMid, f.nCut, f.nScene ? f.msSum / f.nScene : 0.0, f.msMax, s_waitN ? s_waitMs / s_waitN : 0.0, s_caught,
        s_f6Hist[0] + s_f6Hist[1], s_f6Hist[2], s_f6Hist[3], s_f6Hist[4] + s_f6Hist[5], g.n, g.nRep, g.nDrop); memset(s_f6Hist, 0, sizeof s_f6Hist); g.nRep = g.nDrop = 0; s_caught = 0; s_waitMs = 0; s_waitN = 0;
    f.nScene = f.nLate = f.nMid = f.nCut = 0; f.msSum = f.msMax = 0; }
