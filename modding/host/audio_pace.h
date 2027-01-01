/* Sound output and frame pacing of the mod host (included by cv64_modhost.cpp).
 *
 * Sound: the exe plays the N64's samples at a fixed 44100 Hz whatever rate the game uses,
 * drops what does not fit in its buffer, plays silence when it runs dry and swaps left and
 * right. The host takes the samples itself, converts them from the game's real rate to the
 * sound card's, and trims the speed by a fraction of a percent so the buffer stays level.
 *
 * Pacing: the core sleeps to a millisecond clock while the video driver waits for the
 * monitor. Two clocks drift, and a frame is shown twice now and then. On a 60 Hz monitor
 * with vsync the core's clock is set slightly fast, so only the monitor sets the pace. */
static const uintptr_t RVA_CORE_AUDIO_TABLE = 0x01A73DE0;   /* audio_plugin_functions audio */
static const uintptr_t RVA_G_AUDIO          = 0x00223240;   /* cv64_audio_sdl.cpp g_audio */
static const uintptr_t RVA_G_HWND           = 0x0022BC98;

struct SdlSpec { int freq; uint16_t format; uint8_t channels, silence; uint16_t samples, pad; uint32_t size;
                 void (__cdecl *callback)(void*, uint8_t*, int); void* userdata; };
typedef uint32_t (__cdecl *SdlOpenFn)(const char*, int, const SdlSpec*, SdlSpec*, int);
typedef void (*AiFn)(void);
static SdlOpenFn s_orig_sdl_open;
static AiFn s_orig_ailen;
static void (__cdecl *s_orig_audio_cb)(void*, uint8_t*, int);

static const int AR = 1 << 16;                    /* frames in the ring (stereo) */
static struct {
    CRITICAL_SECTION cs; bool ready;
    float buf[AR][2];
    unsigned wr; double rd;                       /* frame counters */
    double srcRate; int devRate; double adj;
    float gain, vol; bool primed;
    LONG under, dropped, blocks; double fillSum; LONG fillN; double fillMin;
} s_au;
static bool s_oldAudio;                           /* measure the exe's own output instead */
static char s_audioIni[MAX_PATH];

static void AudioVolumePoll() {                   /* the menu's master slider, live */
    static ULONGLONG next; static FILETIME last;
    static const bool mute = GetEnvironmentVariableA("CV64_MUTE", nullptr, 0) > 0; if (mute) { s_au.vol = 0; return; }   /* tests in the background */
    ULONGLONG t = GetTickCount64(); if (t < next) return; next = t + 1000;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(s_audioIni, GetFileExInfoStandard, &fa) || !CompareFileTime(&fa.ftLastWriteTime, &last)) return;
    last = fa.ftLastWriteTime;
    char v[32]; GetPrivateProfileStringA("Volume", "master", "1.0", v, sizeof v, s_audioIni);
    float f = (float)atof(v); s_au.vol = f < 0 ? 0 : f > 1 ? 1 : f;
}

/* test: CV64_WAVDUMP=path prefix writes the game's samples (.raw: s16 stereo, game rate) and
 * what goes to the sound card (.out: s16 stereo, 48 kHz) */
