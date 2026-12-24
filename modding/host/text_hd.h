/* Text in high definition.
 * GLideN64 hands every texture without an HD version to TxFilter::filter when an enhancement mode is on.
 * That function is replaced: the game's text strips are redrawn sharp at HD_K times their size and
 * everything else follows the user's own enhancement setting (0 = left alone). */
#include <unordered_map>
#include <unordered_set>
#include "text_draw.h"
#include "image_swap.h"
#include <GL/gl.h>
#pragma comment(lib, "opengl32.lib")
#include "lens_hd.h"
struct GhqInfo { uint8_t* data; uint32_t width, height, format; uint16_t texture_format, pixel_type; uint8_t is_hires, fmt[2]; };
typedef int (*TxFilterFn)(void* self, uint8_t* src, int w, int h, uint32_t fmt, uint64_t crc, uint16_t n64, GhqInfo* info);
static int s_userEnhance, s_hdText; static char s_texDump[MAX_PATH];

static void DumpTex(const uint8_t* src, int w, int h, uint16_t fmt, uint16_t n64, uint64_t crc) {
    static std::unordered_set<uint64_t> seen; if (!seen.insert(crc).second || seen.size() > 1500) return;
    int bpp = fmt == 0x8058 || fmt == 0x1908 ? 4 : 2; char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\%04u_%dx%d_%04x_%04x.raw", s_texDump, (unsigned)seen.size(), w, h, fmt, n64);
    FILE* f = nullptr; if (!fopen_s(&f, p, "wb") && f) { fwrite(src, bpp, (size_t)w * h, f); fclose(f); }
}
static TxFilterFn s_txFilterOrig;
static const uint8_t* s_lensNext; static int s_lensNW, s_lensNH, s_lensSW, s_lensSH;      /* the magnifier: the piece asked for the filter is the next one to be uploaded */
static int TxFilterHook(void* self, uint8_t* src, int w, int h, uint32_t fmt, uint64_t crc, uint16_t n64, GhqInfo* info) {
    if (s_texDump[0]) DumpTex(src, w, h, (uint16_t)fmt, n64, crc);
    if (s_hdText) { s_lensNext = fmt == 0x8057 ? LensTile((const uint16_t*)src, w, h, &s_lensNW, &s_lensNH) : nullptr; if (s_lensNext) { s_lensSW = w; s_lensSH = h; return 0; } }
    return s_userEnhance ? s_txFilterOrig(self, src, w, h, fmt, crc, n64, info) : 0;
}
/* the answer for a strip already seen: not text, or the finished picture. An outline (17 rows) that found
 * no line is asked again, since its line may come later. */
