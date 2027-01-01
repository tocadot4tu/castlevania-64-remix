/*
 * CV64 Mod Host - proxy zlib.dll for CV64_Recomp.exe
 *
 * Every zlib export is forwarded to zlib_orig.dll (see zlib_proxy.def).
 * On load it starts a background thread that:
 *   1. loads enabled mods from mods/<name>/mod.ini  ([Mod] Enabled=1, Dll=<file>)
 *   2. swaps the core's input.getKeys pointer for our hook, so mods can see and
 *      change the N64 controller state every poll (re-applied if the core
 *      re-attaches the input plugin).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string>
#include <vector>
#include <mutex>
#include "cv64_mod_api.h"
#include "zlib_forwards.h"
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

/* Build of CV64_Recomp.exe the RVAs come from (PE timestamp, PDB GUID 0AC67CBC-3114-400D-8C63-A0761AED83CB age 3). */
static const uint32_t KNOWN_EXE_TIMESTAMP = 0x6991EA52u;
static const uintptr_t RVA_CORE_INPUT_TABLE = 0x01A73D40;  /* input_plugin_functions input */
static const uintptr_t OFF_GETKEYS = 0x10;                  /* input.getKeys */

typedef void (*GetKeysFn)(int, uint32_t*);

static HMODULE   s_self;
static uintptr_t s_exe_base;
static uint32_t  s_exe_ts;
static GetKeysFn s_orig_getkeys;
static char      s_game_dir[MAX_PATH];
static FILE*     s_log;
static std::mutex s_log_mutex;
static volatile LONG s_stop;

struct InputCb { CV64_InputCallback cb; void* user; char name[48]; };
static std::vector<InputCb> s_input_cbs;
static SRWLOCK s_cb_lock = SRWLOCK_INIT;

struct LoadedMod { HMODULE dll; void (*shutdown)(void); std::string name; };
static std::vector<LoadedMod> s_mods;

static void HostLog(const char* mod, const char* fmt, ...) {
    std::lock_guard<std::mutex> g(s_log_mutex);
    if (!s_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(s_log, "%02d:%02d:%02d.%03d [%s] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, mod ? mod : "host");
    va_list ap; va_start(ap, fmt); vfprintf(s_log, fmt, ap); va_end(ap);
    fputc('\n', s_log);
    fflush(s_log);
}

static uint8_t* HostGetRDRAM(void) {
    typedef void* (__cdecl *DebugMemGetPointerFn)(int);
    static DebugMemGetPointerFn fn = (DebugMemGetPointerFn)GetProcAddress(GetModuleHandleA(NULL), "DebugMemGetPointer");
    return fn ? (uint8_t*)fn(1 /* M64P_DBG_PTR_RDRAM */) : nullptr;
}

static void HostAddInputCallback(CV64_InputCallback cb, void* user) {
    AcquireSRWLockExclusive(&s_cb_lock);
    InputCb c{ cb, user, "?" };
    HMODULE m = NULL;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)cb, &m) && m) {
        char path[MAX_PATH]; GetModuleFileNameA(m, path, MAX_PATH);
        const char* b = strrchr(path, '\\'); b = b ? b + 1 : path;
        strncpy_s(c.name, b, _TRUNCATE);
    }
    s_input_cbs.push_back(c);
    ReleaseSRWLockExclusive(&s_cb_lock);
}

/* ---- frame (buffer swap) callbacks: run on the render thread with the GL context current ---- */
struct FrameCb { CV64_FrameCallback cb; void* user; };
static std::vector<FrameCb> s_frame_cbs;
static SRWLOCK s_frame_lock = SRWLOCK_INIT;

static void HostAddFrameCallback(CV64_FrameCallback cb, void* user) {
    AcquireSRWLockExclusive(&s_frame_lock);
    s_frame_cbs.push_back({ cb, user });
    ReleaseSRWLockExclusive(&s_frame_lock);
}

static int ReportFrameException(EXCEPTION_POINTERS* ep);