static FILE* s_dumpRaw, *s_dumpOut;
static void AudioDumpInit() {
    char e[MAX_PATH], p[MAX_PATH + 8]; if (!GetEnvironmentVariableA("CV64_WAVDUMP", e, sizeof e)) return;
    snprintf(p, sizeof p, "%s.raw", e); s_dumpRaw = fopen(p, "wb"); snprintf(p, sizeof p, "%s.out", e); s_dumpOut = fopen(p, "wb");
}
/* AI_LEN write: the game hands over one block of sound */
static void HookedAiLen(void) {
    uint8_t* g = (uint8_t*)s_exe_base + RVA_G_AUDIO;
    uint8_t* ram = *(uint8_t**)(g + 8);
    uint32_t** reg = (uint32_t**)(g + 8);         /* RDRAM DMEM IMEM MI_INTR DRAM_ADDR LEN CONTROL STATUS DACRATE */
    if (!ram) { s_orig_ailen(); return; }
    uint32_t addr = *reg[4] & 0xFFFFF8, len = *reg[5] & 0x3FFF8;
    if (s_oldAudio) {
        int size = *(int*)(g + 0x78), level = 0; (void)size; (void)level;
        InterlockedIncrement(&s_au.blocks); s_orig_ailen(); return;
    }
    if (!len || addr + len > 0x800000) return;
    double rate = 48681812.0 / (double)(*reg[8] + 1);
    if (rate < 4000 || rate > 96000) rate = 44100;
    EnterCriticalSection(&s_au.cs);
    if (fabs(rate - s_au.srcRate) > 0.5) { s_au.srcRate = rate; }
    int n = (int)(len / 4), room = AR - 8 - (int)(s_au.wr - (unsigned)s_au.rd);
    if (n > room) { s_au.dropped++; n = room > 0 ? room : 0; }
    for (int i = 0; i < n; ++i) {
        uint32_t w = *(uint32_t*)(ram + addr + i * 4);
        float* o = s_au.buf[(s_au.wr + i) & (AR - 1)];
        o[0] = (float)(int16_t)(w >> 16); o[1] = (float)(int16_t)(w & 0xFFFF);
    }
    if (s_dumpRaw) for (int i = 0; i < n; ++i) { uint32_t w = *(uint32_t*)(ram + addr + i * 4); int16_t q[2] = { (int16_t)(w >> 16), (int16_t)w }; fwrite(q, 4, 1, s_dumpRaw); }
    s_au.wr += n; s_au.blocks++;
    LeaveCriticalSection(&s_au.cs);
}

