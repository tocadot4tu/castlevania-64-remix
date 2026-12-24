/* Reads the letters back from one of the game's text strips and redraws them with a real font.
 * The strips are 16 px high (17 with the black outline), already enlarged 1, 2 or 4 times. The game's
 * own letters (from its font in RDRAM, accents of the translation included) are matched against them. */
#include <vector>
#include <intrin.h>
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#include <string>
#include <algorithm>
#include <map>
static const int HD_K = 6;
static const uint16_t TD_ACC[20] = { 0x00C1,0x00C2,0x00C3,0x00C7,0x00C9,0x00CD,0x00D3,0x00DA,0x00E0,0x00E1,0x00E2,0x00E3,0x00E7,0x00E9,0x00EA,0x00ED,0x00F3,0x00F4,0x00F5,0x00FA };                                        /* same order as ptbr.dat */
static const uint8_t TD_SLOT[20] = { 0x81,0x80,0x7F,0x7E,0x7D,0x7C,0x7B,0x7A,0x79,0x78,0x77,0x76,0x75,0x05,0x06,0x08,0x0C,0x0D,0x1E,0x1F };
struct TdGlyph { wchar_t ch; bool thin = false; int w, h; std::vector<uint8_t> px; uint32_t col[24]; int tot; };                 /* ink box only, 0..7 */
struct TdHit { const TdGlyph* g; int x, y; uint32_t rgb0, rgb1; };
struct TdLine { int W; std::vector<uint32_t> edge; std::vector<uint8_t> mask; std::vector<TdHit> hits; int base; };
static std::vector<TdGlyph> s_tdFont; static uint32_t s_tdFontSig; static std::vector<TdLine> s_tdLines; static size_t s_tdNext; static uint32_t s_tdGen;
static HDC s_tdDC; static std::vector<uint8_t> s_tdOut; static int s_tdDrawn;