/* ---- performance monitor: game logic rate (controller polls), display rate (buffer
 * swaps), the longest gaps of each and the time the mods take; one line every 5 s ---- */
struct PerfStat { LONGLONG last, maxGap, sumGap; int n, over; LONGLONG maxCb, sumCb; };
static PerfStat s_pPoll, s_pSwap;
static FILE* s_perfHist;                  /* mods\\perf_history.log: kept across sessions */
static char s_slowName[48]; static LONGLONG s_slowCb;   /* slowest mod input callback this window */
static LONGLONG s_pFreq, s_pWindow;
static std::mutex s_pMutex;
static bool s_perfOn = true;
static volatile bool s_audioReportDue;
static void PerfTick(PerfStat& p, LONGLONG now, LONGLONG cb, double overMs) {
    std::lock_guard<std::mutex> g(s_pMutex);
    if (!s_pFreq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); s_pFreq = f.QuadPart; s_pWindow = now; }
    if (p.last) {
        LONGLONG gap = now - p.last;
        if (gap > p.maxGap) p.maxGap = gap;
        p.sumGap += gap; p.n++;
        if (gap * 1000.0 / s_pFreq > overMs) p.over++;
    }
    p.last = now;
    if (cb > p.maxCb) p.maxCb = cb;
    p.sumCb += cb;
}
static void PerfReport(LONGLONG now);
static void NoteSlowCallback(LONGLONG t, const char* name) {
    std::lock_guard<std::mutex> g(s_pMutex);
    if (t > s_slowCb) { s_slowCb = t; strncpy_s(s_slowName, name, _TRUNCATE); }
}

static void HudWindow(int w, int h);
static void RunFrameCallbacks(int width, int height) { HudWindow(width, height);
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
    AcquireSRWLockShared(&s_frame_lock);
    for (auto& c : s_frame_cbs) {
        __try { c.cb(width, height, c.user); }
        __except (ReportFrameException(GetExceptionInformation())) {}
    }
    ReleaseSRWLockShared(&s_frame_lock);
    if (s_perfOn) { LARGE_INTEGER t1; QueryPerformanceCounter(&t1); PerfTick(s_pSwap, t0.QuadPart, t1.QuadPart - t0.QuadPart, 25.0); PerfReport(t1.QuadPart); }
}

