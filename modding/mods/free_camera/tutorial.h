/* Tutorial (included by free_camera.cpp). Small plates at the bottom of the screen that fade in and out. The basic commands
 * come first, when the first stage starts from its beginning; the others wait for the moment they are useful (an item close
 * by, an enemy in view, a drop ahead...) and show once. What was already shown is kept in tutorial_visto.ini, so they go on
 * after a save is loaded. The key names come from the player's own bindings. */
static struct { int enabled, skip; float hold; char file[MAX_PATH]; } tut;
enum { TUT_MOVE = 1, TUT_WALK = 2, TUT_JUMP = 4, TUT_DUCK = 8, TUT_HIT = 16, TUT_SUB = 32, TUT_USE = 64, TUT_AIM = 128, TUT_LOCK = 256, TUT_DODGE = 512, TUT_SPECIAL = 1024, TUT_MAP = 2048, TUT_SKIP = 4096, TUT_SAVE = 8192, TUT_RUN = 16384, TUT_CAM = 32768, TUT_CAMTIP = 65536 };
static volatile LONG s_tutCtx, s_tutActive;   /* what is around the player now (TutContext); tutorial running */
static volatile LONG s_tutDone;          /* what the player has done, set on the input thread, read when drawing */
static bool s_styleUsed; static bool SpecialOn();
static void TutInput(uint32_t keys) {
    static bool skipWas; if (!tut.enabled) return; LONG d = 0; bool f = GameHasFocus(); auto K = [&](int k) { return f && k && (GetAsyncKeyState(k) & 0x8000); };
    int x = cv64_keys_get_x(keys), y = cv64_keys_get_y(keys), m = x * x + y * y;
    if (m > 60 * 60) d |= TUT_MOVE; if (m > 15 * 15 && m < 50 * 50 && GetAsyncKeyState(cfg.walk_key) & 0x8000) d |= TUT_WALK; if (s_running) d |= TUT_RUN;
    if (InputStyle() != 4 && m > 15 * 15 && m < 50 * 50) d |= TUT_WALK; if (SpecialOn()) d |= TUT_SPECIAL; if (keys & CV64_BTN_A) d |= TUT_JUMP; if (keys & CV64_BTN_Z) d |= TUT_DUCK; if (keys & CV64_BTN_B) d |= TUT_HIT; if (keys & CV64_BTN_D_C) d |= TUT_SUB;
    if (st.aim > 0.8f) d |= TUT_AIM; if (st.lockObj) d |= TUT_LOCK; if (s_styleUsed) d |= TUT_CAM; if (st.dodgeStart) d |= TUT_DODGE; if ((s_tutCtx & TUT_SPECIAL) && K(cfg.special_key)) d |= TUT_SPECIAL; if (K(mm.key)) d |= TUT_MAP;
    bool s = K(tut.skip); if (s && !skipWas) d |= TUT_SKIP; skipWas = s; if (d) InterlockedOr(&s_tutDone, d);
}
static int ledge_on(); static int StyleKey();
static std::wstring TutKey(int k) {
    switch (k) { case VK_LBUTTON: return mm.pt ? L"Mouse esquerdo" : L"Left mouse"; case VK_RBUTTON: return mm.pt ? L"Mouse direito" : L"Right mouse"; case VK_SPACE: return mm.pt ? L"Espa\u00E7o" : L"Space";
        case VK_SHIFT: case VK_LSHIFT: return L"Shift"; case VK_CONTROL: case VK_LCONTROL: return L"Ctrl"; case VK_TAB: return L"Tab"; case VK_RETURN: return L"Enter"; case VK_BACK: return L"Backspace"; case VK_MBUTTON: return mm.pt ? L"Mouse do meio" : L"Middle mouse"; }
    if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z')) return std::wstring(1, (wchar_t)k);
    wchar_t n[40]; if (GetKeyNameTextW((LONG)(MapVirtualKeyW(k, 0) << 16), n, 40) > 0) return n; return L"?";
}
/* a controller button as the plates show it: "#name" is a picture of icones\\, the rest a key cap. Buttons a b x y by place (bottom, right, left, top) */
static std::wstring PadCap(const char* b) {
    int s = InputStyle(); if (s < 1 || s > 3) s = 2; static const char* const F[4] = { "", "ps_", "xbox_", "switch_" }; if (!b[1]) { std::string n = std::string("#") + F[s] + b; return L"{" + std::wstring(n.begin(), n.end()) + L"}"; }
    static const struct { const char* k; const wchar_t* n[3]; } N[] = { { "lt", { L"L2", L"LT", L"ZL" } }, { "rt", { L"R2", L"RT", L"ZR" } }, { "lb", { L"L1", L"LB", L"L" } }, { "rb", { L"R1", L"RB", L"R" } }, { "l3", { L"L3", L"L3", L"L3" } }, { "r3", { L"R3", L"R3", L"R3" } }, { "back", { L"Touchpad", L"View", L"\u2212" } }, { "up", { L"\u2191", L"\u2191", L"\u2191" } }, { "down", { L"\u2193", L"\u2193", L"\u2193" } }, { "left", { L"\u2190", L"\u2190", L"\u2190" } }, { "right", { L"\u2192", L"\u2192", L"\u2192" } } };
    if (!strcmp(b, "ls")) return mm.pt ? L"{Anal\u00F3gico esq.}" : L"{Left stick}"; for (auto& e : N) if (!strcmp(b, e.k)) return std::wstring(L"{") + e.n[s - 1] + L"}"; return L"{?}"; }
