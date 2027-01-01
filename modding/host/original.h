/* ORIGINAL MODE (included by cv64_modhost.cpp): the game as it was on the Nintendo 64. One switch, mods\\host.ini [Original] enabled.
 * Nothing of the player's own settings is changed: the mods are not loaded, the host's improvements stay off, and the picture settings
 * the exe reads from patches\\cv64_graphics.ini are written for this run only; the player's file is kept in mods\\video_remix.ini and
 * comes back as soon as the exe has read it (or at the next start, if the PC went off in between). Optional: translation, HD textures,
 * higher resolution. */
static volatile LONG s_gameStarted;
static bool s_orig, s_origPt, s_origHd; static int s_origAa /* 0 off, 1 FXAA, 2 4 8 MSAA */, s_origRes = 1, s_origShape = 0 /* 0 4:3 with black sides, as on a TV; 1 stretched over the screen; 2 real wide picture */;
static std::string OrHost() { return std::string(s_game_dir) + "\\mods\\host.ini"; }
static std::string OrGfx() { return std::string(s_game_dir) + "\\patches\\cv64_graphics.ini"; }
static std::string OrKept() { return std::string(s_game_dir) + "\\mods\\video_remix.ini"; }
static bool OrBack() { std::string k = OrKept(); if (GetFileAttributesA(k.c_str()) == INVALID_FILE_ATTRIBUTES) return false; if (!CopyFileA(k.c_str(), OrGfx().c_str(), FALSE)) return false; DeleteFileA(k.c_str()); HostLog(nullptr, "original mode: the player's picture settings are back"); return true; }
static void OrInit() {
    std::string h = OrHost(); OrBack(); char e[8]; s_orig = GetPrivateProfileIntA("Original", "enabled", 0, h.c_str()) != 0 || GetEnvironmentVariableA("CV64_ORIGINAL", e, sizeof e);
    if (!s_orig) return;
    s_origPt = GetPrivateProfileIntA("Original", "translation", 1, h.c_str()) != 0; s_origHd = GetPrivateProfileIntA("Original", "hd_textures", 0, h.c_str()) != 0; s_origRes = GetPrivateProfileIntA("Original", "resolution", 1, h.c_str()); if (s_origRes < 1 || s_origRes > 8) s_origRes = 1;
    if (GetEnvironmentVariableA("CV64_ORIGPT", e, sizeof e)) s_origPt = atoi(e) != 0; if (GetEnvironmentVariableA("CV64_ORIGHD", e, sizeof e)) s_origHd = atoi(e) != 0; if (GetEnvironmentVariableA("CV64_ORIGRES", e, sizeof e)) s_origRes = atoi(e);
    s_origAa = GetPrivateProfileIntA("Original", "antialias", 0, h.c_str()); if (GetEnvironmentVariableA("CV64_ORIGAA", e, sizeof e)) s_origAa = atoi(e); if (s_origAa != 1 && s_origAa != 2 && s_origAa != 4 && s_origAa != 8) s_origAa = 0;
    s_origShape = GetPrivateProfileIntA("Original", "shape", 0, h.c_str()); if (GetEnvironmentVariableA("CV64_ORIGSHAPE", e, sizeof e)) s_origShape = atoi(e); if (s_origShape < 0 || s_origShape > 2) s_origShape = 0;
    /* the picture's shape: the exe always stretches it (DisplayWindow::_setBufferSize reads config.frameBufferEmulation.aspect): 1 = 4:3 */
    if (s_exe_ts == KNOWN_EXE_TIMESTAMP && s_origShape == 0) { uint8_t* a = (uint8_t*)s_exe_base + 0xC41FF; static const uint8_t O[6] = { 0x8B, 0x05, 0x93, 0xAF, 0x56, 0x00 }, N[6] = { 0xB8, 1, 0, 0, 0, 0x90 }; DWORD old; if (!memcmp(a, O, 6) && VirtualProtect(a, 6, PAGE_EXECUTE_READWRITE, &old)) { memcpy(a, N, 6); VirtualProtect(a, 6, old, &old); FlushInstructionCache(GetCurrentProcess(), a, 6); } }
    HostLog(nullptr, "ORIGINAL MODE: translation %s, HD textures %s, resolution %dx, smooth edges %d, picture %s", s_origPt ? "on" : "off", s_origHd ? "on" : "off", s_origRes, s_origAa, s_origShape == 0 ? "4:3" : s_origShape == 1 ? "stretched" : "wide"); }
/* before the exe reads its settings */
static void OrPicture() {
    if (!s_orig) return; std::string g = OrGfx(); if (!CopyFileA(g.c_str(), OrKept().c_str(), FALSE)) { HostLog(nullptr, "original mode: settings could not be kept, picture left as it is"); return; }
    auto w = [&](const char* s, const char* k, const char* v) { WritePrivateProfileStringA(s, k, v, g.c_str()); }; char r[8]; snprintf(r, sizeof r, "%d", s_origRes); const char* hd = s_origHd ? "true" : "false";
    w("Quality", "native_res_factor", r); w("Quality", "internal_scale", r); char aa[8]; snprintf(aa, sizeof aa, "%d", s_origAa > 1 ? s_origAa : 0); w("Quality", "multisampling", aa); w("Quality", "fxaa", s_origAa == 1 ? "true" : "false"); w("Quality", "anti_aliasing", s_origAa == 1 ? "FXAA" : "NONE"); w("Quality", "anisotropy", "0"); w("Quality", "bilinear_mode", "0"); w("Quality", "texture_filter", "TRILINEAR");
    w("Enhancements", "tx_hires_enable", hd); w("Enhancements", "enable_hd_textures", hd); w("TextureFilter", "tx_enhancement_mode", "0"); }
/* host thread: a few seconds into the game */
static void OrStep() { static ULONGLONG t; static bool done; if (!s_orig || done || !s_gameStarted) return; if (!t) { t = GetTickCount64(); return; } if (GetTickCount64() - t < 3000) return; done = true; OrBack(); }
static bool PtOn() { return s_orig ? s_origPt : GetPrivateProfileIntA("Mod", "Enabled", 0, (std::string(s_game_dir) + "\\mods\\translation_ptbr\\mod.ini").c_str()) != 0; }