static void PerfReport(LONGLONG now) {
    PerfStat a, b; double f;
    {
        std::lock_guard<std::mutex> g(s_pMutex);
        if (!s_pFreq || now - s_pWindow < s_pFreq * 5) return;
        a = s_pPoll; b = s_pSwap; f = (double)s_pFreq;
        double secs = (now - s_pWindow) / f;
        s_pWindow = now;
        s_pPoll = PerfStat{ s_pPoll.last }; s_pSwap = PerfStat{ s_pSwap.last };
        char line[400];
        snprintf(line, sizeof line, "perf %.1fs | game logic %.1f/s (max gap %.0f ms, %d over 40 ms) | display %.1f/s (max gap %.0f ms, %d over 25 ms) | mods: input max %.2f ms avg %.3f (slowest %s %.2f ms), draw max %.2f ms avg %.3f",
                secs, a.n / secs, a.maxGap * 1000.0 / f, a.over, b.n / secs, b.maxGap * 1000.0 / f, b.over,
                a.maxCb * 1000.0 / f, a.n ? a.sumCb * 1000.0 / f / a.n : 0.0, s_slowName[0] ? s_slowName : "-", s_slowCb * 1000.0 / f,
                b.maxCb * 1000.0 / f, b.n ? b.sumCb * 1000.0 / f / b.n : 0.0);
        s_slowCb = 0; s_slowName[0] = 0;
        HostLog(nullptr, "%s", line); s_audioReportDue = true;
        if (s_perfHist && (a.over > 0 || b.over > 0)) {   /* only windows with hitches */
            SYSTEMTIME t; GetLocalTime(&t);
            fprintf(s_perfHist, "%04d-%02d-%02d %02d:%02d:%02d %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, line);
            fflush(s_perfHist);
        }
    }
}

static void FrameSize(HDC dc, int* w, int* h) {
    RECT r{}; HWND wnd = dc ? WindowFromDC(dc) : NULL;
    if (wnd && GetClientRect(wnd, &r)) { *w = r.right - r.left; *h = r.bottom - r.top; }
    else { *w = *h = 0; }
}

typedef void (__cdecl *SDLSwapFn)(void* window);
typedef BOOL (WINAPI *GdiSwapFn)(HDC);
static SDLSwapFn s_orig_sdl_swap;
static GdiSwapFn s_orig_gdi_swap;
static volatile LONG s_in_swap;
static void PaceAfterSwap();

static void __cdecl HookedSDLSwap(void* window) {
    if (InterlockedIncrement(&s_in_swap) == 1) {
        int w, h; FrameSize(wglGetCurrentDC(), &w, &h);
        RunFrameCallbacks(w, h);
    }
    s_orig_sdl_swap(window);
    if (InterlockedDecrement(&s_in_swap) == 0) PaceAfterSwap();
}

static BOOL WINAPI HookedGdiSwap(HDC dc) {
    if (InterlockedIncrement(&s_in_swap) == 1) {   /* SDL's swap calls this too: draw only once */
        int w, h; FrameSize(dc, &w, &h);
        RunFrameCallbacks(w, h);
    }
    BOOL r = s_orig_gdi_swap(dc);
    if (InterlockedDecrement(&s_in_swap) == 0) PaceAfterSwap();
    return r;
}

/* Replaces an imported function pointer in the exe's import table. */
static void* PatchImport(const char* dll, const char* func, void* hook) {
    auto base = (uint8_t*)s_exe_base;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dirEntry = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dirEntry.VirtualAddress) return nullptr;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dirEntry.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp((const char*)(base + imp->Name), dll) != 0) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto addrs = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++addrs) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((const char*)ibn->Name, func) != 0) continue;
            DWORD old;
            if (!VirtualProtect(&addrs->u1.Function, sizeof(void*), PAGE_READWRITE, &old)) return nullptr;
            void* orig = (void*)addrs->u1.Function;
            addrs->u1.Function = (ULONGLONG)hook;
            VirtualProtect(&addrs->u1.Function, sizeof(void*), old, &old);
            return orig;
        }
    }
    return nullptr;
}

static void InstallFrameHooks() {
    s_orig_sdl_swap = (SDLSwapFn)PatchImport("SDL2.dll", "SDL_GL_SwapWindow", (void*)&HookedSDLSwap);
    s_orig_gdi_swap = (GdiSwapFn)PatchImport("GDI32.dll", "SwapBuffers", (void*)&HookedGdiSwap);
    HostLog(nullptr, "frame hooks: SDL_GL_SwapWindow %s, SwapBuffers %s",
            s_orig_sdl_swap ? "ok" : "not found", s_orig_gdi_swap ? "ok" : "not found");
}

static CV64ModAPI s_api;

#include <math.h>
#include "original.h"
#include "text_hd.h"
#include "models_hd.h"
#include "audio_pace.h"
#include "frames60.h"
#include "input_auto.h"
static void HudWindow(int w, int h) { s_winH = h; WideApply(HostGetRDRAM(), w, h); }

extern "C" __declspec(dllexport) const CV64ModAPI* CV64ModHost_GetAPI(void) { return &s_api; }

static int ReportException(EXCEPTION_POINTERS* ep, void* cb) {
    static LONG reported;
    if (InterlockedIncrement(&reported) <= 5) {
        uintptr_t addr = (uintptr_t)ep->ExceptionRecord->ExceptionAddress;
        HMODULE mod = NULL; char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &mod))
            GetModuleFileNameA(mod, name, MAX_PATH);
        const char* base = strrchr(name, '\\');
        HostLog(nullptr, "exception %08lX in input callback %p at %s+0x%llX", ep->ExceptionRecord->ExceptionCode, cb,
                base ? base + 1 : name, (unsigned long long)(addr - (uintptr_t)mod));
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static int ReportFrameException(EXCEPTION_POINTERS* ep) { return ReportException(ep, nullptr); }

