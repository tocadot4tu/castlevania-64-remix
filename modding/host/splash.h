/* The opening screen, redrawn: no Windows frame or menu bar, the original artwork (with the Spacefarer
 * seal of the author of the first remaster) at full size, a gold gothic prompt and floating embers.
 * Right click still opens the exe's own menus. */
static const UINT WM_SPLASH = WM_APP + 0x3A1, WM_UNFRAME = WM_APP + 0x3A2;
struct Ember { float x, y, vx, vy, life, size; };
static struct Splash {
    bool on, full, starting, custom, pt; int w, h, btn, frame; HMENU menu; ULONGLONG t0, startAt; RECT home; bool homeSet;
    std::vector<uint32_t> base, out; std::vector<uint8_t> text[2], glow[2]; RECT tr[2]; Ember e[70];
} s_sp;
static float SpRnd() { static uint32_t r = 0x9E3779B9; r ^= r << 13; r ^= r >> 17; r ^= r << 5; return (r & 0xFFFF) / 65535.0f; }
static HBITMAP SplashDib(HDC dc, int w, int h, uint32_t** px) {
    BITMAPINFO b{}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = w; b.bmiHeader.biHeight = -h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32; return CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void**)px, NULL, 0);
}
static void SplashText(int i, const wchar_t* s, int size, int cy) {      /* mask + soft halo, centred */
    HDC dc = CreateCompatibleDC(NULL); uint32_t* px; HBITMAP bm = SplashDib(dc, s_sp.w, size * 3, &px); HGDIOBJ ob = SelectObject(dc, bm);
    HFONT f = CreateFontA(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, s_tdFace); HGDIOBJ of = SelectObject(dc, f);
    char got[64] = ""; GetTextFaceA(dc, sizeof got, got);
    if (_stricmp(got, s_tdFace)) { SelectObject(dc, of); DeleteObject(f); f = CreateFontA(-size, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, "Palatino Linotype"); of = SelectObject(dc, f); }
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, 0xFFFFFF); SetTextCharacterExtra(dc, size / 14); RECT r = { 0, 0, s_sp.w, size * 3 }; DrawTextW(dc, s, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE); GdiFlush();
    const int W = s_sp.w, H = size * 3, R = max(2, size / 6); auto& t = s_sp.text[i]; auto& g = s_sp.glow[i]; t.resize((size_t)W * H); for (size_t k = 0; k < t.size(); ++k) t[k] = (uint8_t)(px[k] & 255);
    std::vector<int> a(t.begin(), t.end()), b(a.size());
    for (int pass = 0; pass < 4; ++pass) {                                /* box blur, both ways, twice */
        bool v = pass & 1; int n = v ? H : W, m = v ? W : H, st = v ? W : 1, ln = v ? 1 : W;
        for (int q = 0; q < m; ++q) { int sum = 0; for (int k = -R; k < n; ++k) { if (k + R < n) sum += a[(size_t)q * ln + (size_t)(k + R) * st]; if (k - R - 1 >= 0) sum -= a[(size_t)q * ln + (size_t)(k - R - 1) * st]; if (k >= 0) b[(size_t)q * ln + (size_t)k * st] = sum / (2 * R + 1); } }
        a.swap(b);
    }
    g.resize(t.size()); for (size_t k = 0; k < g.size(); ++k) g[k] = (uint8_t)min(255, a[k] * 2);
    s_sp.tr[i] = { 0, cy - H / 2, W, cy - H / 2 + H }; SelectObject(dc, of); DeleteObject(f); SelectObject(dc, ob); DeleteObject(bm); DeleteDC(dc);
}
static void SplashBuild(HWND w) {
    RECT c; GetClientRect(w, &c); if (c.right < 64 || c.bottom < 64) return; if (s_sp.w == c.right && s_sp.h == c.bottom && !s_sp.base.empty()) return;
    s_sp.w = c.right; s_sp.h = c.bottom; const int W = s_sp.w, H = s_sp.h; s_sp.base.assign((size_t)W * H, 0);
    std::string f = std::string(s_game_dir) + "\\assets\\abertura_remix.bmp"; if (GetFileAttributesA(f.c_str()) == INVALID_FILE_ATTRIBUTES) f = std::string(s_game_dir) + "\\assets\\Retro_CASTLE.bmp"; HBITMAP src = (HBITMAP)LoadImageA(NULL, f.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION); BITMAP bi{};
    if (src && GetObjectA(src, sizeof bi, &bi)) {
        HDC a = CreateCompatibleDC(NULL), b = CreateCompatibleDC(NULL); uint32_t* px; HBITMAP d = SplashDib(a, W, H, &px); HGDIOBJ oa = SelectObject(a, d), ob = SelectObject(b, src);
        double k = min((double)W / bi.bmWidth, (double)H / bi.bmHeight); int iw = (int)(bi.bmWidth * k + .5), ih = (int)(bi.bmHeight * k + .5);   /* whole picture: the seal is never cut */
        SetStretchBltMode(a, HALFTONE); SetBrushOrgEx(a, 0, 0, NULL); StretchBlt(a, (W - iw) / 2, (H - ih) / 2, iw, ih, b, 0, 0, bi.bmWidth, bi.bmHeight, SRCCOPY); GdiFlush();
        memcpy(s_sp.base.data(), px, (size_t)W * H * 4); SelectObject(a, oa); SelectObject(b, ob); DeleteObject(d); DeleteDC(a); DeleteDC(b);
    }
    if (src) DeleteObject(src);
    {   /* seals and credits, in picture coordinates (1920x1080): base by Spacefarer, improvements by Toca do Tatu */
        std::string tr = std::string(s_game_dir) + "\\mods\\translation_ptbr\\mod.ini"; bool pt = GetPrivateProfileIntA("Mod", "Enabled", 0, tr.c_str()) != 0;
        double k = min(W / 1920.0, H / 1080.0); double ox = (W - 1920 * k) / 2, oy = (H - 1080 * k) / 2; HDC a = CreateCompatibleDC(NULL); uint32_t* px; HBITMAP d = SplashDib(a, W, H, &px); HGDIOBJ oa = SelectObject(a, d); memcpy(px, s_sp.base.data(), (size_t)W * H * 4);
        std::string tf = std::string(s_game_dir) + "\\assets\\toca_do_tatu.bmp"; HBITMAP ts = (HBITMAP)LoadImageA(NULL, tf.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION); DIBSECTION ds;
        if (ts && GetObjectA(ts, sizeof ds, &ds) == sizeof ds && ds.dsBm.bmBitsPixel == 32 && ds.dsBm.bmBits) {
            const int SW = ds.dsBm.bmWidth, SH = ds.dsBm.bmHeight; const uint8_t* sp = (const uint8_t*)ds.dsBm.bmBits;   /* bottom-up */
            int D = (int)(296 * k), X = (int)(ox + 1648 * k) - D / 2, Y = (int)(oy + 500 * k) - D / 2;
            for (int y = 0; y < D; ++y) for (int x = 0; x < D; ++x) {                /* premultiplied, area average */
                int x0 = x * SW / D, x1 = max(x0 + 1, (x + 1) * SW / D), y0 = y * SH / D, y1 = max(y0 + 1, (y + 1) * SH / D), c[4] = {}, n = 0;
                for (int v = y0; v < y1; ++v) for (int u = x0; u < x1; ++u) { const uint8_t* q = sp + ((size_t)(SH - 1 - v) * SW + u) * 4; for (int z = 0; z < 4; ++z) c[z] += q[z]; ++n; }
                if (X + x < 0 || Y + y < 0 || X + x >= W || Y + y >= H) continue; uint32_t& p = px[(size_t)(Y + y) * W + X + x]; int ia = 255 - c[3] / n; uint32_t o = 0;
                for (int z = 0; z < 3; ++z) o |= (uint32_t)min(255, c[z] / n + (int)(p >> z * 8 & 255) * ia / 255) << z * 8; p = o; }
        }
        if (ts) DeleteObject(ts);
        HFONT f = CreateFontA(-(int)(30 * k), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, s_tdFace); HGDIOBJ of = SelectObject(a, f); SetBkMode(a, TRANSPARENT); SetTextCharacterExtra(a, max(1, (int)(2 * k)));
        const wchar_t* L[2] = { pt ? L"Melhorias por" : L"Improvements by", pt ? L"Base e c\x00F3" L"digo-fonte por" : L"Base and source code by" }; int cy[2] = { 326, 744 };
        for (int i = 0; i < 2; ++i) for (int z = 1; z >= 0; --z) { int e = z ? max(1, (int)(2 * k)) : 0; RECT r = { (int)(ox + 1398 * k) + e, (int)(oy + (cy[i] - 24) * k) + e, (int)(ox + 1898 * k) + e, (int)(oy + (cy[i] + 24) * k) + e }; SetTextColor(a, z ? RGB(0, 0, 0) : RGB(240, 206, 138)); DrawTextW(a, L[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP); }
        SelectObject(a, of); DeleteObject(f); f = CreateFontA(-(int)(26 * k), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, "Segoe UI"); of = SelectObject(a, f); SetTextCharacterExtra(a, 0);
        {   /* the YouTube badge (red, white play sign) and the channel name, centred together */
            const wchar_t* ch = L"@Toca_Tatu"; SIZE ts2; GetTextExtentPoint32W(a, ch, lstrlenW(ch), &ts2); float bw = (float)(46 * k), bh = (float)(32 * k), gap = (float)(12 * k), x0 = (float)(ox + 1648 * k) - (bw + gap + ts2.cx) / 2, y0 = (float)(oy + 675 * k) - bh / 2; int tx = (int)(x0 + bw + gap);
            for (int z = 1; z >= 0; --z) { int e = z ? max(1, (int)(2 * k)) : 0; RECT r = { tx + e, (int)(oy + 654 * k) + e, tx + ts2.cx + 8 + e, (int)(oy + 696 * k) + e }; SetTextColor(a, z ? RGB(0, 0, 0) : RGB(255, 255, 255)); DrawTextW(a, ch, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP); }
            GdiFlush(); float rad = bh * .26f;
            for (int y = max(0, (int)y0 - 1); y < min(H, (int)(y0 + bh) + 2); ++y) for (int x = max(0, (int)x0 - 1); x < min(W, (int)(x0 + bw) + 2); ++x) {
                int red = 0, wh = 0;
                for (int s = 0; s < 16; ++s) { float u = x + (s % 4 + .5f) / 4 - x0, v = y + (s / 4 + .5f) / 4 - y0; float qx = fabsf(u - bw / 2) - bw / 2 + rad, qy = fabsf(v - bh / 2) - bh / 2 + rad; if (qx > rad || qy > rad || (qx > 0 && qy > 0 && qx * qx + qy * qy > rad * rad)) continue;
                    ++red; float tu = (u - bw * .40f) / (bw * .25f), tv = fabsf(v - bh / 2) / (bh * .24f); if (tu >= 0 && tu + tv <= 1) ++wh; }
                if (!red) continue; uint32_t& o = px[(size_t)y * W + x]; int nn = 16 - red, rr = red - wh;
                int B = ((int)(o & 255) * nn + 255 * wh) / 16, G = ((int)(o >> 8 & 255) * nn + 255 * wh) / 16, R = ((int)(o >> 16 & 255) * nn + 255 * wh + 255 * rr) / 16; o = B | G << 8 | R << 16; }
        }
        GdiFlush(); memcpy(s_sp.base.data(), px, (size_t)W * H * 4); SelectObject(a, of); DeleteObject(f); SelectObject(a, oa); DeleteObject(d); DeleteDC(a);
    }
    for (int y = 0; y < H; ++y) {                                         /* a dark floor under the prompt, only in the middle */
        float v = (y - H * 0.80f) / (H * 0.12f); if (v <= 0) continue; if (v > 1) v = 1;
        for (int x = 0; x < W; ++x) { float u = 1 - fabsf(x - W * 0.5f) / (W * 0.33f); if (u <= 0) continue; int q = (int)(256 * (1 - 0.72f * v * min(1.0f, u * 2.2f))); uint32_t& p = s_sp.base[(size_t)y * W + x];
            p = ((p & 255) * q >> 8) | ((p >> 8 & 255) * q >> 8) << 8 | ((p >> 16 & 255) * q >> 8) << 16; }
    }
    std::string tr = std::string(s_game_dir) + "\\mods\\translation_ptbr\\mod.ini"; s_sp.pt = GetPrivateProfileIntA("Mod", "Enabled", 0, tr.c_str()) != 0;
    SplashText(0, s_sp.pt ? L"Pressione Espa\x00E7o ou Start" : L"Press Space or Start", H / 17, (int)(H * 0.915f));
    SplashText(1, s_sp.pt ? L"Carregando..." : L"Loading...", H / 17, (int)(H * 0.915f));
    for (Ember& e : s_sp.e) e.life = 0;
}
static void SplashCompose() {
    const int W = s_sp.w, H = s_sp.h; ULONGLONG now = GetTickCount64(); double t = (now - s_sp.t0) / 1000.0; s_sp.out = s_sp.base; ++s_sp.frame;
    for (Ember& e : s_sp.e) {
        if (e.life <= 0) { e.x = SpRnd() * W; e.y = H * (0.75f + 0.3f * SpRnd()); e.vx = (SpRnd() - .5f) * W * .0012f; e.vy = -(0.0008f + 0.002f * SpRnd()) * H; e.life = 0.4f + SpRnd() * 0.6f; if (s_sp.frame == 1) e.y = SpRnd() * H; e.size = H * (0.002f + 0.0035f * SpRnd()); }
        e.x += e.vx + sinf((float)t * 1.7f + e.size * 9) * W * .0004f; e.y += e.vy; e.life -= 0.0042f; if (e.y < -9) e.life = 0;
        float a = min(1.0f, e.life * 3) * (0.65f + 0.35f * sinf((float)t * 7 + e.vx * 50)); int R = (int)(e.size * 3) + 1;
        for (int y = max(0, (int)e.y - R); y <= min(H - 1, (int)e.y + R); ++y) for (int x = max(0, (int)e.x - R); x <= min(W - 1, (int)e.x + R); ++x) {
            float d = ((x - e.x) * (x - e.x) + (y - e.y) * (y - e.y)) / (e.size * e.size), v = a * (d < 1 ? 1 : 1 / (d * d + .2f) * (d < 9 ? 1 - d / 9 : 0)); if (v < .02f) continue; if (v > 1) v = 1;
            uint32_t& p = s_sp.out[(size_t)y * W + x]; int b = min(255, (int)((p & 255) + 60 * v)), g = min(255, (int)((p >> 8 & 255) + 150 * v)), r = min(255, (int)((p >> 16 & 255) + 255 * v)); p = b | g << 8 | r << 16; }
    }
    int i = s_sp.starting ? 1 : 0; float pulse = 0.72f + 0.28f * sinf((float)t * 2.6f); const RECT& q = s_sp.tr[i]; int th = q.bottom - q.top;
    for (int y = max(0, (int)q.top); y < min(H, (int)q.bottom); ++y) {
        float f = (float)(y - q.top) / th; f = (f - .36f) / .30f; f = f < 0 ? 0 : f > 1 ? 1 : f; int cr = 255, cg = (int)(238 - 92 * f), cb = (int)(176 - 140 * f);   /* pale gold to deep gold */
        for (int x = 0; x < W; ++x) { size_t k = (size_t)(y - q.top) * W + x; int m = s_sp.text[i][k], g = s_sp.glow[i][k]; if (!m && !g) continue; uint32_t& p = s_sp.out[(size_t)y * W + x];
            int b = p & 255, gg = p >> 8 & 255, r = p >> 16 & 255, ga = (int)(g * pulse * .8f); r = min(255, r + 190 * ga / 255); gg = min(255, gg + 62 * ga / 255); b = min(255, b + 8 * ga / 255);
            m = (int)(m * (0.8f + 0.2f * pulse)); r += (cr - r) * m / 255; gg += (cg - gg) * m / 255; b += (cb - b) * m / 255; p = b | gg << 8 | r << 16; }
    }
    int s = max(28, H / 26);                                              /* minimise and close, top right */
    for (int n = 0; n < 2; ++n) { int cx = W - s / 2 - (n ? 0 : s) - s / 3, cy = s / 2 + s / 3, a = s / 5; float v = s_sp.btn == n + 1 ? 1 : .45f;
        for (int k = -a; k <= a; ++k) for (int z = 0; z < 2; ++z) for (int m = 0; m < (n ? 2 : 1); ++m) { int x = cx + k + (n ? z : 0), y = cy + (n ? (m ? -k : k) : z); if (x < 0 || y < 0 || x >= W || y >= H) continue; uint32_t& p = s_sp.out[(size_t)y * W + x]; int c = (int)(255 * v); int b = max((int)(p & 255), c * 3 / 4), g = max((int)(p >> 8 & 255), c * 9 / 10), r = max((int)(p >> 16 & 255), c); p = b | g << 8 | r << 16; } }
    double in = t / 0.7; if (in < 1) { int k = (int)(in * 256); for (uint32_t& p : s_sp.out) p = ((p & 255) * k >> 8) | ((p >> 8 & 255) * k >> 8) << 8 | ((p >> 16 & 255) * k >> 8) << 16; }
    char f[MAX_PATH]; if (s_sp.frame == 70 && GetEnvironmentVariableA("CV64_SPLASHGRAB", f, sizeof f)) { FILE* o; if (!fopen_s(&o, f, "wb")) { BITMAPFILEHEADER h{}; BITMAPINFOHEADER b{}; h.bfType = 0x4D42; h.bfOffBits = 54; h.bfSize = 54 + W * H * 4; b.biSize = 40; b.biWidth = W; b.biHeight = -H; b.biPlanes = 1; b.biBitCount = 32; fwrite(&h, 14, 1, o); fwrite(&b, 40, 1, o); fwrite(s_sp.out.data(), 4, (size_t)W * H, o); fclose(o); } }
}
static void SplashPaint(HWND w, HDC dc) {
    SplashBuild(w); if (s_sp.base.empty()) return; SplashCompose();
    BITMAPINFO b{}; b.bmiHeader.biSize = sizeof b.bmiHeader; b.bmiHeader.biWidth = s_sp.w; b.bmiHeader.biHeight = -s_sp.h; b.bmiHeader.biPlanes = 1; b.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(dc, 0, 0, s_sp.w, s_sp.h, 0, 0, 0, s_sp.h, s_sp.out.data(), &b, DIB_RGB_COLORS);
}
static int SplashButton(LPARAM lp) { int x = (short)LOWORD(lp), y = (short)HIWORD(lp), s = max(28, s_sp.h / 26), r = s_sp.w - s / 3 - x; return y > s + s / 3 || r < 0 || r > 2 * s ? 0 : r < s ? 2 : 1; }
static bool SplashIdle() { typedef int (__cdecl *CoreCmd)(int, int, void*); static CoreCmd cmd = (CoreCmd)GetProcAddress(GetModuleHandleA(NULL), "CoreDoCommand"); int st = 1; if (cmd) cmd(9, 1, &st); return st == 1; }
static void SplashFrame(HWND w) {                                         /* back to a normal window, without the menu bar */
    s_sp.custom = false; SetWindowLongPtrA(w, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE); RECT r = s_sp.home;
    SetWindowPos(w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
/* true: handled */
static bool SplashProc(HWND w, UINT m, WPARAM wp, LPARAM lp, LRESULT* res) {
    *res = 0;
    if (m == WM_SPLASH) {
        if (!s_sp.homeSet) { GetWindowRect(w, &s_sp.home); s_sp.homeSet = true; s_sp.menu = GetMenu(w); }
        { std::string i = std::string(s_game_dir) + "\\assets\\castlevania64_remix.ico"; for (int b = 0; b < 2; ++b) if (HANDLE ic = LoadImageA(NULL, i.c_str(), IMAGE_ICON, GetSystemMetrics(b ? SM_CXICON : SM_CXSMICON), GetSystemMetrics(b ? SM_CYICON : SM_CYSMICON), LR_LOADFROMFILE)) SendMessageA(w, WM_SETICON, b, (LPARAM)ic); }   /* title bar and taskbar */
        s_sp.full = wp != 0; s_sp.on = true; s_sp.t0 = GetTickCount64(); MONITORINFO mi; mi.cbSize = sizeof mi; GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi); RECT c, r; GetClientRect(w, &c); r = mi.rcMonitor;
        if (!s_sp.full) { int x = (s_sp.home.left + s_sp.home.right) / 2, y = (s_sp.home.top + s_sp.home.bottom) / 2; r = { x - c.right / 2, y - c.bottom / 2, x - c.right / 2 + c.right, y - c.bottom / 2 + c.bottom }; }
        SetMenu(w, NULL); SetWindowLongPtrA(w, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_MINIMIZEBOX | WS_SYSMENU); s_sp.custom = true;
        SetWindowPos(w, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER); SetWindowTextA(w, "Castlevania 64 REMIX"); SetTimer(w, 0x5A1, 33, NULL); InvalidateRect(w, NULL, FALSE); return true;
    }
    if (m == WM_UNFRAME) {                                                /* the game drew its first picture */
        *(volatile bool*)(s_exe_base + 0x63069D) = false;                 /* the exe's own full screen flag: always on after loading */
        if (s_sp.custom && !s_sp.full) SplashFrame(w);
        else if (s_sp.custom) { SetWindowLongPtrA(w, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE); s_sp.custom = false; PostMessageA(w, WM_SYSKEYDOWN, VK_RETURN, (LPARAM)0x201C0001); }
        return true;
    }
    if (m == WM_SETTEXT) { *res = DefWindowProcA(w, m, 0, (LPARAM)"Castlevania 64 REMIX"); return true; }
    if (s_sp.homeSet && !s_sp.custom && s_gameStarted && m == WM_STYLECHANGED && wp == (WPARAM)(LONG_PTR)GWL_STYLE) {   /* left full screen: the saved size was the whole monitor */
        const STYLESTRUCT* s = (const STYLESTRUCT*)lp; if ((s->styleOld & WS_POPUP) && (s->styleNew & WS_CAPTION)) PostMessageA(w, WM_SPLASH + 2, 0, 0); return false; }
    if (m == WM_SPLASH + 2) { SetMenu(w, NULL); SplashFrame(w); return true; }
    if (s_sp.on && s_gameStarted && !s_sp.starting && !SplashIdle()) s_sp.starting = true;
    if (s_sp.on && s_gameStarted && m == WM_TIMER && wp == 0x5A1) { KillTimer(w, wp); s_sp.on = false; s_sp.starting = false; s_sp.base.clear(); s_sp.base.shrink_to_fit(); s_sp.out.clear(); s_sp.out.shrink_to_fit(); s_sp.w = 0; return true; }
    if (!s_sp.on) {
        if (m == WM_PAINT && s_sp.homeSet && s_gameStarted && SplashIdle()) { InterlockedExchange(&s_gameStarted, 0); s_sp.on = true; s_sp.starting = false; s_sp.t0 = GetTickCount64(); SetTimer(w, 0x5A1, 33, NULL); }   /* Esc: back here */
        else return false;
    }
    switch (m) {
    case WM_ERASEBKGND: *res = 1; return true;
    case WM_TIMER: if (wp != 0x5A1) return false; if (s_sp.starting && GetTickCount64() - s_sp.startAt > 3000 && SplashIdle()) s_sp.starting = false; { HDC dc = GetDC(w); SplashPaint(w, dc); ReleaseDC(w, dc); } return true;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps); SplashPaint(w, dc); EndPaint(w, &ps); } return true;
    case WM_KEYDOWN: if (wp == VK_SPACE) { s_sp.starting = true; s_sp.startAt = GetTickCount64(); HDC dc = GetDC(w); SplashPaint(w, dc); ReleaseDC(w, dc); } return false;
    case WM_MOUSEMOVE: s_sp.btn = SplashButton(lp); SetCursor(LoadCursorA(NULL, (LPCSTR)(s_sp.btn ? IDC_HAND : IDC_ARROW))); return false;
    case WM_LBUTTONDOWN: { int b = SplashButton(lp); if (b == 2) PostMessageA(w, WM_CLOSE, 0, 0); else if (b == 1) ShowWindow(w, SW_MINIMIZE); else if (!s_sp.full) { ReleaseCapture(); SendMessageA(w, WM_NCLBUTTONDOWN, HTCAPTION, 0); } } return true;
    case WM_RBUTTONUP: if (s_sp.menu) { HMENU p = CreatePopupMenu(); int n = GetMenuItemCount(s_sp.menu); for (int i = 0; i < n; ++i) { char t[64] = ""; GetMenuStringA(s_sp.menu, i, t, sizeof t, MF_BYPOSITION); AppendMenuA(p, MF_POPUP, (UINT_PTR)GetSubMenu(s_sp.menu, i), t); }
        POINT c; GetCursorPos(&c); TrackPopupMenu(p, 0, c.x, c.y, 0, w, NULL); while (GetMenuItemCount(p) > 0) RemoveMenu(p, 0, MF_BYPOSITION); DestroyMenu(p); } return true;
    case WM_WINDOWPOSCHANGING: { WINDOWPOS* p = (WINDOWPOS*)lp; if (s_sp.starting && s_sp.custom && !(p->flags & SWP_NOSIZE)) p->flags |= SWP_NOSIZE; } return false;   /* the plugin resizes the window while loading */
    }
    return false;
}
