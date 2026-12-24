/* Minimap (included by free_camera.cpp). The level's own collision mesh, seen from above:
 * 9 map cells around the player (0x8018CAB0, 0x54 each) hold triangles in world space and
 * scenery instances {type, x, y, z, model, sin, cos}; the models' triangles are in the table
 * at 0x8018CF00 (0x1C each). The mesh is rebuilt when the loaded cells change; drawing is one
 * vertex buffer with a small shader, clipped to a disc. */
static struct { int enabled, rotate, key, enemies, items, guide, guideText; bool pt; float x, y, radius, range, alpha; } mm;
static bool s_mmOn = true;
static volatile float s_mmYaw;           /* camera yaw, degrees */
GLP(void, glUniform4f, (int, float, float, float, float))
static unsigned s_mmProg, s_mmVao, s_mmVbo, s_mmVao2, s_mmVbo2; static int s_mmState, s_mmCount;
static int s_mmU[5];
struct MmV { float x, y, z, y0, y1, kind; };    /* kind 0 floor, 1 wall, 2.. marks (already in screen space) */
static MmV* s_mmMesh; static int s_mmN; static const int MMESH_MAX = 90000;

static bool MmInit() {
    if (s_mmState) return s_mmState > 0;
    if (!pglCreateShader || !pglGetProgramiv || !pglBlendEquation) { HudBarInit(); if (!pglCreateShader || !pglGetProgramiv || !pglBlendEquation) { s_mmState = -1; return false; } }
    s_mmState = -1; pglUniform4f = (PFN_glUniform4f)wglGetProcAddress("glUniform4f"); if (!pglUniform4f) return false;
    const char* g = (const char*)glGetString(0x8B8C); int a = 1, b = 10; if (g) sscanf(g, "%d.%d", &a, &b); bool m = a * 100 + b >= 140;
    const char* vs[2] = { m ? "#version 140\n#define A in\n#define V out\n" : "#version 110\n#define A attribute\n#define V varying\n",
        "A vec3 aPos; A vec3 aEx; V vec2 p; V vec4 q; uniform vec4 uP; uniform vec4 uR; uniform vec4 uC;\n"
        /* uP player x,y,z, disc radius in world units; uR right.xz, forward.xz; uC centre ndc, half size ndc */
        "void main(){ vec2 d=aPos.xz-uP.xz; p=vec2(dot(d,uR.xy),dot(d,uR.zw))/uP.w; if(aEx.z>1.5) p=aPos.xy;\n"
        " q=vec4(aPos.y-uP.y,aEx.x-uP.y,aEx.y-uP.y,aEx.z); gl_Position=vec4(uC.xy+p*uC.zw,0.0,1.0); }\n" };
    const char* fs[2] = { m ? "#version 140\n#define V in\nout vec4 oC;\n" : "#version 110\n#define V varying\n#define oC gl_FragColor\n",
        "V vec2 p; V vec4 q; uniform vec4 uA;\n"        /* alpha, one pixel in disc units, time */
        "void main(){ float r=length(p), px=uA.y; float in1=1.0-smoothstep(1.0-px,1.0+px,r); vec4 c;\n"
        " if(q.w<0.5){ float h=q.x; float near=1.0-smoothstep(25.0,140.0,abs(h)); if(h>45.0) near*=1.0-smoothstep(45.0,75.0,h);\n"
        "   vec3 lo=vec3(0.16,0.20,0.30), mid=vec3(0.47,0.42,0.33), hi=vec3(0.66,0.60,0.47); vec3 k=h<0.0?mix(mid,lo,clamp(-h/60.0,0.0,1.0)):mix(mid,hi,clamp(h/40.0,0.0,1.0)); c=vec4(k,near*0.80); }\n"
        " else if(q.w<1.5){ float on=step(q.y,38.0)*step(-12.0,q.z); float low=smoothstep(4.0,14.0,q.z); c=vec4(0.96,0.86,0.62,on*(0.30+0.60*low)); }\n"
        " else if(q.w<2.5) c=vec4(0.035,0.035,0.05,0.62);\n"
        " else if(q.w<3.5){ float e=smoothstep(1.0-px,1.0+px,r)*(1.0-smoothstep(1.075-px,1.075+px,r)); float s=0.55+0.45*p.y; vec3 g=mix(vec3(0.27,0.24,0.16),vec3(0.80,0.72,0.50),s); g*=mix(0.55,1.0,smoothstep(0.0,0.4,1.0-abs((r-1.0375)/0.0375))); oC=vec4(g,e*uA.x); return; }\n"
        " else { vec2 u=q.yz; c=vec4(0.0); }\n"
        " oC=vec4(c.rgb,c.a*in1*uA.x); }\n" };
    unsigned v = pglCreateShader(0x8B31), f = pglCreateShader(0x8B30); int ok = 0;
    pglShaderSource(v, 2, vs, nullptr); pglCompileShader(v); pglGetShaderiv(v, 0x8B81, &ok); if (!ok) { api->Log("free_camera", "minimap: vertex shader failed"); return false; }
    pglShaderSource(f, 2, fs, nullptr); pglCompileShader(f); pglGetShaderiv(f, 0x8B81, &ok); if (!ok) { api->Log("free_camera", "minimap: fragment shader failed"); return false; }
    s_mmProg = pglCreateProgram(); pglAttachShader(s_mmProg, v); pglAttachShader(s_mmProg, f); pglBindAttribLocation(s_mmProg, 0, "aPos"); pglBindAttribLocation(s_mmProg, 1, "aEx");
    pglLinkProgram(s_mmProg); pglGetProgramiv(s_mmProg, 0x8B82, &ok); if (!ok) { api->Log("free_camera", "minimap: link failed"); return false; }
    s_mmU[0] = pglGetUniformLocation(s_mmProg, "uP"); s_mmU[1] = pglGetUniformLocation(s_mmProg, "uR"); s_mmU[2] = pglGetUniformLocation(s_mmProg, "uC"); s_mmU[3] = pglGetUniformLocation(s_mmProg, "uA");
    unsigned vb[2], va[2]; pglGenVertexArrays(2, va); pglGenBuffers(2, vb); s_mmVao = va[0]; s_mmVao2 = va[1]; s_mmVbo = vb[0]; s_mmVbo2 = vb[1];
    for (int i = 0; i < 2; ++i) { pglBindVertexArray(va[i]); pglBindBuffer(0x8892, vb[i]);
        pglEnableVertexAttribArray(0); pglVertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(MmV), (void*)0);
        pglEnableVertexAttribArray(1); pglVertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(MmV), (void*)12); }
    s_mmMesh = new MmV[MMESH_MAX]; s_mmState = 1; return true;
}
static void MmTri(uint16_t type, const float* o) {
    float lo = o[1], hi = o[1]; for (int k = 1; k < 3; ++k) { if (o[k * 3 + 1] < lo) lo = o[k * 3 + 1]; if (o[k * 3 + 1] > hi) hi = o[k * 3 + 1]; }
    int t = type >> 8;
    if (t == 1) { if (s_mmN + 3 > MMESH_MAX) return; for (int k = 0; k < 3; ++k) { MmV q = { o[k * 3], o[k * 3 + 1], o[k * 3 + 2], lo, hi, 0 }; s_mmMesh[s_mmN++] = q; } return; }
    if (t != 2 || s_mmN + 6 > MMESH_MAX) return;
    int a = 0, b = 1; float best = -1;           /* a wall from above is a line: its longest side on the ground plane */
    for (int k = 0; k < 3; ++k) { int j = (k + 1) % 3; float dx = o[j * 3] - o[k * 3], dz = o[j * 3 + 2] - o[k * 3 + 2], d = dx * dx + dz * dz; if (d > best) { best = d; a = k; b = j; } }
    if (best < 9.0f || hi - lo < 6.0f) return;
    float dx = o[b * 3] - o[a * 3], dz = o[b * 3 + 2] - o[a * 3 + 2], l = sqrtf(best), w = mm.range * 0.011f, nx = -dz / l * w, nz = dx / l * w, ex = dx / l * w * 0.5f, ez = dz / l * w * 0.5f;
    float p[4][2] = { { o[a * 3] - nx - ex, o[a * 3 + 2] - nz - ez }, { o[a * 3] + nx - ex, o[a * 3 + 2] + nz - ez }, { o[b * 3] - nx + ex, o[b * 3 + 2] - nz + ez }, { o[b * 3] + nx + ex, o[b * 3 + 2] + nz + ez } };
    static const int id[6] = { 0, 1, 2, 2, 1, 3 }; for (int i : id) { MmV q = { p[i][0], lo, p[i][1], lo, hi, 1 }; s_mmMesh[s_mmN++] = q; }
}
static bool MmRam(uint32_t a, uint32_t n) { return a >= 0x80000400u && a + n <= 0x80800000u && !(a & 3); }
/* Stages that are not built from the 9 streamed blocks (Villa, Clock Tower, ...) keep every collision piece loose: the
 * table at 0x8018CF00 has its triangles, and each live model that draws that piece says where it stands. */