static volatile LONG s_cbLate, s_cbMaxMs;         /* the sound card asked late: a pop outside our buffer */
static void __cdecl HookedAudioCb(void* user, uint8_t* stream, int len) {
    { static LONGLONG last, fq; LARGE_INTEGER t; QueryPerformanceCounter(&t); if (!fq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); fq = f.QuadPart; }
      if (last && s_au.devRate) { double ms = (t.QuadPart - last) * 1000.0 / fq, per = len / 4 * 1000.0 / s_au.devRate;
          if (ms > s_cbMaxMs) s_cbMaxMs = (LONG)ms; if (ms > per * 1.9) InterlockedIncrement(&s_cbLate); }
      last = t.QuadPart; }
    if (s_oldAudio) {
        s_orig_audio_cb(user, stream, len);       /* count the gaps of the old path: runs of exact zeros */
        int16_t* p = (int16_t*)stream; int n = len / 4, z = 0;
        for (int i = n - 1; i >= 0 && !p[i * 2] && !p[i * 2 + 1]; --i) ++z;
        if (z > 8 && z < n) s_au.under++;
        return;
    }
    s_orig_audio_cb(user, stream, len);           /* silence plus the exe's pick-up sounds */
    AudioVolumePoll();
    int16_t* out = (int16_t*)stream; int n = len / 4;
    EnterCriticalSection(&s_au.cs);
    double target = s_au.srcRate * 0.070 + (double)n * s_au.srcRate / s_au.devRate * 0.5;
    double fill = (double)s_au.wr - s_au.rd;
    if (fill > target * 4) { s_au.rd = (double)s_au.wr - target; fill = target; s_au.dropped++; s_au.gain = 0; }
    if (!s_au.primed && fill >= target) s_au.primed = true;
    double want = (fill - target) / target * 0.006; want = want > 0.006 ? 0.006 : want < -0.006 ? -0.006 : want;
    s_au.adj += (want - s_au.adj) * 0.05;
    double step = s_au.srcRate / s_au.devRate * (1.0 + s_au.adj);
    s_au.fillSum += fill; s_au.fillN++; if (fill < s_au.fillMin) s_au.fillMin = fill;
    bool ran = false;
    static float lastL, lastR;
    for (int i = 0; i < n; ++i) {
        float l, r;
        bool have = s_au.primed && (double)s_au.wr - s_au.rd > 4.0;
        if (have) {
            unsigned k = (unsigned)s_au.rd; float f = (float)(s_au.rd - (double)k);
            const float* a = s_au.buf[(k - 1) & (AR - 1)], *b = s_au.buf[k & (AR - 1)], *c = s_au.buf[(k + 1) & (AR - 1)], *d = s_au.buf[(k + 2) & (AR - 1)];
            float y[2];
            for (int ch = 0; ch < 2; ++ch) {      /* 4 point Hermite */
                float c1 = 0.5f * (c[ch] - a[ch]), c2 = a[ch] - 2.5f * b[ch] + 2.0f * c[ch] - 0.5f * d[ch], c3 = 0.5f * (d[ch] - a[ch]) + 1.5f * (b[ch] - c[ch]);
                y[ch] = ((c3 * f + c2) * f + c1) * f + b[ch];
            }
            s_au.rd += step;
            if (s_au.gain < 1.0f) s_au.gain += 1.0f / 240.0f;         /* 5 ms fade in */
            if (s_au.gain > 1.0f) s_au.gain = 1.0f;
            l = y[0] * s_au.gain; r = y[1] * s_au.gain; lastL = l; lastR = r;
        } else {                                  /* dry: glide to silence instead of a click */
            if (s_au.primed) { ran = true; s_au.primed = false; }
            lastL *= 0.985f; lastR *= 0.985f; l = lastL; r = lastR; s_au.gain = 0;
        }
        float L = out[i * 2] + l * s_au.vol, R = out[i * 2 + 1] + r * s_au.vol;
        out[i * 2]     = (int16_t)(L > 32767 ? 32767 : L < -32768 ? -32768 : L);
        out[i * 2 + 1] = (int16_t)(R > 32767 ? 32767 : R < -32768 ? -32768 : R);
    }
    if (ran) s_au.under++;
    LeaveCriticalSection(&s_au.cs);
    if (s_dumpOut) fwrite(out, 4, n, s_dumpOut);
}

static uint32_t __cdecl HookedSdlOpen(const char* dev, int cap, const SdlSpec* want, SdlSpec* got, int allowed) {
    SdlSpec w = *want;
    if (!w.callback || cap) return s_orig_sdl_open(dev, cap, want, got, allowed);
    s_orig_audio_cb = w.callback; w.callback = HookedAudioCb;
    if (!s_oldAudio) { w.freq = 48000; w.samples = 1024;   /* 512 left gaps: the card is served up to 20 ms late */ }
    uint32_t id = s_orig_sdl_open(dev, cap, &w, got, allowed);
    if (id) { s_au.devRate = got ? got->freq : w.freq;
        HostLog(nullptr, "sound: device open at %d Hz, %d samples%s", s_au.devRate, got ? got->samples : w.samples, s_oldAudio ? " (exe's own output, measuring)" : ""); }
    else HostLog(nullptr, "sound: no device");
    return id;
}