struct TdMemo { bool text; uint32_t gen; int w, h; std::vector<uint8_t> px; };
static std::unordered_map<uint64_t, TdMemo> s_tdMemo; static size_t s_tdMemoBytes; static uint32_t s_tdMemoSig;
static const uint8_t* TextMemo(const uint8_t* px, int w, int h, int* W, int* H) {
    if (!TdLoadFont()) return nullptr;
    if (s_tdMemoSig != s_tdFontSig || s_tdMemoBytes > (96u << 20) || s_tdMemo.size() > 20000) { s_tdMemo.clear(); s_tdMemoBytes = 0; s_tdMemoSig = s_tdFontSig; }
    uint64_t c = 14695981039346656037ull ^ ((uint64_t)w << 32 | (uint32_t)h); const uint64_t* q = (const uint64_t*)px; size_t n = (size_t)w * h / 2;
    for (size_t i = 0; i < n; ++i) { c = (c ^ q[i]) * 0x9E3779B97F4A7C15ull; c ^= c >> 29; }
    auto it = s_tdMemo.find(c); if (it != s_tdMemo.end() && (it->second.text || h % 17 || h % 16 == 0 || it->second.gen == s_tdGen)) { *W = it->second.w; *H = it->second.h; return it->second.text ? it->second.px.data() : nullptr; }
    static FILE* lg; static int li; if (!li) { li = 1; char lp[MAX_PATH]; if (GetEnvironmentVariableA("CV64_TEXLOG", lp, sizeof lp)) lg = fopen(lp, "w"); }
    LARGE_INTEGER q0, q1, qf; QueryPerformanceCounter(&q0); bool ok = TextRedraw(px, w, h, W, H); QueryPerformanceCounter(&q1); QueryPerformanceFrequency(&qf);
    if (lg) { fprintf(lg, "%llu %016llX %dx%d ok %d %.2f ms\n", GetTickCount64(), c, w, h, ok, (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart); fflush(lg); }
    TdMemo& m = s_tdMemo[c]; m.text = ok; m.gen = s_tdGen; if (!ok) return nullptr; m.w = *W; m.h = *H; m.px = s_tdOut; s_tdMemoBytes += m.px.size(); return m.px.data();
}
/* opengl::ContextImpl::init2DTexture: every texture on its way to the graphics card */
struct InitTex { uint32_t handle, unit, target, msaa, w, h, mip, mips, format, internal, type, pad; const void* data; };
static void InitTexHook(uint8_t* ctx, InitTex* p) {
    if (s_texDump[0] && p->data && !p->msaa && p->w <= 4096 && p->h <= 4096) {
        uint64_t c = 14695981039346656037ull; int bpp = p->type == 0x1401 ? 4 : 2; const uint8_t* d = (const uint8_t*)p->data;
        for (size_t i = 0, n = (size_t)p->w * p->h * bpp; i < n; ++i) c = (c ^ d[i]) * 1099511628211ull;
        DumpTex(d, p->w, p->h, (uint16_t)(bpp == 4 ? 0x8058 : p->type == 0x8033 ? 0x8056 : 0x8057), (uint16_t)p->type, c);
    }
    if (!s_img.empty() && p->data && !p->msaa && p->mip == 0 && p->target == 0x0DE1) if (const ImgEnt* e = ImgFind(p->data, p->w, p->h, p->type == 0x1401 ? 4 : 2)) {
        InitTex q = *p; q.w = e->w; q.h = e->h; q.data = e->px; q.mips = 1; q.type = 0x1401; q.format = 0x1908; q.internal = 0x8058; void* ob = *(void**)(ctx + 0x18); (*(void (***)(void*, InitTex*))ob)[1](ob, &q); return;
    }
    int w, h; const uint8_t* px = nullptr;
    if (const uint8_t* big = s_lensNext) if (p->data && !p->msaa && p->mip == 0 && p->target == 0x0DE1) { s_lensNext = nullptr; if ((int)p->w == s_lensSW && (int)p->h == s_lensSH) {
        InitTex q = *p; q.w = s_lensNW; q.h = s_lensNH; q.data = big; q.mips = 1; q.type = 0x1401; q.format = 0x1908; q.internal = 0x8058; void* ob = *(void**)(ctx + 0x18); (*(void (***)(void*, InitTex*))ob)[1](ob, &q); return; } }
    if (s_hdText && p->data && !p->msaa && p->mip == 0 && p->mips == 1 && p->target == 0x0DE1 && p->w <= 1400 && p->h <= 68 && p->w >= 32 && (p->h % 16 == 0 || p->h % 17 == 0)) {
        px = (const uint8_t*)p->data;
        if (p->type == 0x8034 || p->type == 0x8033) {                               /* 5551 / 4444 */
            static std::vector<uint8_t> t; t.resize((size_t)p->w * p->h * 4); const uint16_t* c = (const uint16_t*)p->data; bool a1 = p->type == 0x8034;
            for (size_t i = 0, n = (size_t)p->w * p->h; i < n; ++i) { uint16_t v = c[i]; uint8_t* o = &t[i * 4];
                if (a1) { o[0] = (uint8_t)((v >> 11) * 255 / 31); o[1] = (uint8_t)((v >> 6 & 31) * 255 / 31); o[2] = (uint8_t)((v >> 1 & 31) * 255 / 31); o[3] = v & 1 ? 255 : 0; }
                else for (int z = 0; z < 4; ++z) o[z] = (uint8_t)((v >> (12 - z * 4) & 15) * 17); }
            px = t.data();
        } else if (p->type != 0x1401) px = nullptr;
    }
    if (const uint8_t* big = px ? TextMemo(px, p->w, p->h, &w, &h) : nullptr) {
        if (s_texDump[0]) { static int n; char f[MAX_PATH]; snprintf(f, sizeof f, "%s\\hd%04d_%dx%d_8058_9999.raw", s_texDump, n++, w, h); FILE* o = nullptr; if (n < 400 && !fopen_s(&o, f, "wb") && o) { fwrite(big, 4, (size_t)w * h, o); fclose(o); } }
        InitTex q = *p; q.w = w; q.h = h; q.data = big; q.type = 0x1401; q.format = 0x1908; q.internal = 0x8058; void* ob = *(void**)(ctx + 0x18); (*(void (***)(void*, InitTex*))ob)[1](ob, &q); return;
    }
    static FILE* lg; static int li; if (!li) { li = 1; char lp[MAX_PATH]; if (GetEnvironmentVariableA("CV64_TEXLOG", lp, sizeof lp)) { strcat_s(lp, ".all"); lg = fopen(lp, "w"); } }
    if (lg) fprintf(lg, "%llu %ux%u %x mips %u\n", GetTickCount64(), p->w, p->h, p->type, p->mips);
    void* obj = *(void**)(ctx + 0x18); (*(void (***)(void*, InitTex*))obj)[1](obj, p);
}
static void TextHdInit(int userMode, int hdText) {
    s_userEnhance = userMode; s_hdText = hdText; GetEnvironmentVariableA("CV64_TEXDUMP", s_texDump, sizeof s_texDump);
    uint8_t* at = (uint8_t*)s_exe_base + 0x105460; DWORD old;      /* mov [rsp+8],rbx; push rbp/rsi/rdi/r12/r13 = 12 bytes */
    static const uint8_t SIG[12] = { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55 };
    uint8_t* t = (uint8_t*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t || memcmp(at, SIG, 12) || !VirtualProtect(at, 12, PAGE_EXECUTE_READWRITE, &old)) return;
    /* trampoline: the 12 bytes, then jmp qword [rip+0] back */
    memcpy(t, at, 12); static const uint8_t J[6] = { 0xFF, 0x25, 0, 0, 0, 0 }; memcpy(t + 12, J, 6); void* back = at + 12; memcpy(t + 18, &back, 8); s_txFilterOrig = (TxFilterFn)t;
    uint8_t j[12] = { 0x48, 0xB8, 0,0,0,0,0,0,0,0, 0xFF, 0xE0 }; void* fn = (void*)&TxFilterHook; memcpy(j + 2, &fn, 8); memcpy(at, j, 12);
    VirtualProtect(at, 12, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 12);
    at = (uint8_t*)s_exe_base + 0xA6FF0; static const uint8_t SIG2[12] = { 0x48, 0x8B, 0x49, 0x18, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0x60, 0x08, 0xCC };
    if (memcmp(at, SIG2, 12) || !VirtualProtect(at, 12, PAGE_EXECUTE_READWRITE, &old)) return;
    fn = (void*)&InitTexHook; memcpy(j + 2, &fn, 8); memcpy(at, j, 12); VirtualProtect(at, 12, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 12);
    HostLog(nullptr, "text hd: filter hook on (user mode %d, dump \"%s\")", userMode, s_texDump);
}