static bool TdLoadFont() {
    uint8_t* ram = s_api.GetRDRAM ? s_api.GetRDRAM() : nullptr; if (!ram) return false;
    uint32_t b = cv64_rd32(ram, 0x80387F44u); if (!cv64_addr_ok(b, 0x10000) || (b & 3)) return !s_tdFont.empty();
    uint32_t tab = b + 0xD760, pix = b + 0xA660, sig = 5381;
    if (cv64_rd32(ram, tab + 33 * 4) != ((1432u << 16) | 7u)) return !s_tdFont.empty();
    for (int i = 0; i < 0x80; ++i) sig = sig * 33 + cv64_rd32(ram, tab + i * 4);
    if (sig == s_tdFontSig) return true;
    s_tdFontSig = sig; s_tdFont.clear(); s_tdLines.clear();
    for (int c = 3; c <= 0x81; ++c) {
        uint32_t e = cv64_rd32(ram, tab + (c - 2) * 4), off = e >> 16, bit = e & 7; wchar_t ch = 0;
        if (off >= 5600) { for (int k = 0; k < 20; ++k) if (TD_SLOT[k] == c) ch = TD_ACC[k]; } else if (c <= 0x5F) ch = (wchar_t)(c + 0x1E); else if (c >= 0x68 && c <= 0x71) ch = (wchar_t)(L'0' + c - 0x68);   /* the thin digits of the status panel: time, gold, jewels */
        if (!ch || ch == L'|') continue;
        uint32_t p = bit; auto get = [&](int n) { uint32_t v = 0; while (n--) { v = v * 2 + ((cv64_rd8(ram, pix + off + (p >> 3)) >> (7 - (p & 7))) & 1); ++p; } return (int)v; };
        int h = get(8), w = get(8); if (h < 1 || h > 16 || w < 1 || w > 24) continue;
        std::vector<uint8_t> a((size_t)w * h); for (auto& v : a) v = (uint8_t)get(3);
        int x0 = w, x1 = -1, y0 = h, y1 = -1; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (a[y * w + x] > 1) { x0 = min(x0, x); x1 = max(x1, x); y0 = min(y0, y); y1 = max(y1, y); }
        if (x1 < 0) continue;
        TdGlyph g; g.ch = ch; g.thin = c >= 0x68 && c <= 0x71; g.w = x1 - x0 + 1; g.h = y1 - y0 + 1; g.px.resize((size_t)g.w * g.h);
        for (int y = 0; y < g.h; ++y) for (int x = 0; x < g.w; ++x) g.px[y * g.w + x] = a[(y + y0) * w + x + x0];
        g.tot = 0; for (int x = 0; x < 24; ++x) { g.col[x] = 0; if (x < g.w) for (int y = 0; y < g.h; ++y) if (g.px[y * g.w + x] > 1) { g.col[x] |= 1u << y; ++g.tot; } }
        s_tdFont.push_back(g);
    }
    {   /* the clock's colon, a small picture of its own */
        static const char* CL[8] = { "###", "###", " # ", "   ", "   ", "###", "###", " # " }; TdGlyph g; g.ch = L':'; g.thin = true; g.w = 3; g.h = 8; g.tot = 0; g.px.assign(24, 0); memset(g.col, 0, sizeof g.col);
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 3; ++x) if (CL[y][x] == '#') { g.px[y * 3 + x] = 7; g.col[x] |= 1u << y; ++g.tot; } s_tdFont.push_back(g); }
    return !s_tdFont.empty();
}
static uint32_t TdMix(const uint8_t* s, int W, int k, int o, const TdHit& t, bool lower) {
    int r = 0, g = 0, b = 0, n = 0;
    for (int need = 4; need >= 2 && !n; --need) for (int y = 0; y < t.g->h; ++y) if ((y * 2 >= t.g->h) == lower || t.g->h < 6) for (int x = 0; x < t.g->w; ++x) if (t.g->px[y * t.g->w + x] >= need) {
        const uint8_t* p = s + (((size_t)(t.y + y) * k + o) * W * k + (size_t)(t.x + x) * k + o) * 4; r += p[0]; g += p[1]; b += p[2]; ++n; }
    return n ? (uint32_t)(r / n) | (uint32_t)(g / n) << 8 | (uint32_t)(b / n) << 16 : 0xFFFFFF;
}
/* the font: [Graphics] hd_text_font, else Palatino. Sized so that a capital is 11 game pixels tall. */
static char s_tdFace[64] = "Bradley MoF"; static bool s_tdGothic;
static bool TdSelect(const char* face) {
    int size = 16 * HD_K; char got[64] = "";
    for (int pass = 0; pass < 2; ++pass) {
        HFONT f = CreateFontA(-size, 0, 0, 0, pass >= 0 && _stricmp(face, "Palatino Linotype") == 0 ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, face);
        HGDIOBJ old = SelectObject(s_tdDC, f); if (pass) DeleteObject(old);
        GetTextFaceA(s_tdDC, sizeof got, got); if (_stricmp(got, face)) return false;
        GLYPHMETRICS gm; MAT2 m = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
        if (GetGlyphOutlineW(s_tdDC, L'E', GGO_METRICS, &gm, 0, NULL, &m) == GDI_ERROR || !gm.gmBlackBoxY) return false;
        size = size * 11 * HD_K / (int)gm.gmBlackBoxY;
    }
    return true;
}
static FIXED TdFix(double v) { FIXED f; f.value = (short)v; f.fract = (WORD)((v - (int)v) * 65535); return f; }
/* letters already asked from Windows: a caption typed letter by letter redraws its line at every letter */
struct TdShape { bool ok; GLYPHMETRICS gm; std::vector<uint8_t> bm; };
static std::map<uint64_t, TdShape> s_tdShapes;
static const TdShape& TdGet(wchar_t ch, double sx, double sy) {
    uint64_t key = (uint64_t)ch << 40 | (uint64_t)(uint32_t)(sx * 1000 + 0.5) << 20 | (uint32_t)(sy * 1000 + 0.5); auto it = s_tdShapes.find(key); if (it != s_tdShapes.end()) return it->second;
    if (s_tdShapes.size() > 3000) s_tdShapes.clear(); TdShape& t = s_tdShapes[key]; MAT2 m = { TdFix(sx), { 0, 0 }, { 0, 0 }, TdFix(sy) };
    DWORD n = GetGlyphOutlineW(s_tdDC, ch, GGO_GRAY8_BITMAP, &t.gm, 0, NULL, &m); t.ok = n != GDI_ERROR && n; if (t.ok) { t.bm.assign(n, 0); GetGlyphOutlineW(s_tdDC, ch, GGO_GRAY8_BITMAP, &t.gm, n, t.bm.data(), &m); }
    return t; }