static void AudioInit() {
    char e[8]; s_oldAudio = GetEnvironmentVariableA("CV64_OLDAUDIO", e, sizeof e) != 0;
    AudioDumpInit(); InitializeCriticalSection(&s_au.cs); s_au.srcRate = 44100; s_au.devRate = 48000; s_au.vol = 1; s_au.fillMin = 1e9;
    snprintf(s_audioIni, sizeof s_audioIni, "%s\\patches\\cv64_audio.ini", s_game_dir);
    s_orig_sdl_open = (SdlOpenFn)PatchImport("SDL2.dll", "SDL_OpenAudioDevice", (void*)&HookedSdlOpen);
    s_au.ready = s_orig_sdl_open != nullptr;
}
static void AudioHookSlot() {                     /* the core copies the plugin's functions when it attaches */
    static bool done; if (done || !s_au.ready) return;
    AiFn exeLen = (AiFn)(s_exe_base + 0xEAE0);
    AiFn volatile* slot = (AiFn volatile*)(s_exe_base + RVA_CORE_AUDIO_TABLE + 0x10);
    if (*slot != exeLen || !s_orig_audio_cb) return;
    s_orig_ailen = exeLen; InterlockedExchangePointer((PVOID volatile*)slot, (PVOID)&HookedAiLen);
    HostLog(nullptr, "sound: output replaced"); done = true;
}
static void AudioReport() {
    if (!s_au.ready) return;
    LONG u = InterlockedExchange(&s_au.under, 0), d = InterlockedExchange(&s_au.dropped, 0), b = InterlockedExchange(&s_au.blocks, 0);
    double f = s_au.fillN ? s_au.fillSum / s_au.fillN * 1000.0 / s_au.srcRate : 0; double m = s_au.fillMin * 1000.0 / s_au.srcRate;
    HostLog(nullptr, "sound: %ld gaps, %ld drops, %ld blocks, game %.0f Hz, buffer avg %.0f ms min %.0f ms, trim %+.2f%%, late calls %ld (longest %ld ms)", u, d, b, s_au.srcRate, f, s_au.fillN ? m : 0.0, s_au.adj * 100, InterlockedExchange(&s_cbLate, 0), InterlockedExchange(&s_cbMaxMs, 0));
    s_au.fillSum = 0; s_au.fillN = 0; s_au.fillMin = 1e9;
}

static bool IniTrue(const char* file, const char* sec, const char* key, bool def) {
    char v[16]; GetPrivateProfileStringA(sec, key, def ? "true" : "false", v, sizeof v, file);
    return !_stricmp(v, "true") || !strcmp(v, "1");
}
static bool s_threadedVideo;
/* The driver's vsync does not hold a windowed game back, so the host waits for the
 * desktop compositor after each swap: one game frame per monitor refresh. */
typedef long (WINAPI *DwmFlushFn)(void);
static DwmFlushFn s_dwmFlush; static volatile LONG s_dwmPace;
static int CoreSpeed(int v) { typedef int (__cdecl *CoreCmd)(int, int, void*); CoreCmd cmd = (CoreCmd)GetProcAddress(GetModuleHandleA(NULL), "CoreDoCommand");
    return cmd ? cmd(17 /* CORE_STATE_SET */, 4 /* SPEED_FACTOR */, &v) : -1; }
static double s_waitMs; static int s_waitN, s_caught;
static void PaceAfterSwap() {                     /* render thread, context current */
    if (!s_dwmPace) return;
    static bool intervalOff;
    if (!intervalOff) { intervalOff = true; typedef BOOL (WINAPI *SI)(int); SI si = (SI)wglGetProcAddress("wglSwapIntervalEXT"); if (si) si(0); }
    LARGE_INTEGER w0, w1, wf; QueryPerformanceCounter(&w0); QueryPerformanceFrequency(&wf);
    /* a refresh was missed: run the next picture without waiting, so the game (and its sound) never falls behind */
    static LONGLONG lastEnd; static int debt; if (lastEnd) { int miss = (int)((w0.QuadPart - lastEnd) * 60.0 / wf.QuadPart); if (miss > 0) debt += miss; if (debt > 6) debt = 6; }
    static bool skipped; if (debt > 0 && !skipped) { --debt; skipped = true; lastEnd = w0.QuadPart; ++s_caught; return; } skipped = false;
    s_dwmFlush(); QueryPerformanceCounter(&w1); lastEnd = w1.QuadPart; s_waitMs += (w1.QuadPart - w0.QuadPart) * 1000.0 / wf.QuadPart; ++s_waitN;
    /* safety: if this does not give the monitor's rate, go back to the core's clock */
    static LONGLONG t0, freq; static int n, bad; LARGE_INTEGER t; QueryPerformanceCounter(&t);
    if (!freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); freq = f.QuadPart; }
    if (!t0) { t0 = t.QuadPart; n = 0; return; }
    ++n; double sec = (double)(t.QuadPart - t0) / freq;
    if (sec >= 2.0) { double fps = n / sec; t0 = t.QuadPart; n = 0;
        bad = fps > 60.9 ? bad + 1 : 0;           /* faster than the monitor: not waiting at all */
        if (bad >= 2) { InterlockedExchange(&s_dwmPace, 0); CoreSpeed(100); HostLog(nullptr, "pacing: no wait (%.1f/s), back to the core clock", fps); } }
}
/* The exe destroys its window while the emulator still draws on it: the driver crashes and
 * the shader cache is lost at every exit. Stop the emulator first, then let the window go. */