static const uint32_t MM_FIGS = 0x8034EAB8u; static const int MM_FIGN = 512;
struct MmPiece { uint32_t dl, tri, n, id; };
static MmPiece s_mmPc[256]; static int s_mmPcN;
static void MmPieces(uint8_t* ram) {
    s_mmPcN = 0; for (uint32_t i = 0; i < 0x100; ++i) { uint32_t e = 0x8018CF00u + i * 0x1C, p = cv64_rd32(ram, e), n = cv64_rd16(ram, e + 0x12), d = cv64_rd32(ram, e + 0x0C);
        if (!p || !d || !n || n > 2000 || !MmRam(p, n * 20)) continue; MmPiece q = { d, p, n, i }; s_mmPc[s_mmPcN++] = q; }
}
static int MmPieceOf(uint8_t* ram, uint32_t f) {
    uint16_t t = cv64_rd16(ram, f); if (!(t & 0x2000) || !cv64_addr_ok(cv64_rd32(ram, f + 4), 0x60)) return -1; uint32_t d = cv64_rd32(ram, f + 0x34); if (!d) return -1;
    for (int i = 0; i < s_mmPcN; ++i) if (s_mmPc[i].dl == d) return i; return -1;
}
/* a point of a model to the world: size, turn, position, then the same for its parents */
static void MmPlace(uint8_t* ram, uint32_t f, float* v) {
    for (int up = 0; up < 6 && f >= MM_FIGS && f < MM_FIGS + (uint32_t)MM_FIGN * 0xA8 && (cv64_rd16(ram, f) & 0x2000); ++up, f = cv64_rd32(ram, f + 4)) {
        float a = (int16_t)cv64_rd16(ram, f + 0x4E) * 3.14159265f / 32768.0f, c = cosf(a), n = sinf(a), x = v[0] * cv64_rdf(ram, f + 0x58), y = v[1] * cv64_rdf(ram, f + 0x5C), z = v[2] * cv64_rdf(ram, f + 0x60);
        v[0] = x * c + z * n + cv64_rdf(ram, f + 0x40); v[1] = y + cv64_rdf(ram, f + 0x44); v[2] = z * c - x * n + cv64_rdf(ram, f + 0x48); }
}
static void MmBuild(uint8_t* ram) {
    s_mmN = 0; int inst = 0, loose = 0; static bool placed[0x100]; memset(placed, 0, sizeof placed);
    for (int pass = 0; pass < 2; ++pass)          /* floors first, walls over them */
    for (int c = 0; c < 9; ++c) {
        uint32_t q = 0x8018CAB0u + (uint32_t)c * 0x54;
        for (int k = 0; k < 3; ++k) { uint32_t p = cv64_rd32(ram, q + 0x34 + k * 4), n = cv64_rd16(ram, q + 0x1A + k * 2); if (n > 4000 || !MmRam(p, n * 20)) continue;
            for (uint32_t t = 0; t < n; ++t) { uint16_t ty = cv64_rd16(ram, p + t * 20); if ((ty >> 8) != (pass ? 2 : 1)) continue; float o[9]; for (int j = 0; j < 9; ++j) o[j] = (int16_t)cv64_rd16(ram, p + t * 20 + 2 + j * 2); MmTri(ty, o); } }
        uint32_t p3 = cv64_rd32(ram, q + 0x40), n3 = cv64_rd16(ram, q + 0x20); if (n3 > 600 || !MmRam(p3, n3 * 20)) continue;
        for (uint32_t t = 0; t < n3; ++t) { uint32_t a = p3 + t * 20; if ((cv64_rd16(ram, a) >> 8) != 0x18) continue;
            float x = (int16_t)cv64_rd16(ram, a + 2), y = (int16_t)cv64_rd16(ram, a + 4), z = (int16_t)cv64_rd16(ram, a + 6); uint32_t id = cv64_rd16(ram, a + 8);
            float sn = (int16_t)cv64_rd16(ram, a + 10) / 32767.0f, cs = (int16_t)cv64_rd16(ram, a + 12) / 32767.0f; if (id >= 0x100) continue;
            uint32_t e = 0x8018CF00u + id * 0x1C, mp = cv64_rd32(ram, e), mn = cv64_rd16(ram, e + 0x12); if (mn > 2000 || !MmRam(mp, mn * 20)) continue; ++inst; placed[id] = true;
            for (uint32_t w = 0; w < mn; ++w) { uint16_t ty = cv64_rd16(ram, mp + w * 20); if ((ty >> 8) != (pass ? 2 : 1)) continue; float o[9];
                for (int j = 0; j < 3; ++j) { float X = (int16_t)cv64_rd16(ram, mp + w * 20 + 2 + j * 6), Y = (int16_t)cv64_rd16(ram, mp + w * 20 + 4 + j * 6), Z = (int16_t)cv64_rd16(ram, mp + w * 20 + 6 + j * 6);
                    o[j * 3] = x + X * cs - Z * sn; o[j * 3 + 1] = y + Y; o[j * 3 + 2] = z + Z * cs + X * sn; }
                MmTri(ty, o); } }
    }
    MmPieces(ram);
    for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < MM_FIGN; ++i) {
        uint32_t f = MM_FIGS + (uint32_t)i * 0xA8; int k = MmPieceOf(ram, f); if (k < 0 || placed[s_mmPc[k].id]) continue; if (!pass) ++loose;
        for (uint32_t w = 0; w < s_mmPc[k].n; ++w) { uint32_t t = s_mmPc[k].tri + w * 20; uint16_t ty = cv64_rd16(ram, t); if ((ty >> 8) != (pass ? 2 : 1)) continue; float o[9]; bool ok = true;
            for (int j = 0; j < 3; ++j) { for (int c = 0; c < 3; ++c) o[j * 3 + c] = (int16_t)cv64_rd16(ram, t + 2 + j * 6 + c * 2); MmPlace(ram, f, o + j * 3); for (int c = 0; c < 3; ++c) if (!(fabsf(o[j * 3 + c]) < 1e5f)) ok = false; }
            if (ok) MmTri(ty, o); } }
    static int logs; if (logs++ < 40) api->Log("free_camera", "minimap: map %d, %d vertices, %d pieces, %d loose", (int)(int16_t)cv64_rd16(ram, 0x80389C90u), s_mmN, inst, loose);
}
static uint32_t MmSignature(uint8_t* ram) {
    uint32_t h = 2166136261u; auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    mix(cv64_rd16(ram, 0x80389C90u));
    for (int c = 0; c < 9; ++c) { uint32_t q = 0x8018CAB0u + (uint32_t)c * 0x54; mix(cv64_rd32(ram, q + 0x0C)); mix(cv64_rd32(ram, q + 0x14)); mix(cv64_rd32(ram, q + 0x18)); mix(cv64_rd32(ram, q + 0x1C)); mix(cv64_rd16(ram, q + 0x20)); for (int k = 0; k < 4; ++k) mix(cv64_rd32(ram, q + 0x34 + k * 4)); }
    /* loose pieces: doors, lifts and rooms come and go; looked up a few times a second only */
    static ULONGLONG at; static uint32_t lh; ULONGLONG t = GetTickCount64();
    if (t - at > 200) { at = t; lh = 0; MmPieces(ram); for (int i = 0; i < MM_FIGN; ++i) { uint32_t f = MM_FIGS + (uint32_t)i * 0xA8; if (MmPieceOf(ram, f) >= 0) lh = lh * 31 + cv64_rd32(ram, f + 0x34) + (uint32_t)i; } }
    mix(lh);
    return h;
}
#include <string>
#include <vector>
#include <algorithm>
#pragma comment(lib, "gdi32.lib")
#include "guide.h"
/* the objective's words, drawn by Windows into a texture when they change */
static unsigned s_gdTex; static int s_gdW, s_gdH; static std::string s_gdNow; static int s_gdFor;
static int s_gdRoom;   /* widest text that stays inside the screen */
static void GdText(const char* utf8, int height) {
    if (s_gdNow == utf8 && s_gdFor == height) return; s_gdNow = utf8; s_gdFor = height; s_gdW = 0; wchar_t t[160]; int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, t, 160) - 1; if (n <= 0) return;
    HDC dc = CreateCompatibleDC(nullptr); int fs = max(15, (int)(height * 0.030f)), maxw = min((int)(height * 0.44f), max(fs * 6, s_gdRoom)), pad = 4; char got[64] = ""; HFONT f = CreateFontA(-fs, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, "Bradley MoF"); HGDIOBJ old = SelectObject(dc, f); GetTextFaceA(dc, 64, got);
    if (_stricmp(got, "Bradley MoF")) { SelectObject(dc, old); DeleteObject(f); f = CreateFontA(-fs, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, "Palatino Linotype"); old = SelectObject(dc, f); }
    RECT r = { 0, 0, maxw, 0 }; DrawTextW(dc, t, n, &r, DT_CALCRECT | DT_WORDBREAK | DT_CENTER); int w = maxw + pad * 2, h = r.bottom + pad * 2;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; uint8_t* d = nullptr; HBITMAP bm = CreateDIBSection(dc, &bi, 0, (void**)&d, nullptr, 0);
    if (bm && d) { HGDIOBJ ob = SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, 0xFFFFFF); RECT q = { pad, pad, pad + maxw, h }; DrawTextW(dc, t, n, &q, DT_WORDBREAK | DT_CENTER); GdiFlush();
        std::vector<uint8_t> o((size_t)w * h * 4); int R = max(1, fs / 12);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { int a = d[(y * w + x) * 4], e = 0; for (int j = -R; j <= R + 1; ++j) for (int i = -R; i <= R + 1; ++i) { int X = x - i, Y = y - j; if (X >= 0 && Y >= 0 && X < w && Y < h) e = max(e, (int)d[(Y * w + X) * 4]); }
            float A = a / 255.0f, E = e / 255.0f * 0.85f, T = A + E * (1 - A); uint8_t* c = &o[((size_t)y * w + x) * 4]; static const float col[3] = { 255, 226, 150 }; for (int k = 0; k < 3; ++k) c[k] = (uint8_t)(T > 0 ? col[k] * A / T : 0); c[3] = (uint8_t)(T * 255); }
        GLint pu = 4; glGetIntegerv(GL_UNPACK_ALIGNMENT, &pu); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); if (!s_gdTex) glGenTextures(1, &s_gdTex); glBindTexture(GL_TEXTURE_2D, s_gdTex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, o.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glPixelStorei(GL_UNPACK_ALIGNMENT, pu); s_gdW = w; s_gdH = h; SelectObject(dc, ob); }
    if (bm) DeleteObject(bm); SelectObject(dc, old); DeleteObject(f); DeleteDC(dc);
}
static void DrawMinimap(int width, int height) {
    if (!mm.enabled || width <= 0 || height <= 0) return;
    { static bool was; bool dn = (PadActs() & PADA_MAP) || (mm.key && GameHasFocus() && (GetAsyncKeyState(mm.key) & 0x8000)); if (dn && !was) { s_mmOn = !s_mmOn; api->Log("free_camera", "minimap %s", s_mmOn ? "on" : "off"); } was = dn; }
    static float fade; static ULONGLONG lt; ULONGLONG nt = GetTickCount64(); float dt = lt ? (nt - lt) * 0.001f : 0; lt = nt; if (dt > 0.1f) dt = 0.1f;
    fade += ((s_mmOn && s_meterShow ? 1.0f : 0.0f) - fade) * (1.0f - expf(-9.0f * dt)); if (!s_meterShow && fade < 0.02f) fade = 0; if (fade < 0.02f) return;
    uint8_t* ram = api->GetRDRAM(); if (!ram) return;
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), pm = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (!cv64_addr_ok(pm, 0x60)) return;
    float px = cv64_rdf(ram, pm + 0x40), py = cv64_rdf(ram, pm + 0x44), pz = cv64_rdf(ram, pm + 0x48); if (!(fabsf(px) < 1e6f && fabsf(py) < 1e6f && fabsf(pz) < 1e6f)) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    GLint pFB = 0, pProg = 0, pVao = 0, pBuf = 0, vp[4], b1 = 0, b2 = 0, b3 = 0, b4 = 0, be = 0; GLboolean pMask[4];
    glGetIntegerv(0x8B8D, &pProg); glGetIntegerv(0x85B5, &pVao); glGetIntegerv(0x8894, &pBuf);
    if (!MmInit()) { if (pglBindVertexArray) pglBindVertexArray((unsigned)pVao); if (pglBindBuffer) pglBindBuffer(0x8892, (unsigned)pBuf); return; }
    static uint32_t built, seen; static int same; bool upload = false; uint32_t sig = MmSignature(ram);
    if (sig != seen) { seen = sig; same = 0; } else if (same < 100) ++same;
    if (sig != built && same >= 3) { MmBuild(ram); built = sig; s_mmCount = s_mmN; upload = true; }
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &pFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(0x80C9, &b1); glGetIntegerv(0x80C8, &b2); glGetIntegerv(0x80CB, &b3); glGetIntegerv(0x80CA, &b4); glGetIntegerv(0x8009, &be); glGetBooleanv(GL_COLOR_WRITEMASK, pMask);
    GLboolean bl = glIsEnabled(GL_BLEND), dp = glIsEnabled(GL_DEPTH_TEST), cu = glIsEnabled(GL_CULL_FACE), ss = glIsEnabled(GL_STENCIL_TEST), sc = glIsEnabled(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height); glEnable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glDisable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1);
    pglBlendEquation(0x8006); pglBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    float hk = HudK(), R = mm.radius * height * hk, cx = width - (1 - mm.x) * width * hk, cy = (1 - mm.y) * height * hk, yaw = mm.rotate ? s_mmYaw * DEG : 0.0f;
    float rx = cosf(yaw), rz = -sinf(yaw), fx = -sinf(yaw), fz = -cosf(yaw);
    pglUseProgram(s_mmProg);
    pglUniform4f(s_mmU[0], px, py, pz, mm.range); pglUniform4f(s_mmU[1], rx, rz, fx, fz);
    pglUniform4f(s_mmU[2], cx / width * 2 - 1, cy / height * 2 - 1, R / width * 2, R / height * 2); pglUniform4f(s_mmU[3], fade * mm.alpha, 1.2f / R, 0, 0);
    auto plate = [&](float kind, float s) { MmV v[6]; static const float c[6][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { -1, 1 }, { 1, -1 }, { 1, 1 } }; for (int i = 0; i < 6; ++i) { MmV q = { c[i][0] * s, c[i][1] * s, 0, 0, 0, kind }; v[i] = q; }
        pglBindVertexArray(s_mmVao2); pglBindBuffer(0x8892, s_mmVbo2); pglBufferData(0x8892, sizeof(v), v, 0x88E0); glDrawArrays(GL_TRIANGLES, 0, 6); };
    plate(2, 1.05f);
    pglBindVertexArray(s_mmVao); pglBindBuffer(0x8892, s_mmVbo); if (upload) pglBufferData(0x8892, (ptrdiff_t)s_mmCount * sizeof(MmV), s_mmMesh, 0x88E8);
    if (s_mmCount) glDrawArrays(GL_TRIANGLES, 0, s_mmCount);
    plate(3, 1.12f);
    static GdGoal goal = { -1 }; static ULONGLONG gt; if (mm.guide && nt - gt > 200) { gt = nt; GdGoal g = GdSolve(ram, px, py, pz); if (g.pt != goal.pt) api->Log("free_camera", "guide: map %d -> %d (%.0f %.0f %.0f) %s", (int)(int16_t)cv64_rd16(ram, 0x80389C90u), g.map, g.x, g.y, g.z, g.en); goal = g; }
    bool guide = mm.guide && goal.map >= 0;
    if (guide && mm.guideText && fade > 0.6f && s_hbProg) {
        GLint act = 0, tex = 0, smp = 0; glGetIntegerv(0x84E0, &act); pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex); if (pglBindSampler) { glGetIntegerv(0x8919, &smp); pglBindSampler(0, 0); }
        s_gdRoom = (int)(2 * min(cx, width - cx) - height * hk * 0.075f); GdText(mm.pt ? goal.pt : goal.en, (int)(height * hk));
        if (s_gdW) { float x0 = cx - s_gdW * 0.5f; { float lim = width - height * 0.025f; if (x0 + s_gdW > lim) x0 = lim - s_gdW; } float y0 = cy + R * 1.14f, x1 = x0 + s_gdW, y1 = y0 + s_gdH; auto X = [&](float v) { return v / width * 2 - 1; }; auto Y = [&](float v) { return v / height * 2 - 1; };
            float v[16] = { X(x0), Y(y0), 0, 1, X(x1), Y(y0), 1, 1, X(x0), Y(y1), 0, 0, X(x1), Y(y1), 1, 0 };
            pglUseProgram(s_hbProg); pglUniform1i(pglGetUniformLocation(s_hbProg, "uTex"), 0); pglBindVertexArray(s_hbVao); pglBindBuffer(0x8892, s_hbVbo); pglBufferData(0x8892, sizeof(v), v, 0x88E8); glBindTexture(GL_TEXTURE_2D, s_gdTex); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
        glBindTexture(GL_TEXTURE_2D, (unsigned)tex); if (pglBindSampler) pglBindSampler(0, (unsigned)smp); pglActiveTexture((unsigned)act);
    }
    /* marks: drawn with the light shader's flat colours would need another program, so small
     * scissored clears are used, as for the reticle */
    glDisable(GL_BLEND); glEnable(GL_SCISSOR_TEST); GLint psc[4]; glGetIntegerv(GL_SCISSOR_BOX, psc); GLfloat pcl[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, pcl);
    auto dot = [&](float x, float z, float rr, float r, float g, float b, bool clampEdge) { float dx = x - px, dz = z - pz, u = (dx * rx + dz * rz) / mm.range, v = (dx * fx + dz * fz) / mm.range, l = sqrtf(u * u + v * v);
        if (l > 0.94f) { if (!clampEdge || l > 2.2f) return; u *= 0.94f / l; v *= 0.94f / l; }
        int X = (int)(cx + u * R), Y = (int)(cy + v * R), q = (int)(rr * height * hk / 720.0f + 0.5f); if (q < 2) q = 2;
        for (int o = 1; o >= 0; --o) { if (o) glClearColor(0, 0, 0, 1); else glClearColor(r, g, b, 1); int e = q + o; for (int j = -e; j <= e; ++j) { int w = (int)sqrtf((float)(e * e - j * j) + 0.6f); FillRect(X - w, Y + j, 2 * w + 1, 1); } } };
    if (fade > 0.6f) {
        if (guide && goal.at) {      /* the objective: a gold diamond, on the rim with a point outwards when far; a small mark tells up or down */
            float dx = goal.x - px, dz = goal.z - pz, u = (dx * rx + dz * rz) / mm.range, v = (dx * fx + dz * fz) / mm.range, l = sqrtf(u * u + v * v); bool far_ = l > 0.90f; if (far_) { u *= 0.97f / l; v *= 0.97f / l; l = 0.97f; }
            int X = (int)(cx + u * R), Y = (int)(cy + v * R); float k = height * hk / 720.0f, pulse = 1.0f + 0.16f * sinf((nt % 1200) / 1200.0f * 6.2831853f), sz = (far_ ? 13.0f : 9.0f) * k * pulse, ax = far_ ? u / l : 0, ay = far_ ? v / l : 1; int S = (int)(sz + 3 * k) + 1;
            for (int o = 1; o >= 0; --o) { float z = sz + o * 1.8f * k; if (o) glClearColor(0.10f, 0.05f, 0, 1); else glClearColor(1.0f, 0.80f, 0.16f, 1);
                for (int j = -S; j <= S; ++j) { int i0 = 9999, i1 = -9999; for (int i = -S; i <= S; ++i) { float f = (i * ax + j * ay) / z, s = fabsf(-i * ay + j * ax) / z; bool in = far_ ? f < 1.0f && f > -0.6f && s < (1.0f - f) * 0.55f : fabsf(f) + s < 1.0f; if (in) { if (i < i0) i0 = i; if (i > i1) i1 = i; } }
                    if (i1 >= i0) FillRect(X + i0, Y + j, i1 - i0 + 1, 1); } }
            float up = goal.y - py; if (fabsf(up) > 45.0f) { int d = up > 0 ? 1 : -1, h = (int)(5 * k + 0.5f), bx = X, by = Y + d * (int)(13 * k); if (far_) { bx = (int)(cx + u * R * 0.80f); by = (int)(cy + v * R * 0.80f); }
                for (int o = 1; o >= 0; --o) { if (o) glClearColor(0, 0, 0, 1); else glClearColor(1.0f, 0.95f, 0.75f, 1); for (int j = -o; j < h + o; ++j) { int w = h - j + o; FillRect(bx - w, by + d * j, 2 * w + 1, 1); } } } }
        if (mm.items) for (int i = 0; i < 384; ++i) { uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(ram, o) & 0x7FF) != 0x27) continue; uint32_t m = cv64_rd32(ram, o + 0x24); if (!cv64_addr_ok(m, 0x50)) continue;
            uint16_t id = cv64_rd16(ram, o + 0x38); if (id != 0) continue; dot(cv64_rdf(ram, m + 0x40), cv64_rdf(ram, m + 0x48), 3.2f, 0.55f, 0.92f, 1.0f, true); }     /* save crystal */
        if (mm.enemies) for (int i = 0; i < 128; ++i) { uint32_t a = 0x800D8248u + (uint32_t)i * 0x9C; if ((cv64_rd16(ram, a) & 0xB000) != 0x2000) continue; uint32_t m = cv64_rd32(ram, a + 0x58);
            if (m == pm || !cv64_addr_ok(m, 0x50) || (int16_t)cv64_rd16(ram, a + 8) <= 0) continue; float y = cv64_rdf(ram, m + 0x44); if (fabsf(y - py) > 90.0f) continue; dot(cv64_rdf(ram, m + 0x40), cv64_rdf(ram, m + 0x48), 2.6f, 0.92f, 0.16f, 0.12f, false); }
        float fa = (int16_t)cv64_rd16(ram, pm + MODEL_YAW) * 6.2831853f / 65536.0f + 1.5707963f /* the model stands a quarter turn off */, wx = sinf(fa), wz = cosf(fa), ax = wx * rx + wz * rz, ay = wx * fx + wz * fz;   /* the player's arrow */
        int S = (int)(10.0f * height * hk / 720.0f + 0.5f);
        for (int o = 1; o >= 0; --o) { if (o) glClearColor(0, 0, 0, 1); else glClearColor(1.0f, 0.95f, 0.75f, 1); float sz = S + o * 1.8f;
            for (int j = -S * 2; j <= S * 2; ++j) { int i0 = 9999, i1 = -9999; for (int i = -S * 2; i <= S * 2; ++i) { float f = (i * ax + j * ay) / sz, s = fabsf(-i * ay + j * ax) / sz; if (f < 1.0f && f > -0.75f + 0.55f * (1 - s / 0.75f) * 0.6f && s < (1.0f - f) * 0.43f) { if (i < i0) i0 = i; if (i > i1) i1 = i; } }
                if (i1 >= i0) FillRect((int)cx + i0, (int)cy + j, i1 - i0 + 1, 1); } }
    }
    glScissor(psc[0], psc[1], psc[2], psc[3]); glClearColor(pcl[0], pcl[1], pcl[2], pcl[3]);
    pglBindBuffer(0x8892, (unsigned)pBuf); pglBindVertexArray((unsigned)pVao); pglUseProgram((unsigned)pProg);
    pglBlendFuncSeparate((unsigned)b1, (unsigned)b2, (unsigned)b3, (unsigned)b4); pglBlendEquation((unsigned)be); glColorMask(pMask[0], pMask[1], pMask[2], pMask[3]); glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (bl) glEnable(GL_BLEND); else glDisable(GL_BLEND); if (dp) glEnable(GL_DEPTH_TEST); if (cu) glEnable(GL_CULL_FACE); if (ss) glEnable(GL_STENCIL_TEST); if (sc) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)pFB);
}
/* a red X over the subweapon icon while it cannot be thrown (holy water in the aim camera) */
static void DrawBlockedX(int width, int height) {
    if (!s_holyBlocked || !s_meterShow || width <= 0 || height <= 0) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer"); GLint pFB = 0, psc[4]; GLfloat pcl[4]; GLboolean pm[4], sc = glIsEnabled(GL_SCISSOR_TEST);
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &pFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glGetIntegerv(GL_SCISSOR_BOX, psc); glGetFloatv(GL_COLOR_CLEAR_VALUE, pcl); glGetBooleanv(GL_COLOR_WRITEMASK, pm); glEnable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1);
    /* the icon's box: x 0.8344..0.9148, y 0.064..0.172 of a 16:9 window; the HUD keeps its place by height */
    float hk = HudK(), hw = hk * HudWide(); int x0 = (int)(width * (1 - 0.1580f * hw)), x1 = (int)(width * (1 - 0.0925f * hw)), y0 = height - (int)(0.166f * height * hk), y1 = height - (int)(0.070f * height * hk), h = y1 - y0, w = x1 - x0;
    for (int o = 1; o >= 0; --o) { float t = h * 0.085f + o * (1.5f + height / 720.0f); if (o) glClearColor(0.05f, 0, 0, 1); else glClearColor(0.90f, 0.10f, 0.08f, 1);
        float k = t * sqrtf((float)w * w + (float)h * h) / h;
        for (int j = -o; j < h + o; ++j) { float c = (float)w * j / h; for (int d = 0; d < 2; ++d) { float m = d ? w - c : c; int a = (int)(m - k), b = (int)(m + k); if (a < -o) a = -o; if (b > w + o) b = w + o; if (b > a) FillRect(x0 + a, y0 + j, b - a, 1); } } }
    glScissor(psc[0], psc[1], psc[2], psc[3]); glClearColor(pcl[0], pcl[1], pcl[2], pcl[3]); glColorMask(pm[0], pm[1], pm[2], pm[3]); if (!sc) glDisable(GL_SCISSOR_TEST);
    if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)pFB);
}