/* Runs on the emulation thread for every controller poll. */
/* walk key (left Ctrl): the stick from WASD is all or nothing, so holding the key hands the game a half-tilted stick */
static int s_walkKey = VK_LCONTROL, s_walkStick = 40;
extern "C" __declspec(dllexport) DWORD CV64ModHost_PadActs(void);
static void WalkSlow(uint32_t* keys) {
    if (!(CV64ModHost_PadActs() >> 6 & 1)) {   /* the controller's walk button (PA_WALK) or the key */
        if (!s_walkKey || !(GetAsyncKeyState(s_walkKey) & 0x8000)) return; DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); if (pid != GetCurrentProcessId()) return; }
    int x = (int8_t)(*keys >> 16), y = (int8_t)(*keys >> 24), m = (int)(sqrt((double)(x * x + y * y)) + 0.5); if (m <= s_walkStick) return;
    x = x * s_walkStick / m; y = y * s_walkStick / m; *keys = (*keys & 0xFFFFu) | ((uint32_t)(uint8_t)(int8_t)x << 16) | ((uint32_t)(uint8_t)(int8_t)y << 24);
}
/* The game rewrites patches\\cv64_input.ini every time it closes; cut short (power loss, forced close) the file ends
 * up empty and the next run saves the factory keys over the player's. A copy in mods\\teclas.ini follows the player's
 * file and is put back when the keys are missing or are the factory ones. Runs before the exe reads the file. */
static void GuardKeys() {
    std::string f = std::string(s_game_dir) + "\\patches\\cv64_input.ini", c = std::string(s_game_dir) + "\\mods\\teclas.ini";
    static const int FACTORY[10] = { 'Z', 'X', VK_RETURN, 'C', 'Q', 'E', 'I', 'K', 'J', 'L' }; bool factory = true, missing = false;
    for (int i = 0; i < 10; ++i) { char k[32]; snprintf(k, sizeof k, "Button_%d_Keyboard", i); int v = GetPrivateProfileIntA("Default", k, -1, f.c_str()); if (v < 0) missing = true; else if (v != FACTORY[i]) factory = false; }
    if (missing || factory) { if (GetPrivateProfileIntA("Default", "Button_0_Keyboard", -1, c.c_str()) >= 0) HostLog(nullptr, "keys: %s file, player's keys put back: %s", missing ? "damaged" : "factory", CopyFileA(c.c_str(), f.c_str(), FALSE) ? "ok" : "failed"); }
    else CopyFileA(f.c_str(), c.c_str(), FALSE);
    std::string h = std::string(s_game_dir) + "\\mods\\host.ini"; s_walkKey = GetPrivateProfileIntA("Keys", "walk_key", VK_LCONTROL, h.c_str()); s_walkStick = GetPrivateProfileIntA("Keys", "walk_stick", 40, h.c_str());
}

/* Enter and Esc. Free to move (the game's own test for opening the pause menu): Enter pauses, Esc does nothing.
 * In a scene both skip it (Start). Anywhere else (menus, texts, questions): Enter chooses (A), Esc goes back (B). */
/* a yes/no question of the common text box: Esc puts the cursor on the last answer (no) and chooses it */
static bool EscAnswer(uint8_t* r) {
    for (uint32_t a = 0x80342060u, n = 0; n < 384; ++n, a += 0x74) { if ((cv64_rd16(r, a) & 0x7FF) != 0x126) continue;
        uint32_t t = cv64_rd32(r, a + 0x5C); if ((t >> 23) != 0x100) return false; uint32_t f = cv64_rd32(r, t), w = cv64_rd32(r, t + 0x10); if ((w >> 23) != 0x100) return false;
        int num = cv64_rd8(r, w + 0x1B), cur = cv64_rd8(r, w + 0x1C); HostLog(nullptr, "keys: text box flags %08X, %d answers, cursor %d", f, num, cur);
        if (!(f & 0x20) || num != 2 || cur > 1) return false; cv64_wr8(r, w + 0x1C, 1); return true; }
    return false; }