static WNDPROC s_exeProc;
static volatile LONG s_closing;
/* after the game stopped, a crash of a leftover driver thread must not end the process
 * before the exe has saved its files: park that thread, the exe finishes on its own */
static LONG CALLBACK CloseGuard(EXCEPTION_POINTERS* ep) {
    if (!s_closing || ep->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = NULL; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)ep->ExceptionRecord->ExceptionAddress, &m);
    if (m == GetModuleHandleA(NULL)) return EXCEPTION_CONTINUE_SEARCH;
    HostLog(nullptr, "exit: leftover driver thread parked");
    Sleep(INFINITE); return EXCEPTION_CONTINUE_SEARCH;
}
/* Runs first among the exe's exit handlers (last registered): its own files are already
 * saved, and its leftover std::thread objects would abort the process. */
static void __cdecl ExitNow() {
    HostLog(nullptr, "exit: clean");
    typedef int (__cdecl *Flush)(void*); Flush f = (Flush)GetProcAddress(GetModuleHandleA("ucrtbase.dll"), "fflush");
    if (f) f(nullptr);
    TerminateProcess(GetCurrentProcess(), 0);
}
static DWORD WINAPI CloseWatchdog(LPVOID) { Sleep(6000); TerminateProcess(GetCurrentProcess(), 0); return 0; }
static volatile LONG64 s_escUntil; static volatile LONG s_menuKey;
#include "splash.h"
static void IaUsed(int style); static bool IaProc(HWND w, UINT m, WPARAM wp, LPARAM lp, LRESULT* res);
static LRESULT CALLBACK HostWndProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    /* Esc: back. The exe would stop the emulator and restart it inside the same process, with the mods' state still old.
     * Enter: pause in play, choose in menus (Alt+Enter comes as WM_SYSKEYDOWN and still changes full screen). */
    if (m == WM_KEYDOWN && !(lp & 0x40000000) && s_gameStarted) IaUsed(4);
    if ((m == WM_KEYDOWN || m == WM_KEYUP) && (wp == VK_ESCAPE || (wp == VK_RETURN && s_gameStarted))) {
        if (m == WM_KEYDOWN && !(lp & 0x40000000) && s_gameStarted) { InterlockedExchange(&s_menuKey, (LONG)wp); InterlockedExchange64(&s_escUntil, (LONG64)GetTickCount64() + 130); } return 0; }
    static bool closing; LRESULT sr; if (m != WM_CLOSE && SplashProc(w, m, wp, lp, &sr)) return sr;
    if (s_gameStarted && IaProc(w, m, wp, lp, &sr)) return sr;
    if (m == WM_CLOSE && !closing) {
        closing = true; InterlockedExchange(&s_dwmPace, 0);
        typedef int (__cdecl *CoreCmd)(int, int, void*); CoreCmd cmd = (CoreCmd)GetProcAddress(GetModuleHandleA(NULL), "CoreDoCommand");
        int st = 1; if (cmd) { cmd(9, 1, &st); if (st == 3) cmd(8, 0, nullptr); if (st != 1) cmd(6, 0, nullptr); }
        ULONGLONG t0 = GetTickCount64();
        while (st != 1 && cmd && GetTickCount64() - t0 < 5000) {
            MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) break; TranslateMessage(&msg); DispatchMessageA(&msg); }
            Sleep(5); if (cmd(9, 1, &st)) break;
        }
        HostLog(nullptr, "exit: emulator stopped in %llu ms (state %d)", GetTickCount64() - t0, st);
        InterlockedExchange(&s_closing, 1);
        typedef int (__cdecl *AtExit)(void (__cdecl*)()); HMODULE crt = GetModuleHandleA("ucrtbase.dll");
        AtExit ae = crt ? (AtExit)GetProcAddress(crt, "_crt_atexit") : nullptr; if (ae) ae(ExitNow);
        AddVectoredExceptionHandler(1, CloseGuard);
        CloseHandle(CreateThread(NULL, 0, CloseWatchdog, NULL, 0, NULL));
        Sleep(150);                               /* the emulation thread saves its caches and leaves */
    } else if (m == WM_CLOSE) return 0;
    return CallWindowProcA(s_exeProc, w, m, wp, lp);
}
static void HookClose() {
    HWND w = *(HWND*)(s_exe_base + RVA_G_HWND); if (!w || s_exeProc) return;
    s_exeProc = (WNDPROC)GetWindowLongPtrA(w, GWLP_WNDPROC); SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)&HostWndProc);
}
static void PaceInit() {                          /* once, when the game is running */
    static bool done; if (done) return; done = true; HookClose();
    std::string gfx = std::string(s_game_dir) + "\\patches\\cv64_graphics.ini", host = std::string(s_game_dir) + "\\mods\\host.ini";
    { char g[8]; HWND gw = *(HWND*)(s_exe_base + RVA_G_HWND); if (gw && (GetEnvironmentVariableA("CV64_FG", g, sizeof g) || (!GetEnvironmentVariableA("CV64_GRAB", g, sizeof g) && GetLastError() == ERROR_ENVVAR_NOT_FOUND))) SetForegroundWindow(gw); }   /* ready to play without a click (not in tests) */
    bool vsync = IniTrue(gfx.c_str(), "Quality", "vsync", true); char e[8];
    HWND w = *(HWND*)(s_exe_base + RVA_G_HWND); MONITORINFOEXA mi; mi.cbSize = sizeof mi; DEVMODEA dm{}; dm.dmSize = sizeof dm; int hz = 0;
    if (GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi) && EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) hz = (int)dm.dmDisplayFrequency;
    bool on = GetPrivateProfileIntA("Pacing", "vsync_pacing", 1, host.c_str()) && vsync && !s_threadedVideo && hz >= 59 && hz <= 61
              && !GetEnvironmentVariableA("CV64_OLDPACE", e, sizeof e);
    HMODULE dwm = LoadLibraryA("dwmapi.dll"); s_dwmFlush = dwm ? (DwmFlushFn)GetProcAddress(dwm, "DwmFlush") : nullptr;
    if (on && s_dwmFlush) {
        int r = CoreSpeed(102); InterlockedExchange(&s_dwmPace, 1);
        HostLog(nullptr, "pacing: monitor %d Hz sets the pace (core answered %d)", hz, r);
    } else HostLog(nullptr, "pacing: core clock (monitor %d Hz, vsync %d, threaded video %d)", hz, (int)vsync, (int)s_threadedVideo);
}