static bool TdSizeOf(wchar_t ch, GLYPHMETRICS* gm) {
    static std::map<wchar_t, std::pair<bool, GLYPHMETRICS>> c; auto it = c.find(ch); if (it == c.end()) { MAT2 m = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } }; GLYPHMETRICS g = {}; bool ok = GetGlyphOutlineW(s_tdDC, ch, GGO_METRICS, &g, 0, NULL, &m) != GDI_ERROR && g.gmBlackBoxX; it = c.emplace(ch, std::make_pair(ok, g)).first; }
    *gm = it->second.second; return it->second.first; }
/* draws one character; its ink is centred on cx (big pixels), standing on the baseline unless bottom >= 0. Returns the ink top. */
static int TdPut(wchar_t ch, double sx, double sy, int cx, int baseY, int bottom, int id, int w, int h, std::vector<uint8_t>& cov, std::vector<int>* who) {
    const TdShape& sh = TdGet(ch, sx, sy); if (!sh.ok) return baseY; const GLYPHMETRICS& gm = sh.gm; const std::vector<uint8_t>& bm = sh.bm;
    int pitch = ((int)gm.gmBlackBoxX + 3) & ~3, X = cx - (int)gm.gmBlackBoxX / 2, Y = bottom >= 0 ? bottom - (int)gm.gmBlackBoxY : baseY - gm.gmptGlyphOrigin.y; if (Y < 0) Y = 0;
    for (int y = 0; y < (int)gm.gmBlackBoxY; ++y) for (int x = 0; x < (int)gm.gmBlackBoxX; ++x) {
        int px = X + x, py = Y + y; if (px < 0 || py < 0 || px >= w || py >= h) continue;
        int v = bm[y * pitch + x] * 255 / 64; uint8_t& c = cov[(size_t)py * w + px]; if (v > c) { c = (uint8_t)v; if (who) (*who)[(size_t)py * w + px] = id; }
    }
    return Y;
}
/* coverage of the whole line in the new font */
static void TdRender(const TdLine& L, int W, int H, int ox, int oy, std::vector<uint8_t>& cov, std::vector<int>* who) {
    if (!s_tdDC) { s_tdDC = CreateCompatibleDC(NULL); s_tdGothic = TdSelect(s_tdFace); if (!s_tdGothic) TdSelect("Palatino Linotype"); if (!_stricmp(s_tdFace, "Palatino Linotype")) s_tdGothic = false; }
    const int w = W * HD_K, h = H * HD_K; cov.assign((size_t)w * h, 0); if (who) who->assign((size_t)w * h, -1);
    static const wchar_t UP[] = L"\x00C1\x00C2\x00C3\x00C9\x00CD\x00D3\x00DA", BARE[] = L"AAAEIOU", MARK[] = L"\x00B4^~\x00B4\x00B4\x00B4\x00B4";
    for (size_t i = 0; i < L.hits.size(); ++i) {
        const TdHit& t = L.hits[i]; wchar_t ch = t.g->ch, mark = 0; if (s_tdGothic) if (const wchar_t* u = wcschr(UP, ch)) { ch = BARE[u - UP]; mark = MARK[u - UP]; }
        GLYPHMETRICS gm; if (!TdSizeOf(ch, &gm)) continue;
        double sx = (double)t.g->w * HD_K / gm.gmBlackBoxX, sy = 1; sx = sx < 0.8 ? 0.8 : sx > (s_tdGothic ? 1.35 : 1.2) ? (s_tdGothic ? 1.35 : 1.2) : sx;
        if (t.g->thin) { sy = (double)t.g->h * HD_K / gm.gmBlackBoxY; sx = min((double)t.g->w * HD_K / gm.gmBlackBoxX, sy * 1.25); if (ch == L'1' || ch == L':') sx = min(sx, sy); }
        else if (ch >= L'0' && ch <= L'9') { sy = 11.0 * HD_K / gm.gmBlackBoxY; if (sy < 1) sy = 1; if (sx < sy * 0.8) sx = min(sy * 0.8, (t.g->w + 1.0) * HD_K / gm.gmBlackBoxX); }
        if (mark) sy = 0.84;
        int cx = (t.x + ox) * HD_K + t.g->w * HD_K / 2, base = (L.base + oy) * HD_K;
        /* old-style digits hang under the line: stand them on it */
        int top = TdPut(ch, sx, sy, cx, base, ch >= L'0' && ch <= L'9' ? base : -1, (int)i, w, h, cov, who);
        if (mark) TdPut(mark, 1, 1, cx, 0, max(HD_K * 2, top - 2), (int)i, w, h, cov, who);
    }
}
/* true: s_tdOut holds the strip redrawn at HD_K times its real size */
static bool TextRedraw(const uint8_t* s, int w, int h, int* outW, int* outH) {
    int H = h % 17 == 0 ? 17 : h % 16 == 0 ? 16 : 0; if (!H) return false; int k = h / H; if ((k != 1 && k != 2 && k != 4) || w % k || w / k < 32 || w / k > 330) return false;
    const int W = w / k, o = k == 4 ? 2 : 0; static std::vector<uint8_t> m; m.assign((size_t)W * H, 0); int ink = 0;
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { m[y * W + x] = s[(((size_t)y * k + o) * w + (size_t)x * k + o) * 4 + 3] >= 100; ink += m[y * W + x]; }
    if (ink < 6 || ink > W * H / 2 || !TdLoadFont()) return false;
    if (H == 17) {                                                                  /* the outline of a line already read */
        const TdLine* best = nullptr; int bx = 0, by = 0; double bs = 0.6;
        static std::vector<uint32_t> mc; mc.assign(W, 0); for (int x = 0; x < W; ++x) for (int y = 0; y < 16; ++y) if (m[y * W + x]) mc[x] |= 1u << y;   /* last row: leftovers of the next strip */
        for (const TdLine& L : s_tdLines) if (L.W == W - 1) for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) {
            int hit = 0, exp = 0; for (int x = 0; x < W; ++x) { uint32_t e = L.edge[x - dx + 1] >> (1 - dy) & 0xFFFF; exp += (int)__popcnt(e); hit += (int)__popcnt(e & mc[x]); }
            double r = exp ? (double)hit / (exp + max(0, ink - exp * 2)) : 0; if (r > bs) { bs = r; best = &L; bx = dx; by = dy; }
        }
        if (!best) return false;
        std::vector<uint8_t> c, d; TdRender(*best, W, H, bx, by, c, nullptr); const int hw = W * HD_K, hh = H * HD_K, R = HD_K; d.assign(c.size(), 0);
        std::vector<uint8_t> t(c.size(), 0);                                        /* square grow, corners cut */
        for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) if (c[(size_t)y * hw + x]) for (int q = max(0, x - R); q <= min(hw - 1, x + R); ++q) { uint8_t& v = t[(size_t)y * hw + q]; int f = c[(size_t)y * hw + x] * (abs(q - x) == R ? 1 : 2) / 2; if (f > v) v = (uint8_t)f; }
        for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) if (t[(size_t)y * hw + x]) for (int q = max(0, y - R); q <= min(hh - 1, y + R); ++q) { uint8_t& v = d[(size_t)q * hw + x]; int f = t[(size_t)y * hw + x] * (abs(q - y) == R ? 1 : 2) / 2; if (f > v) v = (uint8_t)f; }
        s_tdOut.assign((size_t)hw * hh * 4, 0);
        for (size_t i = 0; i < c.size(); ++i) { int in = max(0, c[i] * 2 - 255); s_tdOut[i * 4 + 3] = (uint8_t)(d[i] * (255 - in) / 255); }
        *outW = hw; *outH = hh; return true;
    }
    TdLine L; L.W = W; L.mask = m; std::vector<uint8_t> rest(W, 0); int bad = 0; std::vector<int> bases;
    /* each column as bits: comparing a letter costs a few operations instead of a pixel by pixel walk */
    static std::vector<uint32_t> cb; static std::vector<int> cs; cb.assign(W + 1, 0); cs.assign(W + 1, 0);
    for (int x = 0; x < W; ++x) { for (int y = 0; y < H; ++y) if (m[y * W + x]) cb[x] |= 1u << y; cs[x + 1] = cs[x] + (int)__popcnt(cb[x]); }
    for (int x = 0; x < W; ) {
        if (!cb[x]) { ++x; continue; }
        const TdGlyph* bg = nullptr; double bs = 0.74; int by = 0;
        for (const TdGlyph& g : s_tdFont) {
            if (x + g.w > W || (W < 40 && !g.thin)) continue; int box = cs[x + g.w] - cs[x]; if (min(box, g.tot) <= bs * max(box, g.tot)) continue;
            for (int dy = 0; dy + g.h <= H; ++dy) { int hit = 0; for (int q = 0; q < g.w; ++q) hit += (int)__popcnt(g.col[q] << dy & cb[x + q]);
                double r = (double)hit / (g.tot + box - hit); if (r > bs) { bs = r; bg = &g; by = dy; } }
        }
        if (!bg) { rest[x] = 1; if (++bad > 24 && bad > (int)L.hits.size() * 6) return false; ++x; continue; }
        TdHit t = { bg, x, by, 0, 0 }; t.rgb0 = TdMix(s, W, k, o, t, false); t.rgb1 = TdMix(s, W, k, o, t, true); L.hits.push_back(t);
        if (!wcschr(L"gjpqyQJ,;:.'\"*-+=^_~`()[]{}<>/\\$\x00E7\x00C7", bg->ch)) bases.push_back(by + bg->h); x += bg->w;
    }
    if (L.hits.empty() || bad > (int)L.hits.size() * 6 + 8) return false;
    if (bases.empty()) { const TdHit& t = L.hits[0]; L.base = min(H - 2, t.y + t.g->h); } else { std::nth_element(bases.begin(), bases.begin() + bases.size() / 2, bases.end()); L.base = bases[bases.size() / 2]; }
    std::vector<uint8_t> c; std::vector<int> who; TdRender(L, W, H, 0, 0, c, &who); const int hw = W * HD_K, hh = H * HD_K; s_tdOut.assign((size_t)hw * hh * 4, 0);
    for (int y = 0; y < hh; ++y) for (int x = 0; x < hw; ++x) {
        size_t i = (size_t)y * hw + x; uint8_t* q = &s_tdOut[i * 4]; int n = who[i];
        if (n >= 0) { const TdHit& t = L.hits[n]; int f = (y - t.y * HD_K) * 256 / (t.g->h * HD_K); f = f < 0 ? 0 : f > 256 ? 256 : f;
            for (int z = 0; z < 3; ++z) q[z] = (uint8_t)((((t.rgb0 >> z * 8) & 255) * (256 - f) + ((t.rgb1 >> z * 8) & 255) * f) >> 8); q[3] = c[i]; }
        else if (rest[x / HD_K]) memcpy(q, s + ((size_t)(y * k / HD_K) * w + x * k / HD_K) * 4, 4);   /* arrows and other marks: as they were */
    }
    { std::vector<uint32_t> in(W + 4, 0); for (int x = 0; x < W; ++x) for (int y = 0; y < 16; ++y) if (m[y * W + x]) in[x + 2] |= 2u << y;      /* its outline, as bits */
      L.edge.assign(W + 2, 0); for (int a = -1; a <= W; ++a) { uint32_t c0 = in[a + 2]; L.edge[a + 1] = ~c0 & (in[a + 1] | in[a + 3 < W + 4 ? a + 3 : a + 2] | c0 << 1 | c0 >> 1); } }
    if (W < 40) { if (L.hits.size() < 2) return false; for (const TdHit& t : L.hits) if (!t.g->thin) return false; }   /* something this narrow is only read when it is a number */
    ++s_tdGen; if (s_tdLines.size() < 48) s_tdLines.push_back(L); else s_tdLines[s_tdNext++ % 48] = L;
    *outW = hw; *outH = hh; ++s_tdDrawn; return true;
}