/* the button the player chose for an action (mods\\host.ini [Pad]); empty when it has none */
static std::wstring PadAct(const char* act) { static const char* (*f)(const char*) = (const char* (*)(const char*))HostFn("CV64ModHost_PadBind"); const char* b = f ? f(act) : "none"; return strcmp(b, "none") ? PadCap(b) : std::wstring(); }
struct CapPic { int w, h; unsigned char* px; };
static const CapPic* CapPicture(const std::wstring& name) { static std::vector<std::pair<std::wstring, CapPic>> all; for (auto& e : all) if (e.first == name) return e.second.px ? &e.second : nullptr;
    char p[MAX_PATH]; GetModuleFileNameA(nullptr, p, MAX_PATH); char* c = strrchr(p, '\\'); if (c) snprintf(c, MAX_PATH - (c - p), "\\mods\\free_camera\\icones\\%s.png", std::string(name.begin(), name.end()).c_str()); CapPic q = {}; if (!LoadPngRGBA(p, &q.w, &q.h, &q.px)) { q.px = nullptr; api->Log("free_camera", "button picture missing: %s", p); } all.push_back({ name, q }); return q.px ? &all.back().second : nullptr; }
static int TutBind(int i, int def) {
    static char ini[MAX_PATH]; if (!ini[0]) { GetModuleFileNameA(nullptr, ini, MAX_PATH); char* s = strrchr(ini, '\\'); if (s) strcpy(s, "\\patches\\cv64_input.ini"); }
    char k[32]; snprintf(k, sizeof k, "Button_%d_Keyboard", i); return GetPrivateProfileIntA("Default", k, def, ini);
}
/* "{key}" draws a key cap, the rest is text */
struct TutStep { LONG need; bool ctx; std::wstring text; };
static std::vector<TutStep> s_tutSteps;
static void TutBuild() {
    auto C = [](const std::wstring& s) { return L"{" + s + L"}"; }; bool p = mm.pt; s_tutSteps.clear(); auto add = [&](LONG n, bool ctx, const std::wstring& t) { if (t.empty() || t[0] == L' ') return; /* no button for it */ TutStep q = { n, ctx, t }; s_tutSteps.push_back(q); };
    char h[MAX_PATH]; GetModuleFileNameA(nullptr, h, MAX_PATH); { char* s = strrchr(h, '\\'); if (s) strcpy(s, "\\mods\\host.ini"); } int walk = GetPrivateProfileIntA("Keys", "walk_key", VK_LCONTROL, h);
    bool pad = InputStyle() != 4; auto K = [&](const char* b, int k) { return pad ? PadAct(b) : C(TutKey(k)); };
    std::wstring aim = K("aim", cfg.aim_button), jump = K("jump", TutBind(0, VK_SPACE)), use = K("use", TutBind(9, 'E')), ls = PadCap("ls");
    add(TUT_MOVE, false, (pad ? ls : C(L"A") + C(L"S") + C(L"D") + C(L"W")) + (p ? L" Andar" : L" Move"));
    if (cfg.run_key && cfg.run_speed > 1.0f) add(TUT_RUN, false, K("run", cfg.run_key) + (p ? L" Correr" : L" Run"));
    add(TUT_JUMP, false, jump + (p ? L" Pular" : L" Jump"));
    add(TUT_DUCK, false, K("crouch", TutBind(3, 'C')) + (p ? L" Abaixar   |   andando: deslizar" : L" Crouch   |   while moving: slide"));
    add(TUT_HIT, false, K("attack", TutBind(1, VK_LBUTTON)) + (p ? L" Atacar" : L" Attack") + (PadAct("short_attack").empty() || !pad ? std::wstring() : L"   |   " + PadAct("short_attack") + (p ? L" Ataque curto" : L" Close attack")));
    add(TUT_CAM, false, (InputStyle() == 4 ? std::wstring(L"{1}{2}{3}{4}") : PadAct("camera_style")) + (p ? L" Trocar o estilo da c\u00E2mera" : L" Change the camera style"));
    if (!pad || !PadAct("camera_style").empty()) add(TUT_CAMTIP, false, (p ? L"Se em algum lugar a c\u00E2mera turvar o seu caminho, deixe a original guiar seus passos " : L"Should the view ever cloud your path, let the original camera guide your steps ") + (pad ? PadAct("camera_style") : C(L"2")));
    /* in order of urgency */
    if (walk && ledge_on()) add(TUT_WALK, true, (pad && PadAct("walk").empty() ? (p ? L"Incline pouco " : L"Tilt slightly ") : p ? L"Segure " : L"Hold ") + (!pad ? C(TutKey(walk)) : PadAct("walk").empty() ? ls : PadAct("walk")) + (p ? L" para andar devagar, sem cair" : L" to walk slowly, without falling"));
    if (cfg.special_enabled) add(TUT_SPECIAL, true, K("special", cfg.special_key) + (p ? L" Especial   |   parado" : L" Special   |   standing still"));
    if (cfg.aim_enabled) {
        if (cfg.aim_lock_wheel) add(TUT_LOCK, true, K("lock", cfg.aim_lock_key) + (pad ? (p ? L" Travar no inimigo   |   anal\u00F3gico direito troca" : L" Lock on   |   right stick switches") : p ? L" Travar no inimigo   |   roda do mouse troca" : L" Lock on   |   mouse wheel switches"));
        if (cfg.aim_dodge && !jump.empty()) add(TUT_DODGE, true, (pad ? ls : C(L"A") + (p ? L"ou " : L"or ") + C(L"D")) + L"+ " + jump + (p ? L" Esquivar" : L" Dodge"));
        if (!aim.empty()) add(TUT_AIM, true, (p ? L"Segure " : L"Hold ") + aim + (p ? L" Mira precisa" : L" Precise aim") + (pad ? L"   |   " + PadAct("attack") + (p ? L" Atirar" : L" Fire") : L""));
    }
    add(TUT_SAVE, true, use + (p ? L" Salvar o jogo" : L" Save the game"));
    add(TUT_USE, true, use + (p ? L" Pegar ou usar" : L" Pick up or use"));
    add(TUT_SUB, true, K("subweapon", TutBind(7, 'F')) + (p ? L" Arma secund\u00E1ria" : L" Subweapon") + (pad && !(PadAct("weapon_prev") + PadAct("weapon_next")).empty() ? L"   |   " + PadAct("weapon_prev") + PadAct("weapon_next") + (p ? L" Trocar" : L" Switch") : std::wstring()));
}
static unsigned s_tutTex, s_tutProg; static int s_tutW, s_tutH, s_tutLoc;
static bool TutShader() {
    static int ok; if (ok) return ok > 0; if (!pglUniform4f) *(void**)&pglUniform4f = (void*)wglGetProcAddress("glUniform4f"); if (!pglUniform4f || !s_hbProg) return false; ok = -1; const char* g = (const char*)glGetString(0x8B8C); int a = 1, b = 10; if (g) sscanf(g, "%d.%d", &a, &b); bool m = a * 100 + b >= 140;
    const char* vs = m ? "#version 140\nin vec2 aPos; in vec2 aUV; out vec2 v; void main(){ v=aUV; gl_Position=vec4(aPos,0.0,1.0); }\n" : "#version 110\nattribute vec2 aPos; attribute vec2 aUV; varying vec2 v; void main(){ v=aUV; gl_Position=vec4(aPos,0.0,1.0); }\n";
    const char* fs = m ? "#version 140\nin vec2 v; out vec4 o; uniform sampler2D uTex; uniform vec4 uA; void main(){ o=texture(uTex,v)*uA; }\n" : "#version 110\nvarying vec2 v; uniform sampler2D uTex; uniform vec4 uA; void main(){ gl_FragColor=texture2D(uTex,v)*uA; }\n";
    unsigned V = pglCreateShader(0x8B31), F = pglCreateShader(0x8B30); int r = 0; pglShaderSource(V, 1, &vs, nullptr); pglCompileShader(V); pglShaderSource(F, 1, &fs, nullptr); pglCompileShader(F);
    s_tutProg = pglCreateProgram(); pglAttachShader(s_tutProg, V); pglAttachShader(s_tutProg, F); pglBindAttribLocation(s_tutProg, 0, "aPos"); pglBindAttribLocation(s_tutProg, 1, "aUV"); pglLinkProgram(s_tutProg); pglGetProgramiv(s_tutProg, 0x8B82, &r);
    if (!r) { api->Log("free_camera", "tutorial: shader failed"); return false; } s_tutLoc = pglGetUniformLocation(s_tutProg, "uA"); ok = 1; return true;
}
/* paints the plate: dark rounded box with a gold line, ivory key caps, text drawn by Windows. Leaves the texture bound. */
static bool s_tutBare;   /* no plate behind: a soft shadow around the words instead */
static void TutPaint(const std::wstring& text, int height, bool skipHint = true) {
    int fs = max(16, (int)(height * 0.034f)), small_ = max(12, (int)(height * 0.020f)), padX = fs, padY = (int)(fs * 0.7f), capH = (int)(fs * 1.45f);
    HDC dc = CreateCompatibleDC(nullptr); char got[64] = ""; auto mk = [&](int s, const char* face, int w) { return CreateFontA(-s, 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, face); };
    HFONT ft = mk(fs, "Bradley MoF", FW_NORMAL); HGDIOBJ old = SelectObject(dc, ft); GetTextFaceA(dc, 64, got); if (_stricmp(got, "Bradley MoF")) { SelectObject(dc, old); DeleteObject(ft); ft = mk(fs, "Palatino Linotype", FW_BOLD); SelectObject(dc, ft); }
    HFONT fk = mk((int)(fs * 0.80f), "Segoe UI", FW_BOLD), fh = mk(small_, "Segoe UI", FW_NORMAL);
    struct Run { bool cap; std::wstring s; int x, w; }; std::vector<Run> runs; for (size_t i = 0; i < text.size();) { bool c = text[i] == L'{'; size_t e = c ? text.find(L'}', i) : text.find(L'{', i); if (e == std::wstring::npos) e = text.size(); Run r = { c, text.substr(c ? i + 1 : i, e - (c ? i + 1 : i)), 0, 0 }; runs.push_back(r); i = c ? e + 1 : e; }
    int x = padX; for (auto& r : runs) { SelectObject(dc, r.cap ? fk : ft); SIZE z = {}; GetTextExtentPoint32W(dc, r.s.c_str(), (int)r.s.size(), &z); r.x = x; r.w = r.cap && r.s[0] == L'#' ? capH : r.cap ? max((int)capH, (int)z.cx + (int)(fs * 0.8f)) : z.cx; x += r.w + (r.cap ? (int)(fs * 0.22f) : (int)(fs * 0.10f)); }
    std::wstring hint = skipHint && InputStyle() == 4 ? TutKey(tut.skip) + (mm.pt ? L": pular tutorial" : L": skip tutorial") : L" "; SelectObject(dc, fh); SIZE hz = {}; GetTextExtentPoint32W(dc, hint.c_str(), (int)hint.size(), &hz);
    int w = max(x + padX - (int)(fs * 0.1f), (int)hz.cx + padX * 2), hBox = capH + padY * 2, h = hBox + (int)(small_ * 1.7f), shift = (w - (x + padX - (int)(fs * 0.1f))) / 2;
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; uint8_t* d = nullptr; HBITMAP bm = CreateDIBSection(dc, &bi, 0, (void**)&d, nullptr, 0); s_tutW = 0;
    if (bm && d) { HGDIOBJ ob = SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, 0xFFFFFF);
        for (auto& r : runs) { r.x += shift; if (r.cap && r.s[0] == L'#') continue; SelectObject(dc, r.cap ? fk : ft); RECT q = { r.x, padY, r.x + r.w, padY + capH }; DrawTextW(dc, r.s.c_str(), (int)r.s.size(), &q, DT_SINGLELINE | DT_VCENTER | DT_NOCLIP | DT_NOPREFIX | (r.cap ? DT_CENTER : DT_LEFT)); }
        SelectObject(dc, fh); RECT q = { 0, hBox, w, h }; DrawTextW(dc, hint.c_str(), -1, &q, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX); GdiFlush();
        std::vector<uint8_t> o((size_t)w * h * 4); float rad = fs * 0.45f, line = max(1.0f, fs / 14.0f);
        auto box = [](float X, float Y, float x0, float y0, float x1, float y1, float r) { float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, dx = fabsf(X - cx) - (x1 - x0) / 2 + r, dy = fabsf(Y - cy) - (y1 - y0) / 2 + r, ax = dx > 0 ? dx : 0, ay = dy > 0 ? dy : 0; return sqrtf(ax * ax + ay * ay) + min(max(dx, dy), 0.0f) - r; };
        auto cov = [](float s) { s = 0.5f - s; return s < 0 ? 0.0f : s > 1 ? 1.0f : s; };
        for (int yy = 0; yy < h; ++yy) for (int xx = 0; xx < w; ++xx) { float X = xx + 0.5f, Y = yy + 0.5f, c[3] = { 0, 0, 0 }, A = 0; auto over = [&](float r, float g, float b, float a) { float t = a + A * (1 - a); if (t > 0) { c[0] = (r * a + c[0] * A * (1 - a)) / t; c[1] = (g * a + c[1] * A * (1 - a)) / t; c[2] = (b * a + c[2] * A * (1 - a)) / t; } A = t; };
            float m = d[((size_t)yy * w + xx) * 4] / 255.0f; bool cap = false;
            if (yy < hBox) { if (s_tutBare) { float e = 0; const int R = max(2, fs / 9); for (int j = -R; j <= R; ++j) for (int i = -R; i <= R; ++i) { int a = xx + i, b = yy + j; if (a < 0 || a >= w || b < 0 || b >= hBox || !d[((size_t)b * w + a) * 4]) continue; e = max(e, d[((size_t)b * w + a) * 4] / 255.0f * (1.15f - sqrtf((float)(i * i + j * j)) / (R + 1.0f))); } over(0, 0, 0, min(1.0f, e) * 0.85f); }
                else { float s = box(X, Y, 1, 1, w - 1.0f, hBox - 1.0f, rad); over(16, 11, 9, 0.80f * cov(s)); over(196, 154, 78, 0.95f * cov(fabsf(s + line * 0.5f) - line * 0.5f)); }
                for (auto& r : runs) if (r.cap && r.s[0] != L'#' && xx >= r.x - 2 && xx <= r.x + r.w + 2) { float k = box(X, Y, (float)r.x, (float)padY, (float)r.x + r.w, (float)padY + capH, rad * 0.7f), t = (Y - padY) / capH; over(120, 96, 58, cov(k)); float in_ = box(X, Y, r.x + line, padY + line, r.x + r.w - line, padY + capH - line * 2.6f, rad * 0.6f); over(246 - 26 * t, 236 - 30 * t, 212 - 38 * t, cov(in_)); if (k < 0) cap = true; }
                if (cap) over(38, 24, 14, m); else over(255, 226, 150, m);
                for (auto& r : runs) if (r.cap && r.s[0] == L'#' && xx >= r.x && xx < r.x + r.w && yy >= padY && yy < padY + capH) { const CapPic* pc = CapPicture(r.s.substr(1)); if (!pc) continue;   /* picture, averaged down */
                    int u0 = (xx - r.x) * pc->w / r.w, u1 = max(u0 + 1, (xx - r.x + 1) * pc->w / r.w), v0 = (yy - padY) * pc->h / capH, v1 = max(v0 + 1, (yy - padY + 1) * pc->h / capH); float t[4] = {}; int n = 0; for (int v = v0; v < v1 && v < pc->h; ++v) for (int u = u0; u < u1 && u < pc->w; ++u) { const unsigned char* q = pc->px + ((size_t)v * pc->w + u) * 4; for (int k = 0; k < 3; ++k) t[k] += q[k] * (float)q[3]; t[3] += q[3]; ++n; }
                    if (n && t[3] > 0) over(t[0] / t[3], t[1] / t[3], t[2] / t[3], t[3] / n / 255.0f); } }
            else { float e = 0; for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { int a = xx + i, b = yy + j; if (a >= 0 && a < w && b < h) e = max(e, d[((size_t)b * w + a) * 4] / 255.0f); } over(0, 0, 0, e * 0.8f); over(214, 204, 184, m); }
            uint8_t* p = &o[((size_t)yy * w + xx) * 4]; for (int k = 0; k < 3; ++k) p[k] = (uint8_t)c[k]; p[3] = (uint8_t)(A * 255); }
        GLint pu = 4, ub = 0, rl = 0; glGetIntegerv(GL_UNPACK_ALIGNMENT, &pu); glGetIntegerv(0x0CF2, &rl); glGetIntegerv(0x88EF, &ub); if (ub) pglBindBuffer(0x88EC, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(0x0CF2, 0);
        if (!s_tutTex) glGenTextures(1, &s_tutTex); glBindTexture(GL_TEXTURE_2D, s_tutTex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, o.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
        glPixelStorei(GL_UNPACK_ALIGNMENT, pu); glPixelStorei(0x0CF2, rl); if (ub) pglBindBuffer(0x88EC, (unsigned)ub); s_tutW = w; s_tutH = h; SelectObject(dc, ob); }
    if (bm) DeleteObject(bm); SelectObject(dc, old); DeleteObject(ft); DeleteObject(fk); DeleteObject(fh); DeleteDC(dc);
}
static void DrawTutorial(int width, int height) {
    static int phase, step = -1, painted = -1, paintedH; static float alpha, shown, wait; static ULONGLONG lt; static bool met; static LONG seen;
    if (!tut.enabled || width <= 0 || height <= 0) return;
    ULONGLONG nt = GetTickCount64(); float dt = lt ? (nt - lt) * 0.001f : 0; lt = nt; if (dt > 0.1f) dt = 0.1f;
    uint8_t* ram = api->GetRDRAM(); if (!ram) return; bool play = s_meterShow != 0 && !cv64_rd16(ram, 0x80389CCEu) /* FREEZE_PLAYER: a text is open */; int map = (int16_t)cv64_rd16(ram, 0x80389C90u), spawn = (int16_t)cv64_rd16(ram, 0x80389C92u);
    auto save = [&] { char b[16]; snprintf(b, sizeof b, "%ld", seen); WritePrivateProfileStringA("Tutorial", "visto", b, tut.file); };
    /* the opening scene (map 22) only plays in a new game: the hints start over, even with the game open for a while */
    static bool newGame; if (map == 22 && !newGame) { newGame = true; phase = 0; step = -1; wait = 0; alpha = 0; }
    /* only a new game gets the hints, a loaded save never does: back at the logo, the title or the save menu (the game's own state number) the tutorial is over */
    int gs = (int32_t)cv64_rd32(ram, 0x80342084u);
    if (tut.enabled == 1 && (gs == 1 || gs == 6 || gs == 7)) { newGame = false; if (phase == 1) api->Log("free_camera", "tutorial: closed, back at the menu"); phase = 0; step = -1; wait = alpha = 0; InterlockedExchange(&s_tutActive, 0); return; }
    if (phase == 0) {
        if (tut.enabled == 1 && !newGame) return;
        if (!play) { wait = 0; return; } wait += dt; if (wait < 1.5f) return; wait = 0;
seen = tut.enabled == 2 || newGame ? 0 : (LONG)GetPrivateProfileIntA("Tutorial", "visto", 0, tut.file); if (newGame) save(); newGame = false; TutBuild(); phase = 1; step = -1; InterlockedExchange(&s_tutDone, 0); InterlockedExchange(&s_tutActive, 1); api->Log("free_camera", "tutorial: start, map %d entry %d, seen %lX", map, spawn, seen);
    }
    if (phase == 2) return;
    LONG done = s_tutDone;
    if (done & TUT_SKIP) { if (step >= 0) { met = true; wait = 9; } seen = 0x7FFFFFFF; save(); InterlockedAnd(&s_tutDone, ~TUT_SKIP); api->Log("free_camera", "tutorial: skipped"); }
    if (step < 0) {
        if (!play) return; wait += dt; bool left = false; int pick = -1; LONG ctx = s_tutCtx;
        for (int i = 0; i < (int)s_tutSteps.size() && pick < 0; ++i) { const TutStep& q = s_tutSteps[i]; if (seen & q.need) continue; if ((done & q.need) && q.need != TUT_MOVE) { seen |= q.need; save(); continue; } left = true; if (!q.ctx) { if (wait > 0.3f) pick = i; break; } if (wait > 2.5f && (ctx & q.need)) pick = i; }
        if (!left) { phase = 2; InterlockedExchange(&s_tutActive, 0); if (s_tutTex) { glDeleteTextures(1, &s_tutTex); s_tutTex = 0; } api->Log("free_camera", "tutorial: end"); return; }
        if (pick < 0) return; step = pick; met = false; shown = wait = alpha = 0; api->Log("free_camera", "tutorial: hint %lX shown", s_tutSteps[step].need);
    }
    LONG need = s_tutSteps[step].need; bool did = (done & need) != 0;
    if (play) { shown += dt; if (!met && (did && shown > 1.4f || shown > tut.hold + (need == TUT_CAMTIP ? 3 : 0))) { met = true; wait = 0; api->Log("free_camera", "tutorial: hint %lX %s", need, did ? "done" : "timed out"); } if (met) wait += dt; }
    bool on = play && !(met && wait > 0.4f); alpha += (on ? 1.0f : -1.0f) * dt / 0.40f; if (alpha > 1) alpha = 1; if (alpha < 0) alpha = 0;
    if (met && alpha <= 0) { seen |= need; save(); step = -1; wait = 0; return; }
    if (alpha <= 0 || !TutShader()) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    GLint pFB = 0, pProg = 0, pVao = 0, pBuf = 0, act = 0, tex = 0, smp = 0, vp[4], b1 = 0, b2 = 0, b3 = 0, b4 = 0, be = 0; GLboolean pm[4];
    glGetIntegerv(0x8B8D, &pProg); glGetIntegerv(0x85B5, &pVao); glGetIntegerv(0x8894, &pBuf); glGetIntegerv(0x84E0, &act); pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex); if (pglBindSampler) { glGetIntegerv(0x8919, &smp); pglBindSampler(0, 0); }
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &pFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(0x80C9, &b1); glGetIntegerv(0x80C8, &b2); glGetIntegerv(0x80CB, &b3); glGetIntegerv(0x80CA, &b4); glGetIntegerv(0x8009, &be); glGetBooleanv(GL_COLOR_WRITEMASK, pm);
    GLboolean bl = glIsEnabled(GL_BLEND), dp = glIsEnabled(GL_DEPTH_TEST), cu = glIsEnabled(GL_CULL_FACE), ss = glIsEnabled(GL_STENCIL_TEST), sc = glIsEnabled(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height); glEnable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glDisable(GL_SCISSOR_TEST); glColorMask(1, 1, 1, 1); pglBlendEquation(0x8006); pglBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    static int style; if (painted != step || paintedH != height || style != InputStyle()) { if (style != InputStyle()) { style = InputStyle(); size_t n = s_tutSteps.size(); TutBuild(); if (s_tutSteps.size() != n) step = 0; } painted = step; paintedH = height; TutPaint(s_tutSteps[step].text, (int)(height * (0.25f + 0.75f * HudK()))); } else glBindTexture(GL_TEXTURE_2D, s_tutTex);
    if (s_tutW) { float e = alpha * alpha * (3 - 2 * alpha), k = min(1.0f, width * 0.94f / s_tutW), w = s_tutW * k, h = s_tutH * k, x0 = floorf((width - w) / 2), y0 = floorf(height * 0.115f - (1 - e) * height * 0.018f), x1 = x0 + w, y1 = y0 + h; auto X = [&](float v) { return v / width * 2 - 1; }; auto Y = [&](float v) { return v / height * 2 - 1; };
        float v[16] = { X(x0), Y(y0), 0, 1, X(x1), Y(y0), 1, 1, X(x0), Y(y1), 0, 0, X(x1), Y(y1), 1, 0 };
        pglUseProgram(s_tutProg); pglUniform4f(s_tutLoc, 1, 1, 1, e); pglBindVertexArray(s_hbVao); pglBindBuffer(0x8892, s_hbVbo); pglBufferData(0x8892, sizeof v, v, 0x88E8); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
    glBindTexture(GL_TEXTURE_2D, (unsigned)tex); if (pglBindSampler) pglBindSampler(0, (unsigned)smp); pglActiveTexture((unsigned)act); pglBindBuffer(0x8892, (unsigned)pBuf); pglBindVertexArray((unsigned)pVao); pglUseProgram((unsigned)pProg);
    pglBlendFuncSeparate((unsigned)b1, (unsigned)b2, (unsigned)b3, (unsigned)b4); pglBlendEquation((unsigned)be); glColorMask(pm[0], pm[1], pm[2], pm[3]); glViewport(vp[0], vp[1], vp[2], vp[3]);
    if (!bl) glDisable(GL_BLEND); if (dp) glEnable(GL_DEPTH_TEST); if (cu) glEnable(GL_CULL_FACE); if (ss) glEnable(GL_STENCIL_TEST); if (sc) glEnable(GL_SCISSOR_TEST); if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)pFB);
}