/* Window size / full screen: the exe's menu stores them but never uses them. */
static void WindowInit() {
    std::string host = std::string(s_game_dir) + "\\mods\\host.ini";
    int cw = GetPrivateProfileIntA("Window", "width", 0, host.c_str()), ch = GetPrivateProfileIntA("Window", "height", 0, host.c_str());
    HWND w = NULL; for (int i = 0; i < 400 && !(w = *(HWND*)(s_exe_base + RVA_G_HWND)); ++i) Sleep(5);
    if (!w) return;
    if (cw >= 320 && ch >= 240) {
    MONITORINFO mi; mi.cbSize = sizeof mi; GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT r = { 0, 0, cw, ch }; AdjustWindowRect(&r, (DWORD)GetWindowLongPtrA(w, GWL_STYLE), GetMenu(w) != NULL);
    int W = r.right - r.left, H = r.bottom - r.top, mw = mi.rcWork.right - mi.rcWork.left, mh = mi.rcWork.bottom - mi.rcWork.top;
    if (W > mw || H > mh) { W = W > mw ? mw : W; H = H > mh ? mh : H; }
    SetWindowPos(w, NULL, mi.rcWork.left + (mw - W) / 2, mi.rcWork.top + (mh - H) / 2, W, H, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    HostLog(nullptr, "window: %dx%d", cw, ch); }
    char e[8]; HookClose();
    if (GetPrivateProfileIntA("Window", "new_splash", 1, host.c_str())) PostMessageA(w, WM_SPLASH, GetPrivateProfileIntA("Window", "fullscreen", 1, host.c_str()) && !GetEnvironmentVariableA("CV64_NOFULLSCREEN", e, sizeof e), 0);
}
/* The launcher starts the exe with CV64_AUTOSTART=1: press the splash screen's Space for the player. */
static DWORD WINAPI AutoStart(LPVOID) {
    HWND w = NULL; for (int i = 0; i < 2000 && !(w = *(HWND*)(s_exe_base + RVA_G_HWND)); ++i) Sleep(5);
    for (int i = 0; w && i < 12 && !s_gameStarted; ++i) { Sleep(i ? 2500 : 1200); if (!s_gameStarted) PostMessageA(w, WM_KEYDOWN, VK_SPACE, 0x00390001); }
    return 0;
}
static void FullscreenOnce() {
    static bool done; if (done) return; done = true;
    if (s_sp.homeSet) { PostMessageA(*(HWND*)(s_exe_base + RVA_G_HWND), WM_UNFRAME, 0, 0); HostLog(nullptr, "window: %s", s_sp.full ? "full screen" : "window"); return; }
    std::string host = std::string(s_game_dir) + "\\mods\\host.ini"; char e[8];
    if (!GetPrivateProfileIntA("Window", "fullscreen", 1, host.c_str()) || GetEnvironmentVariableA("CV64_NOFULLSCREEN", e, sizeof e)) return;
    HWND w = *(HWND*)(s_exe_base + RVA_G_HWND);
    if (w) { PostMessageA(w, WM_SYSKEYDOWN, VK_RETURN, (LPARAM)0x201C0001); HostLog(nullptr, "window: full screen"); }
}
/* [Keep] in mods\\host.ini: "Section.key=value" lines the exe's menu cannot edit and wipes on Apply. */
static void KeepSettings() {
    if (s_orig) return;                            /* ORIGINAL MODE has its own */
    std::string host = std::string(s_game_dir) + "\\mods\\host.ini", gfx = std::string(s_game_dir) + "\\patches\\cv64_graphics.ini";
    char buf[4096]; DWORD n = GetPrivateProfileSectionA("Keep", buf, sizeof buf, host.c_str()); int c = 0;
    for (char* p = buf; n && *p; p += strlen(p) + 1) {
        char l[256]; strncpy_s(l, p, _TRUNCATE); char* dot = strchr(l, '.'); char* eq = dot ? strchr(dot, '=') : nullptr;
        if (!eq || l[0] == ';') continue; *dot = 0; *eq = 0; WritePrivateProfileStringA(l, dot + 1, eq + 1, gfx.c_str()); ++c;
    }
    if (c) HostLog(nullptr, "settings: %d values kept from mods\\host.ini", c);
}
