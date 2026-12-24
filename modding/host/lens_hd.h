/* The menus' magnifier in high definition (included by text_hd.h).
 * When the lens appears the game copies the finished screen (320x240) with the CPU and draws the
 * enlarged word from that copy. The same screen is still on the graphics card at full size, so the
 * copy's pieces are swapped for the same pieces of that picture, only if both really show the same. */
static struct { std::vector<uint16_t> snap; std::vector<uint8_t> hd; int w, h; float k; bool ok, flip; uint64_t sig; std::vector<uint8_t> out; int tiles; } s_lens;
static const uint8_t* LensSource(uint8_t* ram) {      /* where the copy is, while a lens object exists */
    for (int i = 0; i < 48; ++i) { uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(ram, o) & 0x7FF) != 0x128) continue;
        uint32_t p = cv64_rd32(ram, o + 0x64); if (!cv64_addr_ok(p, 0x20)) return nullptr; uint32_t a = cv64_rd32(ram, p + 0x14);
        if (!cv64_addr_ok(a, 320 * 240 * 2) || (a & 7)) return nullptr; return ram + (a & 0x7FFFFF); }
    return nullptr; }
static bool LensGrab(const uint8_t* src) {            /* the full size picture that matches the copy */
    s_lens.ok = false; s_lens.snap.resize(320 * 240); const uint32_t* w = (const uint32_t*)src; for (int i = 0; i < 320 * 120; ++i) { s_lens.snap[i * 2] = (uint16_t)(w[i] >> 16); s_lens.snap[i * 2 + 1] = (uint16_t)w[i]; }
    uint8_t* g = (uint8_t*)s_exe_base; uint8_t* list = (uint8_t*)((void* (*)())(g + 0xA1FA0))(); uint8_t* head = *(uint8_t**)list; GLint old = 0, al = 4, rl = 0, pb = 0; double best = 1e9; std::vector<uint8_t> px;
    static void (APIENTRY* bb)(GLenum, unsigned) = (void (APIENTRY*)(GLenum, unsigned))wglGetProcAddress("glBindBuffer");
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old); glGetIntegerv(GL_PACK_ALIGNMENT, &al); glGetIntegerv(GL_PACK_ROW_LENGTH, &rl); glPixelStorei(GL_PACK_ALIGNMENT, 4); glPixelStorei(GL_PACK_ROW_LENGTH, 0); if (bb) { glGetIntegerv(0x88ED, &pb); bb(0x88EB, 0); }
    for (uint8_t* n = *(uint8_t**)head; n != head; n = *(uint8_t**)n) {
        uint8_t* b = n + 16; uint32_t* v = (uint32_t*)b; if (v[2] != 2 || v[3] != 320 || b[0x28] || b[0x29]) continue; uint8_t* t = *(uint8_t**)(b + 0x40); float k = *(float*)(b + 0x20); if (!t || !(k >= 1 && k <= 16)) continue;
        GLint tw = 0, th = 0; glBindTexture(GL_TEXTURE_2D, *(uint32_t*)t); glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &tw); glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &th);
        if (tw < (int)(320 * k) - 1 || th < 200 || tw > 8192 || th > 8192) continue; while (glGetError()) {} px.resize((size_t)tw * th * 4); glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); if (glGetError()) continue;
        for (int f = 0; f < 2; ++f) { double d = 0; int c = 0; for (int y = 6; y < 234; y += 3) { int Y = (int)((y + 0.5f) * k); if (f) Y = th - 1 - Y; if (Y < 0 || Y >= th) continue; for (int x = 6; x < 314; x += 3) {
                const uint8_t* q = &px[((size_t)Y * tw + min(tw - 1, (int)((x + 0.5f) * k))) * 4]; uint16_t s = s_lens.snap[y * 320 + x]; d += abs(q[0] - (s >> 11) * 255 / 31) + abs(q[1] - (s >> 6 & 31) * 255 / 31) + abs(q[2] - (s >> 1 & 31) * 255 / 31); ++c; } }
            d = c ? d / c / 3 : 1e9; if (d < best) { best = d; s_lens.hd = px; s_lens.w = tw; s_lens.h = th; s_lens.k = k; s_lens.flip = f != 0; } }
        if (best < 5) break;
    }
    glBindTexture(GL_TEXTURE_2D, old); glPixelStorei(GL_PACK_ALIGNMENT, al); glPixelStorei(GL_PACK_ROW_LENGTH, rl); if (bb) bb(0x88EB, (unsigned)pb);
    s_lens.ok = best < 12; static int said; if (said++ < 12) HostLog(nullptr, "lens: picture %dx%d scale %.1f flip %d difference %.1f %s", s_lens.w, s_lens.h, s_lens.k, s_lens.flip, best, s_lens.ok ? "used" : "not used"); return s_lens.ok;
}
/* a small 5551 texture on its way to the card: a piece of the copy? then the same piece, sharp */
static const uint8_t* LensTile(const uint16_t* d, int w, int h, int* W, int* H) {
    if (w < 4 || h < 4 || w > 64 || h > 32) return nullptr; uint8_t* ram = s_api.GetRDRAM ? s_api.GetRDRAM() : nullptr; const uint8_t* src = ram ? LensSource(ram) : nullptr; if (!src) return nullptr;
    uint64_t c = 14695981039346656037ull; const uint64_t* q = (const uint64_t*)src; for (int i = 0; i < 320 * 240 / 4; ++i) { c = (c ^ q[i]) * 0x9E3779B97F4A7C15ull; c ^= c >> 29; }
    if (c != s_lens.sig) { s_lens.sig = c; LensGrab(src); } if (!s_lens.ok) return nullptr;
    const uint16_t* s = s_lens.snap.data(); int fx = -1, fy = -1;
    for (int y = 0; y + h <= 240 && fx < 0; ++y) for (int x = 0; x + w <= 320; ++x) if ((s[y * 320 + x] | 1) == (d[0] | 1)) { bool same = true; for (int r = 0; r < h && same; ++r) for (int i = 0; i < w; ++i) if ((s[(y + r) * 320 + x + i] | 1) != (d[r * w + i] | 1)) { same = false; break; } if (same) { fx = x; fy = y; break; } }
    if (fx < 0) return nullptr; const int K = max(2, min(8, (int)(s_lens.k + 0.5f))); *W = w * K; *H = h * K; s_lens.out.resize((size_t)*W * *H * 4);
    for (int y = 0; y < *H; ++y) { int Y = min(s_lens.h - 1, (int)((fy + (y + 0.5f) / K) * s_lens.k)); if (s_lens.flip) Y = s_lens.h - 1 - Y; for (int x = 0; x < *W; ++x) { memcpy(&s_lens.out[((size_t)y * *W + x) * 4], &s_lens.hd[((size_t)Y * s_lens.w + min(s_lens.w - 1, (int)((fx + (x + 0.5f) / K) * s_lens.k))) * 4], 4); s_lens.out[((size_t)y * *W + x) * 4 + 3] = 255; } }
    ++s_lens.tiles; return s_lens.out.data();
}
