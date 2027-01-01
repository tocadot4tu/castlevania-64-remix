/* Whole images swapped on their way to the graphics card: words that the game keeps as pictures (menus,
 * status) and better hair. images.dat: "CVIM", count, then {hash u64, sw, sh, w, h, offset u32}; RGBA pixels. */
struct ImgEnt { uint64_t hash; uint32_t sw, sh, w, h, off; const uint8_t* px; };
static std::vector<ImgEnt> s_img; static std::vector<std::vector<uint8_t>> s_imgFiles;
static uint64_t ImgHash(const uint8_t* d, size_t n) { uint64_t c = 14695981039346656037ull; for (size_t i = 0; i + 8 <= n; i += 8) { uint64_t v; memcpy(&v, d + i, 8); c = (c ^ v) * 1099511628211ull; } return c; }
static void ImgLoad(const char* path) {
    FILE* f = nullptr; if (fopen_s(&f, path, "rb") || !f) return; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); s_imgFiles.emplace_back(n); auto& b = s_imgFiles.back(); size_t got = fread(b.data(), 1, n, f); fclose(f);
    if (got < 8 || memcmp(b.data(), "CVIM", 4)) return; uint32_t c; memcpy(&c, b.data() + 4, 4); int ok = 0;
    for (uint32_t i = 0; i < c && 8 + (i + 1) * 28ull <= got; ++i) { ImgEnt e; const uint8_t* q = b.data() + 8 + i * 28; memcpy(&e.hash, q, 8); memcpy(&e.sw, q + 8, 20); if (e.off + (uint64_t)e.w * e.h * 4 > got) continue; e.px = b.data() + e.off; s_img.push_back(e); ++ok; }
    HostLog(nullptr, "images: %d from %s", ok, path);
}
static const ImgEnt* ImgFind(const void* d, uint32_t w, uint32_t h, int bpp) {
    bool any = false; for (auto& e : s_img) if (e.sw == w && e.sh == h) { any = true; break; } if (!any) return nullptr;
    uint64_t k = ImgHash((const uint8_t*)d, (size_t)w * h * bpp); for (auto& e : s_img) if (e.hash == k && e.sw == w && e.sh == h) return &e; return nullptr;
}
static void ImgInit(bool models) {
    std::string g = s_game_dir, tr = g + "\\mods\\translation_ptbr\\mod.ini"; s_imgFiles.reserve(4);
    if (PtOn()) { ImgLoad((g + "\\mods\\translation_ptbr\\images.dat").c_str()); ImgLoad((g + "\\mods\\translation_ptbr\\images_n64.dat").c_str()); }   /* over the HD pack, and over the game's own pictures */
    if (models) ImgLoad((g + "\\assets\\hair.dat").c_str());
}