static void MenuKeys(uint32_t* keys) {
    static LONG64 press; static uint32_t button; LONG64 until = s_escUntil; uint8_t* r = HostGetRDRAM(); if (!r) return;
    bool enter = s_menuKey == VK_RETURN;
    if (press != until) {
        press = until; uint32_t cs = cv64_rd32(r, 0x80389EF8u); bool scene = (cv64_rd32(r, 0x80389F00u) & 1) && cs > 2 && cs != 0xFFFFFFFFu, menu = cv64_rd16(r, 0x80389EEEu) != 0;
        bool play = cv64_rd32(r, 0x800D7AF8u) != 0 && cv64_rd16(r, 0x80389ED0u) != 0 && !cv64_rd16(r, 0x80389CCEu) && !cv64_rd16(r, 0x80389CC6u);
        bool opening = enter && !menu && !play && (cv64_rd32(r, 0x80389F00u) & 1) && (cs == 1 || cs == 2) && !IaObj(r, 0x00F);   /* logos and the castle, before the title: Start goes on */
        button = opening ? 0x10u : menu ? (enter ? 0x80u : 0x40u) : scene ? 0x10u : play ? (enter ? 0x10u : 0u) : enter ? 0x80u : 0x40u;
        if (button == 0x40u && !menu && !scene && EscAnswer(r)) button = 0x80u;
        HostLog(nullptr, "keys: %s -> %s (menu %d, scene %d, play %d, cutscene %u)", enter ? "Enter" : "Esc", button == 0x80 ? "choose" : button == 0x40 ? "back" : button ? "Start" : "nothing", menu, scene, play, cs); }
    if ((LONG64)GetTickCount64() < until) { if (enter && button != 0x10u) *keys &= ~0x10u; *keys |= button; }
}

static void HookedGetKeys(int control, uint32_t* keys) {
    s_orig_getkeys(control, keys);
    if (!keys) return;
    if (control == 0 && !s_orig) WalkSlow(keys);
    if (control == 0 && !s_orig && (GetAsyncKeyState(VK_TAB) & 0x8000) && IaFocus()) *keys &= ~0x10u;   /* Tab steps through the subweapons now; Enter pauses */
    if (control == 0) { if (s_orig) { if (uint8_t* r = HostGetRDRAM()) IaTestClock(r); NbKeys(keys); MenuKeys(keys); } else { IaKeys(keys); MenuKeys(keys); IaTitle(keys); } }
    uint32_t before = *keys;
    static LONG calls;
    LONG n = InterlockedIncrement(&calls);
    if (n == 1 || n == 1000) HostLog(nullptr, "input poll #%ld (controller %d)", n, control);
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
    AcquireSRWLockShared(&s_cb_lock);
    for (auto& c : s_input_cbs) {
        LARGE_INTEGER c0; QueryPerformanceCounter(&c0);
        __try { c.cb(control, keys, c.user); }
        __except (ReportException(GetExceptionInformation(), (void*)c.cb)) { /* never let a mod crash the game loop */ }
        LARGE_INTEGER c1; QueryPerformanceCounter(&c1);
        if (s_perfOn && c1.QuadPart - c0.QuadPart > s_slowCb) NoteSlowCallback(c1.QuadPart - c0.QuadPart, c.name);
    }
    ReleaseSRWLockShared(&s_cb_lock);
    if (s_perfOn && control == 0) { LARGE_INTEGER t1; QueryPerformanceCounter(&t1); PerfTick(s_pPoll, t0.QuadPart, t1.QuadPart - t0.QuadPart, 40.0); }

    /* Button diagnostics: log every change of controller 0's buttons (before and after the mods),
     * with the game's menu/cutscene state, so input problems can be traced from the log. */
    static uint32_t prevIn, prevOut;
    static LONG btnLogs;
    if (control == 0) {
        uint32_t inBtn = before & 0xFFFF, outBtn = *keys & 0xFFFF;
        static int btnLogOn = -1;
        if (btnLogOn < 0) { char e[8]; btnLogOn = GetEnvironmentVariableA("CV64_BTNLOG", e, sizeof(e)) ? 1 : 0; }
        if (btnLogOn && (inBtn != prevIn || outBtn != prevOut) && btnLogs < 400) {
            btnLogs++;
            uint8_t* ram = HostGetRDRAM();
            if (ram)
                HostLog(nullptr, "buttons in=%04X out=%04X | csID=%d csFlags=%X menu=%d player=%08X",
                        inBtn, outBtn, (int)cv64_rd32(ram, 0x80389EF8), cv64_rd32(ram, 0x80389F00),
                        (int)(int16_t)cv64_rd16(ram, 0x80389EEE), cv64_rd32(ram, 0x800D7AF8));
            else
                HostLog(nullptr, "buttons in=%04X out=%04X", inBtn, outBtn);
        }
        prevIn = inBtn; prevOut = outBtn;
    }
}

static std::string IniStr(const char* ini, const char* sec, const char* key, const char* def) {
    char buf[512];
    GetPrivateProfileStringA(sec, key, def, buf, sizeof(buf), ini);
    return buf;
}

typedef int (*InitFn)(const CV64ModAPI*, const char*);

static int SafeInit(InitFn init, const char* dir) {
    __try { return init(&s_api, dir); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void LoadMods() {
    std::string modsDir = std::string(s_game_dir) + "\\mods";
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((modsDir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) { HostLog(nullptr, "no mods folder"); return; }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        std::string dir = modsDir + "\\" + fd.cFileName;
        std::string ini = dir + "\\mod.ini";
        if (GetFileAttributesA(ini.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        std::string name = IniStr(ini.c_str(), "Mod", "Name", fd.cFileName);
        std::string dllName = IniStr(ini.c_str(), "Mod", "Dll", "");
        int enabled = GetPrivateProfileIntA("Mod", "Enabled", 0, ini.c_str());
        if (dllName.empty()) continue;  /* data-only mod, not ours to load */
        if (s_orig) { bool tr = !_stricmp(fd.cFileName, "translation_ptbr"); if (tr ? !s_origPt : !strstr(fd.cFileName, "autotest")) { HostLog(nullptr, "mod '%s' stays out (original mode)", name.c_str()); continue; } if (tr) enabled = 1; }
        if (!enabled) { HostLog(nullptr, "mod '%s' is disabled", name.c_str()); continue; }
        std::string dllPath = dir + "\\" + dllName;
        HMODULE dll = LoadLibraryExA(dllPath.c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!dll) { HostLog(nullptr, "mod '%s': cannot load %s (error %lu)", name.c_str(), dllPath.c_str(), GetLastError()); continue; }
        InitFn init = (InitFn)GetProcAddress(dll, "CV64Mod_Init");
        if (!init) { HostLog(nullptr, "mod '%s': no CV64Mod_Init export", name.c_str()); FreeLibrary(dll); continue; }
        int ok = SafeInit(init, dir.c_str());
        if (!ok) { HostLog(nullptr, "mod '%s': init failed", name.c_str()); FreeLibrary(dll); continue; }
        s_mods.push_back({ dll, (void (*)(void))GetProcAddress(dll, "CV64Mod_Shutdown"), name });
        HostLog(nullptr, "mod '%s' loaded", name.c_str());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static DWORD WINAPI HostThread(LPVOID) {
    InstallFrameHooks();
    if (s_api.exe_is_known_build) { AudioInit(); WindowInit(); char e[8]; if (GetEnvironmentVariableA("CV64_AUTOSTART", e, sizeof e)) CloseHandle(CreateThread(NULL, 0, AutoStart, NULL, 0, NULL)); }
    LoadMods();
    if (!s_api.exe_is_known_build) {
        HostLog(nullptr, "unknown CV64_Recomp.exe build (timestamp %08X), input hook disabled", s_exe_ts);
        return 0;
    }
    GetKeysFn exeGetKeys = (GetKeysFn)GetProcAddress(GetModuleHandleA(NULL), "inputGetKeys");
    GetKeysFn volatile* slot = (GetKeysFn volatile*)(s_exe_base + RVA_CORE_INPUT_TABLE + OFF_GETKEYS);
    bool logged = false;
    while (!s_stop) {
        AudioHookSlot(); F6HookSlot(); OrStep();
        if (s_audioReportDue) { s_audioReportDue = false; AudioReport(); F6Report(); }
        if (s_pSwap.last) InterlockedExchange(&s_gameStarted, 1);
        if (s_pSwap.last && logged) { PaceInit(); FullscreenOnce(); }
        GetKeysFn cur = *slot;
        if (cur == exeGetKeys && exeGetKeys) {
            s_orig_getkeys = exeGetKeys;
            InterlockedExchangePointer((PVOID volatile*)slot, (PVOID)&HookedGetKeys);
            HostLog(nullptr, "input hook installed");
            logged = true;
        } else if (cur && cur != &HookedGetKeys && !logged) {
            HostLog(nullptr, "input.getKeys points to an unexpected function, not hooking");
            logged = true;
        }
        Sleep(logged ? 250 : 20);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        s_self = inst;
        DisableThreadLibraryCalls(inst);
        s_exe_base = (uintptr_t)GetModuleHandleA(NULL);
        auto dos = (IMAGE_DOS_HEADER*)s_exe_base;
        auto nt = (IMAGE_NT_HEADERS*)(s_exe_base + dos->e_lfanew);
        s_exe_ts = nt->FileHeader.TimeDateStamp;

        GetModuleFileNameA(NULL, s_game_dir, MAX_PATH);
        char* slash = strrchr(s_game_dir, '\\');
        if (slash) *slash = 0;
        std::string logPath = std::string(s_game_dir) + "\\mods\\modhost.log";
        s_log = _fsopen(logPath.c_str(), "w", _SH_DENYWR);
        s_perfHist = _fsopen((std::string(s_game_dir) + "\\mods\\perf_history.log").c_str(), "a", _SH_DENYWR);
        if (s_perfHist) { SYSTEMTIME t; GetLocalTime(&t); fprintf(s_perfHist, "---- session %04d-%02d-%02d %02d:%02d:%02d ----\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); fflush(s_perfHist); }

        s_api.api_version = CV64_MOD_API_VERSION;
        s_api.exe_timestamp = s_exe_ts;
        s_api.exe_is_known_build = (s_exe_ts == KNOWN_EXE_TIMESTAMP);
        s_api.exe_base = s_exe_base;
        s_api.GetRDRAM = HostGetRDRAM;
        s_api.AddInputCallback = HostAddInputCallback;
        s_api.Log = HostLog;
        s_api.AddFrameCallback = HostAddFrameCallback;
        HostLog(nullptr, "CV64 mod host started (exe timestamp %08X, %s build)", s_exe_ts,
                s_api.exe_is_known_build ? "known" : "UNKNOWN");

        /* The exe hardcodes two GLideN64 settings in CV64_Config_ApplyToGLideN64 and ignores
         * its own settings menu for them. The host makes them follow the user's files:
         *  - ThreadedVideo = true always: now follows the menu's "Threaded Video" checkbox
         *    (patches\\cv64_threading.ini [Threading] enable_async_graphics). With the
         *    Intel driver it crashes on exit, which loses the shader cache.
         *  - txCacheSize = 256 always (the menu slider resets, and saving the menu writes
         *    256 back to patches\\cv64_graphics.ini): now mods\\host.ini [Graphics]
         *    texture_cache_mb, a file the menu never touches. */
        OrInit(); GuardKeys(); if (s_api.exe_is_known_build) IaInit();
        if (s_api.exe_is_known_build) {
            std::string thr = std::string(s_game_dir) + "\\patches\\cv64_threading.ini";
            std::string gfx = std::string(s_game_dir) + "\\mods\\host.ini";
            char v[16] = "";
            GetPrivateProfileStringA("Threading", "enable_async_graphics", "false", v, sizeof v, thr.c_str());
            bool threaded = _stricmp(v, "true") == 0 || strcmp(v, "1") == 0;
            uint8_t* site = (uint8_t*)s_exe_base + 0x1E78A;
            static const uint8_t ORIG[4] = { 0x44, 0x8B, 0x75, 0xE8 }, NEW[4] = { 0x45, 0x33, 0xF6, 0x90 };
            DWORD old;
            if (!threaded && memcmp(site, ORIG, 4) == 0 && VirtualProtect(site, 4, PAGE_EXECUTE_READWRITE, &old)) {
                memcpy(site, NEW, 4); VirtualProtect(site, 4, old, &old);
                FlushInstructionCache(GetCurrentProcess(), site, 4);
            }
            s_threadedVideo = threaded; KeepSettings(); OrPicture();
            HostLog(nullptr, "threaded video: %s (menu checkbox)", threaded ? "on" : "off");

            /* the exe's settings menu rewrites patches\\cv64_graphics.ini on Apply and drops the
             * [TextureFilter] section; put the user's choice back before the exe reads it */
            {
                std::string pg = std::string(s_game_dir) + "\\patches\\cv64_graphics.ini";
                char em[16] = "";
                GetPrivateProfileStringA("Graphics", "tx_enhancement_mode", "", em, sizeof em, gfx.c_str());
                if (s_orig) strcpy_s(em, "0"); const int imp = s_orig ? 0 : 1; int want = atoi(em); GetPrivateProfileStringA("Graphics", "hd_text_font", "Bradley MoF", s_tdFace, sizeof s_tdFace, gfx.c_str()); ImgInit(imp && GetPrivateProfileIntA("Graphics", "hair", 1, gfx.c_str()) != 0); ModelsHdInit(imp && GetPrivateProfileIntA("Graphics", "round_models", 1, gfx.c_str()), GetPrivateProfileIntA("Graphics", "art_light", 1, gfx.c_str())); TextHdInit(want, imp && GetPrivateProfileIntA("Graphics", "hd_text", 1, gfx.c_str()));
                if (em[0]) {
                    WritePrivateProfileStringA("TextureFilter", "tx_enhancement_mode", em, pg.c_str());
                    HostLog(nullptr, "texture enhancement mode: %s (mods\\host.ini)", em);
                }
            }
            int mb = GetPrivateProfileIntA("Graphics", "texture_cache_mb", 512, gfx.c_str());
            if (mb < 64) mb = 64; if (mb > 4096) mb = 4096;
            uint8_t* imm = (uint8_t*)s_exe_base + 0x1EF9A;   /* mov dword ptr [rbx+10h],100h */
            static const uint8_t TXO[7] = { 0xC7, 0x43, 0x10, 0x00, 0x01, 0x00, 0x00 };
            if (memcmp(imm, TXO, 7) == 0 && VirtualProtect(imm, 7, PAGE_EXECUTE_READWRITE, &old)) {
                memcpy(imm + 3, &mb, 4); VirtualProtect(imm, 7, old, &old);
                FlushInstructionCache(GetCurrentProcess(), imm, 7);
                HostLog(nullptr, "texture cache: %d MB (mods\\host.ini texture_cache_mb)", mb);
            }
        }

        HANDLE t = CreateThread(NULL, 0, HostThread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    } else if (reason == DLL_PROCESS_DETACH) {
        s_stop = 1;
        if (s_log) { fclose(s_log); s_log = nullptr; }
    }
    return TRUE;
}
