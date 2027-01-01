/* Automatic controller and mouse (included by cv64_modhost.cpp). Same logic as the Frogger port:
 *  - any controller is recognised by itself (SDL2: Xbox, PlayStation, Switch, generic), also when plugged in during play;
 *    the first one connected plays. The exe only knows XInput, so it is handed an XInput picture of that controller.
 *  - the device used last decides which button names show on screen and whether the pointer shows.
 *  - in the menus the mouse is a pointer: pointing marks an option, left click chooses, right click goes back, the wheel steps. */
#include <xinput.h>
#include <wincodec.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
struct IaPad { WORD btn; BYTE lt, rt; short lx, ly, rx, ry; };
static SRWLOCK s_iaLock = SRWLOCK_INIT; static IaPad s_iaPad; static bool s_iaOn; static DWORD s_iaPacket = 1; static volatile LONG s_iaStyle = 4, s_iaPadStyle = 2, s_iaForce = 0, s_iaPointer, s_iaEnabled = 1, s_iaMouse = 1; static bool s_iaTest, s_iaPlayT; static volatile ULONGLONG s_iaT0; static volatile LONG s_iaRumble;
static bool IaFocus() { if (s_iaTest) return true; DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
static void IaUsed(int style) { if (s_iaStyle == style) return; InterlockedExchange(&s_iaStyle, style); HostLog(nullptr, "input: now %s", style == 1 ? "PlayStation controller" : style == 2 ? "Xbox controller" : style == 3 ? "Switch controller" : "keyboard and mouse"); }
/* button names on screen: 1 PlayStation, 2 Xbox, 3 Switch, 4 keyboard and mouse */
extern "C" __declspec(dllexport) int CV64ModHost_InputStyle(void) { return s_iaForce ? s_iaForce : s_iaStyle; }
extern "C" __declspec(dllexport) int CV64ModHost_PointerMode(void) { return s_iaPointer; }
/* ---- the player's own layout, mods\\host.ini [Pad]: action = button. While playing, the controller handed out is not the real one but one
 * where every action sits on the button the host and the mods expect it on; in menus, texts and scenes it is the real one. */
enum { PA_JUMP, PA_CROUCH, PA_ATTACK, PA_SHORT, PA_AIM, PA_SUB, PA_WALK, PA_PREV, PA_NEXT, PA_USE, PA_RUN, PA_LOCK, PA_SPECIAL, PA_MAP, PA_STYLE, PA_SHOULDER, PA_TPREV, PA_TNEXT, PA_N };
static const char* const PA_KEY[PA_N] = { "jump", "crouch", "attack", "short_attack", "aim", "subweapon", "walk", "weapon_prev", "weapon_next", "use", "run", "lock", "special", "map", "camera_style", "shoulder", "target_prev", "target_next" };
static const char* const PA_DEF[PA_N] = { "a", "b", "rt", "x", "lt", "rb", "lb", "none", "up", "x", "l3", "r3", "y", "l3", "down", "none", "left", "right" };
static const char* const PB_NAME[] = { "none", "a", "b", "x", "y", "lb", "rb", "lt", "rt", "l3", "r3", "up", "down", "left", "right", "back" };
static const WORD PB_BIT[] = { 0, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_BACK };
static int s_paBtn[PA_N]; static volatile LONG s_iaPlay, s_iaHeld /* pressed since before play went on: not an order */, s_iaTrig /* 1 left, 2 right */;
static void IaLayout(const char* ini) { std::string all; for (int a = 0; a < PA_N; ++a) { char v[16]; GetPrivateProfileStringA("Pad", PA_KEY[a], PA_DEF[a], v, sizeof v, ini); int k = -1; for (int pass = 0; pass < 2 && k < 0; ++pass) for (int i = 0; i < 16; ++i) if (!_stricmp(pass ? PA_DEF[a] : v, PB_NAME[i])) k = i; s_paBtn[a] = k; all += std::string(" ") + PA_KEY[a] + "=" + PB_NAME[k]; } HostLog(nullptr, "controller layout:%s", all.c_str()); }
/* which button does an action (its name in PA_KEY): for the texts on screen */
extern "C" __declspec(dllexport) const char* CV64ModHost_PadBind(const char* act) { for (int a = 0; a < PA_N; ++a) if (!strcmp(act, PA_KEY[a])) return PB_NAME[s_paBtn[a]]; return "none"; }
/* running and the minimap on one button: with the stick pushed it runs, standing still it is the map. Decided when pressed */
static volatile LONG s_iaPair; /* 1 run, 2 map */
static bool IaPairOn() { return s_paBtn[PA_RUN] && s_paBtn[PA_RUN] == s_paBtn[PA_MAP]; }
static void IaPairStep(const IaPad& p) { static bool was; if (!IaPairOn()) return; int k = s_paBtn[PA_RUN]; bool dn = k == 7 ? s_iaTrig & 1 : k == 8 ? (s_iaTrig & 2) != 0 : (p.btn & (WORD)~s_iaHeld & PB_BIT[k]) != 0;
    if (dn != was) { was = dn; InterlockedExchange(&s_iaPair, !dn ? 0 : (double)p.lx * p.lx + (double)p.ly * p.ly > 10000.0 * 10000.0 ? 1 : 2); if (dn && s_iaTest) HostLog(nullptr, "controller: shared button, stick %d %d", p.lx, p.ly); } }
static DWORD IaActsOf(const IaPad& p) { WORD b = p.btn & (WORD)~s_iaHeld; DWORD on = 0; for (int a = 0; a < PA_N; ++a) { int k = s_paBtn[a]; if (k == 7 ? s_iaTrig & 1 : k == 8 ? s_iaTrig & 2 : (b & PB_BIT[k]) != 0) on |= 1u << a; } if (IaPairOn()) { on &= ~(1u << PA_RUN | 1u << PA_MAP); if (s_iaPair) on |= 1u << (s_iaPair == 1 ? PA_RUN : PA_MAP); } return on; }
static IaPad IaAsPlayed(const IaPad& p) { DWORD on = IaActsOf(p); IaPad o = p; o.lt = on >> PA_AIM & 1 ? 255 : 0; o.rt = 0; o.btn = p.btn & XINPUT_GAMEPAD_START;
    static const WORD TO[PA_N] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_DPAD_LEFT, 0, XINPUT_GAMEPAD_DPAD_DOWN, 0, 0, 0, XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB, 0, XINPUT_GAMEPAD_BACK, 0, 0, 0 };
    for (int a = 0; a < PA_N; ++a) if (on >> a & 1) o.btn |= TO[a]; return o; }
/* actions being held right now, one bit each in PA_ order; 0 outside play */
extern "C" __declspec(dllexport) DWORD CV64ModHost_PadActs(void) { if (!s_iaPlay || !IaFocus()) return 0; AcquireSRWLockShared(&s_iaLock); IaPad p = s_iaPad; bool on = s_iaOn; ReleaseSRWLockShared(&s_iaLock); return on ? IaActsOf(p) : 0; }
/* the whole controller, for the mods */
extern "C" __declspec(dllexport) DWORD CV64ModHost_Pad(DWORD i, XINPUT_STATE* s) {
    if (!s || i) return ERROR_DEVICE_NOT_CONNECTED; AcquireSRWLockShared(&s_iaLock); IaPad p = s_iaPad; bool on = s_iaOn; s->dwPacketNumber = s_iaPacket; ReleaseSRWLockShared(&s_iaLock); if (!on) return ERROR_DEVICE_NOT_CONNECTED;
    if (!IaFocus()) p = IaPad(); if (s_iaPlay) p = IaAsPlayed(p); s->Gamepad.wButtons = p.btn; s->Gamepad.bLeftTrigger = p.lt; s->Gamepad.bRightTrigger = p.rt; s->Gamepad.sThumbLX = p.lx; s->Gamepad.sThumbLY = p.ly; s->Gamepad.sThumbRX = p.rx; s->Gamepad.sThumbRY = p.ry; return 0; }
/* ... and for the exe: without the buttons the host and the mods use (triggers, LB, left stick click; while playing also the d-pad) */
static DWORD WINAPI IaXInput(DWORD i, XINPUT_STATE* s) { if (s_orig) return ERROR_DEVICE_NOT_CONNECTED; DWORD r = CV64ModHost_Pad(i, s); if (!r) { if (s_iaPlay) s->Gamepad.wButtons &= ~15; s->Gamepad.bLeftTrigger = s->Gamepad.bRightTrigger = 0; s->Gamepad.wButtons &= ~(XINPUT_GAMEPAD_LEFT_SHOULDER | (s->Gamepad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB ? XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB : 0)); } return r; }
static DWORD WINAPI IaXVibe(DWORD i, XINPUT_VIBRATION* v) { if (i || !v) return ERROR_DEVICE_NOT_CONNECTED; InterlockedExchange(&s_iaRumble, (LONG)((DWORD)v->wLeftMotorSpeed << 16 | v->wRightMotorSpeed)); return s_iaOn || s_orig ? 0 : ERROR_DEVICE_NOT_CONNECTED; }
/* the mouse buttons are not game buttons while the mouse works the menus */
typedef SHORT (WINAPI *IaGaks)(int); static IaGaks s_iaGaks;
static SHORT WINAPI IaKey(int k) { { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); if (pid != GetCurrentProcessId()) return 0; } /* typing in another window is not playing */ if (s_iaPointer && (k == VK_LBUTTON || k == VK_RBUTTON || k == VK_MBUTTON)) return 0; return s_iaGaks ? s_iaGaks(k) : GetAsyncKeyState(k); }

/* ---- SDL2, the copy the game already uses ---- */
struct IaVirt { WORD version, type, naxes, nbuttons, nhats, vendor, product, padding; DWORD bmask, amask; const char* name; void* fn[7]; };
static struct { int (*Init)(DWORD); int (*SetHint)(const char*, const char*); int (*Num)(); int (*IsPad)(int); void* (*Open)(int); void (*Close)(void*); int (*Attached)(void*); const char* (*Name)(void*); int (*Type)(void*); WORD (*Vendor)(void*);
    BYTE (*Btn)(void*, int); short (*Axis)(void*, int); void (*Update)(); int (*Rumble)(void*, WORD, WORD, DWORD); int (*LED)(void*, BYTE, BYTE, BYTE); void (*Player)(void*, int); int (*Events)(int); void* (*Joy)(void*); int (*VAttach)(const IaVirt*); int (*IsVirt)(int); int (*VBtn)(void*, int, BYTE); int (*VAxis)(void*, int, short); } sd;
static int IaStyleOf(void* p) { int t = sd.Type ? sd.Type(p) : 0; WORD v = sd.Vendor ? sd.Vendor(p) : 0; if (t == 3 || t == 4 || t == 7 || v == 0x054C) return 1; if (t == 5 || (t >= 11 && t <= 13) || v == 0x057E) return 3; return 2; }
/* testing aid: CV64_PADSCRIPT="ms:button:length,..." button 0-14 SDL buttons, 100+axis (full), 200+axis (full, negative) */
static void IaScript(void* pad, ULONGLONG t) { static char s[2048]; static int on = -1; if (on < 0) on = GetEnvironmentVariableA("CV64_PADSCRIPT", s, sizeof s) ? 1 : 0; if (!on) return; void* j = sd.Joy(pad); BYTE b[15] = {}; short a[6] = { 0, 0, 0, 0, -32768, -32768 };
    for (const char* p = s; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : nullptr) { unsigned at, k, len; if (sscanf(p, "%u:%u:%u", &at, &k, &len) != 3 || s_iaPlayT || t < at || t >= at + len) continue; if (k < 15) b[k] = 1; else if (k >= 100 && k < 106) a[k - 100] = 32767; else if (k >= 200 && k < 206) a[k - 200] = -32767; }
    for (int i = 0; i < 15; ++i) sd.VBtn(j, i, b[i]); for (int i = 0; i < 6; ++i) sd.VAxis(j, i, a[i]); }
#include "n64_pad.h"
static void IaMouseTest(ULONGLONG t);
static DWORD WINAPI IaThread(LPVOID) {
    HMODULE d = GetModuleHandleA("SDL2.dll"); if (!d) return 0; auto g = [&](const char* n) { return (void*)GetProcAddress(d, n); };
    *(void**)&sd.Init = g("SDL_InitSubSystem"); *(void**)&sd.SetHint = g("SDL_SetHint"); *(void**)&sd.Num = g("SDL_NumJoysticks"); *(void**)&sd.IsPad = g("SDL_IsGameController"); *(void**)&sd.Open = g("SDL_GameControllerOpen"); *(void**)&sd.Close = g("SDL_GameControllerClose"); *(void**)&sd.Attached = g("SDL_GameControllerGetAttached");
    *(void**)&sd.Name = g("SDL_GameControllerName"); *(void**)&sd.Type = g("SDL_GameControllerGetType"); *(void**)&sd.Vendor = g("SDL_GameControllerGetVendor"); *(void**)&sd.Btn = g("SDL_GameControllerGetButton"); *(void**)&sd.Axis = g("SDL_GameControllerGetAxis"); *(void**)&sd.Update = g("SDL_GameControllerUpdate"); *(void**)&sd.Rumble = g("SDL_GameControllerRumble");
    *(void**)&sd.LED = g("SDL_GameControllerSetLED"); *(void**)&sd.Player = g("SDL_GameControllerSetPlayerIndex"); *(void**)&sd.Events = g("SDL_GameControllerEventState"); *(void**)&sd.Joy = g("SDL_GameControllerGetJoystick"); *(void**)&sd.VAttach = g("SDL_JoystickAttachVirtualEx"); *(void**)&sd.IsVirt = g("SDL_JoystickIsVirtual"); *(void**)&sd.VBtn = g("SDL_JoystickSetVirtualButton"); *(void**)&sd.VAxis = g("SDL_JoystickSetVirtualAxis");
    if (!sd.Init || !sd.SetHint || !sd.Num || !sd.IsPad || !sd.Open || !sd.Close || !sd.Attached || !sd.Btn || !sd.Axis || !sd.Update) { HostLog(nullptr, "controller: SDL2 functions missing"); return 0; }
    sd.SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "1"); sd.SetHint("SDL_JOYSTICK_RAWINPUT", "0"); sd.SetHint("SDL_JOYSTICK_THREAD", "1"); sd.SetHint("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0");
    if (sd.Init(0x2000) != 0) { HostLog(nullptr, "controller: SDL2 did not start"); return 0; } if (sd.Events) sd.Events(0);
    char tp[16]; bool virt = false; if (GetEnvironmentVariableA("CV64_PADTEST", tp, sizeof tp) && sd.IsVirt && sd.VAttach && sd.VBtn && sd.VAxis && sd.Joy) { virt = true; static IaVirt v; v.version = 1; v.type = 1; v.naxes = 6; v.nbuttons = 15; v.vendor = tp[0] == 'p' ? 0x054C : tp[0] == 's' ? 0x057E : 0x045E; v.product = 0x0CE6; v.name = "Test controller"; HostLog(nullptr, "controller: test device %d", sd.VAttach(&v)); }
    void* raw = nullptr; ULONGLONG rawAt = 0; if (s_orig) NbInit(d);
    void* pad = nullptr; ULONGLONG look = 0; LONG rum = 0; ULONGLONG rumAt = 0; IaPad was = {}; HostLog(nullptr, "controller: automatic recognition on");
    for (;;) { Sleep(4); if (s_closing) return 0; sd.Update(); ULONGLONG t = GetTickCount64(); IaMouseTest(t - s_iaT0);
        if (s_orig && s_nbGuid[0]) {   /* the controller the guide was done with comes first */
            if (raw && !sj.Attached(raw)) { sj.Close(raw); raw = nullptr; InterlockedExchange(&s_n64Keys, 0); HostLog(nullptr, "N64 controller: unplugged"); }
            if (!raw && t >= rawAt) { rawAt = t + 500; raw = NbFind(sd.Num()); if (raw) { const char* nm = sj.Name ? sj.Name(raw) : nullptr; HostLog(nullptr, "N64 controller: %s ready", nm ? nm : "?"); } }
            if (raw) { if (virt) { if (!pad) pad = sd.Open(0); if (pad) IaScript(pad, t - s_iaT0); } InterlockedExchange(&s_n64Keys, (LONG)NbRaw(raw)); LONG r = s_iaRumble; if (sj.Rumble && (r != rum || (r && t - rumAt > 800))) { rum = r; rumAt = t; sj.Rumble(raw, (WORD)((DWORD)r >> 16), (WORD)r, r ? 1500 : 0); } continue; } }
        if (pad && !sd.Attached(pad)) { sd.Close(pad); pad = nullptr; AcquireSRWLockExclusive(&s_iaLock); s_iaOn = false; s_iaPad = IaPad(); ReleaseSRWLockExclusive(&s_iaLock); InterlockedExchange(&s_n64Keys, 0); HostLog(nullptr, "controller: unplugged"); IaUsed(4); }
        if (!pad && t >= look) { look = t + 500; int n = sd.Num(); for (int i = 0; i < n && !pad; ++i) if (sd.IsPad(i) && (!virt || sd.IsVirt(i))) pad = sd.Open(i);   /* a test never touches the real controller */
            if (pad) { int st = IaStyleOf(pad); InterlockedExchange(&s_iaPadStyle, st); if (sd.Player) sd.Player(pad, 0); if (sd.LED) sd.LED(pad, 160, 12, 12); const char* nm = sd.Name(pad); HostLog(nullptr, "controller: %s (type %d, vendor %04X)", nm ? nm : "?", sd.Type ? sd.Type(pad) : -1, sd.Vendor ? sd.Vendor(pad) : 0); was = IaPad(); AcquireSRWLockExclusive(&s_iaLock); s_iaOn = true; ReleaseSRWLockExclusive(&s_iaLock); IaUsed(st); } }
        if (!pad) continue; if (virt) IaScript(pad, t - s_iaT0);
        static const WORD M[15] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y, XINPUT_GAMEPAD_BACK, 0, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT };
        IaPad p = {}; for (int i = 0; i < 15; ++i) if (sd.Btn(pad, i)) p.btn |= M[i]; if (sd.Btn(pad, 20)) p.btn |= XINPUT_GAMEPAD_BACK;                       /* the touch pad's click */
        auto inv = [](short v) { return (short)(v <= -32767 ? 32767 : -v); }; p.lx = sd.Axis(pad, 0); p.ly = inv(sd.Axis(pad, 1)); p.rx = sd.Axis(pad, 2); p.ry = inv(sd.Axis(pad, 3)); p.lt = (BYTE)(max((int)sd.Axis(pad, 4), 0) >> 7); p.rt = (BYTE)(max((int)sd.Axis(pad, 5), 0) >> 7);
        { LONG g = s_iaTrig; if (p.lt > 90) g |= 1; else if (p.lt < 55) g &= ~1; if (p.rt > 90) g |= 2; else if (p.rt < 55) g &= ~2; if (g != s_iaTrig) InterlockedExchange(&s_iaTrig, g); if (s_iaHeld & ~p.btn) InterlockedAnd(&s_iaHeld, p.btn); IaPairStep(p); }
        bool moved = abs(p.lx) > 16000 || abs(p.ly) > 16000 || abs(p.rx) > 16000 || abs(p.ry) > 16000 || p.lt > 110 || p.rt > 110; if ((p.btn & ~was.btn) || moved) if (IaFocus()) IaUsed(s_iaPadStyle);
        if (s_orig) InterlockedExchange(&s_n64Keys, (LONG)NbPad(p));
        if (memcmp(&p, &was, sizeof p)) { AcquireSRWLockExclusive(&s_iaLock); s_iaPad = p; ++s_iaPacket; ReleaseSRWLockExclusive(&s_iaLock); was = p; }
        LONG r = s_iaRumble; if (sd.Rumble && (r != rum || (r && t - rumAt > 800))) { rum = r; rumAt = t; sd.Rumble(pad, (WORD)((DWORD)r >> 16), (WORD)r, r ? 1500 : 0); }
    }
}
static void* IaPatchPtr(void* from, void* to) {   /* an import found by its address: XInput is imported by number */
    if (!from) return nullptr; auto base = (uint8_t*)s_exe_base; auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew); auto& e = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + e.VirtualAddress); imp->Name; ++imp) for (auto a = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk); a->u1.Function; ++a) if ((void*)a->u1.Function == from) { DWORD old; if (!VirtualProtect(&a->u1.Function, 8, PAGE_READWRITE, &old)) return nullptr; a->u1.Function = (ULONGLONG)to; VirtualProtect(&a->u1.Function, 8, old, &old); return from; } return nullptr; }

/* ---- the game's side ---- */
/* 0 playing, 1 a scene, 2 a text or a pause between things, 3 a menu */
static int IaWhere(uint8_t* r) {
    uint32_t cs = cv64_rd32(r, 0x80389EF8u); int gs = (int)cv64_rd32(r, 0x80342084u); bool menu = cv64_rd16(r, 0x80389EEEu) != 0;
    if (menu || gs == 3 || gs == 4 || gs == 6 || gs == 7 || gs == 8 || gs == 10) return 3; if ((cv64_rd32(r, 0x80389F00u) & 1) && cs > 2 && cs != 0xFFFFFFFFu) return 1; if (gs != 2) return 1;
    if (cv64_rd32(r, 0x800D7AF8u) != 0 && cv64_rd16(r, 0x80389ED0u) != 0 && !cv64_rd16(r, 0x80389CCEu) && !cv64_rd16(r, 0x80389CC6u)) return 0; return 2; }
static uint32_t IaObj(uint8_t* r, int id, uint32_t from);
static void IaMenuLog(uint8_t* r) { static int on = -1; if (on < 0) { char e[4]; on = GetEnvironmentVariableA("CV64_MENULOG", e, 4) ? 1 : 0; } if (!on) return; static ULONGLONG at; ULONGLONG t = GetTickCount64(); if (t < at) return; at = t + 500; int w = IaWhere(r); if (w < 2) return;
    HostLog(nullptr, "MENU t=%llu where %d gs %d menu %d", t - s_iaT0, w, (int)cv64_rd32(r, 0x80342084u), (int)(int16_t)cv64_rd16(r, 0x80389EEEu));
    { char b[300]; int c = 0; for (uint32_t q = 0x80181460u; q < 0x80181480u; q += 4) c += snprintf(b + c, sizeof b - c, " %X", cv64_rd32(r, q)); c += snprintf(b + c, sizeof b - c, " |"); for (uint32_t q = 0x8018CA60u; q < 0x8018CA78u; q += 4) c += snprintf(b + c, sizeof b - c, " %X", cv64_rd32(r, q)); HostLog(nullptr, "  VARS%s", b); }
    if ((int)cv64_rd32(r, 0x80342084u) == 6) { uint32_t o = IaObj(r, 0x13, 0x80342060u), w = o ? cv64_rd32(r, o + 0x48) : 0; char b[400]; int c = 0; if (w >> 23 == 0x100) for (int q = 0; q < 0x60; q += 4) c += snprintf(b + c, sizeof b - c, " %X", cv64_rd32(r, w + q)); if (c) HostLog(nullptr, "  TITLE%s", b); }
    for (uint32_t a = 0x80342060u, n = 0; n < 384; ++n, a += 0x74) { int id = cv64_rd16(r, a) & 0x7FF; if (!id) continue; if (id != 0x127) { if (id >= 0x10 && id < 0x20 || id >= 0x126 && id <= 0x13F && id != 0x131) { char b[520]; int c = snprintf(b, sizeof b, "  OBJ %03X at %08X", id, a); for (int o = 0x08; o < 0x74; o += 4) c += snprintf(b + c, sizeof b - c, " %X", cv64_rd32(r, a + o)); uint32_t q = cv64_rd32(r, a + 0x70); if (q >> 23 == 0x100) { c += snprintf(b + c, sizeof b - c, " |"); for (int o = 0; o < 0x40; o += 4) c += snprintf(b + c, sizeof b - c, " %X", cv64_rd32(r, q + o)); } HostLog(nullptr, "%s", b); } continue; }
        uint32_t s = cv64_rd32(r, a + 0x70), k = cv64_rd32(r, a + 0x6C); if (s >> 23 != 0x100 || k >> 23 != 0x100) continue; uint32_t x = cv64_rd32(r, s + 8); char tx[200] = ""; int c = 0; if (x >> 23 == 0x100) for (int i = 0; i < 48 && c < 176; ++i) { uint16_t q = cv64_rd16(r, x + i * 2); if (q == 0xFFFF) break; if (q >= 0xA000) { c += snprintf(tx + c, sizeof tx - c, "<%04X>", q); if (c > 150) break; continue; } int z = q + 0x1E; tx[c++] = z >= 32 && z < 127 ? (char)z : '#'; } tx[c] = 0;
        HostLog(nullptr, "  T %08X fl %08X pos %d,%d z %.1f sc %.2f %.2f w %d opt %d lines %d num %d cur %d ini %d,%d par %08X '%s'", s, cv64_rd32(r, s), (int16_t)cv64_rd16(r, s + 0x14), (int16_t)cv64_rd16(r, s + 0x16), cv64_rdf(r, s + 0x18), cv64_rdf(r, s + 0x1C), cv64_rdf(r, s + 0x20), cv64_rd16(r, s + 0x2C), cv64_rd8(r, s + 0x2F), cv64_rd8(r, s + 0x30), cv64_rd8(r, k + 0x1B), cv64_rd8(r, k + 0x1C), (int16_t)cv64_rd16(r, k + 0x16), (int16_t)cv64_rd16(r, k + 0x18), cv64_rd32(r, a + 0x14), tx); } }
/* ---- the mouse in the menus ----
 * The menu on screen tells which option is marked and where its options are (320x240 picture, stretched over the window).
 * The mark is moved with the D-pad, as a player would, so the game's own rules, sounds and animations stay. */
struct IaBox { float x0, y0, x1, y1; };
struct IaMenu { int id, n, cur; bool side, any, back; IaBox b[8]; };   /* any: a click anywhere is "ok"; side: options are side by side */
static float s_iaMx = -1, s_iaMy = -1; static volatile LONG s_iaMoved, s_iaClick, s_iaBack, s_iaWheel, s_iaPrompt; static HCURSOR s_iaCur; static volatile bool s_iaCaptured;
static bool IaPtr(uint32_t a) { return a >> 23 == 0x100; }
static uint32_t IaObj(uint8_t* r, int id, uint32_t from) { for (uint32_t a = from; a < 0x80342060u + 384 * 0x74; a += 0x74) if ((cv64_rd16(r, a) & 0x7FF) == id && !(cv64_rd16(r, a + 2) & 0x8000)) return a; return 0; }
static void IaRows(IaMenu* m, int n, float x0, float x1, float first, float step) { m->n = n; for (int i = 0; i < n && i < 8; ++i) m->b[i] = { x0, first + step * i - step * 0.5f, x1, first + step * i + step * 0.5f }; }
static uint32_t IaObj(uint8_t* r, int id) { return IaObj(r, id, 0x80342060u); }
static bool IaFind(uint8_t* r, int where, IaMenu* m) {
    *m = IaMenu(); m->cur = -1; if (where < 2) return false; int gs = (int)cv64_rd32(r, 0x80342084u); uint32_t pm = where == 3 ? IaObj(r, 0x134) : 0, o; int pf = pm ? cv64_rd8(r, pm + 9) : -1;
    m->back = true;
    /* the item list and an item's page */
    if (pf == 5) { m->id = 5; m->any = true; uint32_t w = cv64_rd32(r, pm + 0x3C); o = 0; for (uint32_t a = 0x80342060u; (a = IaObj(r, 0x132, a)) != 0; a += 0x74) if (cv64_rd32(r, a + 0x68)) { o = a; break; }
        if (o && IaPtr(w = cv64_rd32(r, o + 0x6C))) { int cnt = (int)cv64_rd32(r, o + 0x68), pg = (int8_t)cv64_rd8(r, w + 1); m->cur = (int8_t)cv64_rd8(r, w + 2); if (pg < 1) pg = 1; int left = cnt - (pg - 1) * 5; if (left > 5) left = 5; if (left > 0 && m->cur >= 0 && m->cur < 5) { IaRows(m, left, 25, 290, 118, 17.6f); m->any = false; } } return true; }
    if (pf == 6) { m->id = 6; m->cur = (int8_t)cv64_rd8(r, pm + 0x52); IaRows(m, 2, 160, 304, 107, 17); return true; }
    /* texts with options: pause, yes or no, game over, talks */
    if (pf != 4) for (uint32_t a = 0x80342060u; (a = IaObj(r, 0x127, a)) != 0; a += 0x74) { uint32_t s = cv64_rd32(r, a + 0x70), k = cv64_rd32(r, a + 0x6C); if (!IaPtr(s) || !IaPtr(k)) continue; uint32_t f = cv64_rd32(r, s); int num = cv64_rd8(r, k + 0x1B), cur = cv64_rd8(r, k + 0x1C), lines = cv64_rd8(r, s + 0x30);
        if (!(f & 0x20) || (f & 0x80000000u) || num < 1 || num > 8 || cur >= num || ((f & 0x4000) != 0 && pf != 3)) continue;
        float x = (int16_t)cv64_rd16(r, s + 0x14), y = (int16_t)cv64_rd16(r, s + 0x16), w = cv64_rd16(r, s + 0x2C); m->id = 0x100 + (int)(s & 0xFFFF); m->cur = cur;
        if (f & 0x4000) IaRows(m, num, x, x + w, y + 9, 14); else if (gs == 3) IaRows(m, num, x, x + w + 20, y + 7, 16);
        else if (pm) { x = 160 + (x - 160) * 1.25f; y = 120 + (y - 120) * 1.25f; IaRows(m, num, x, x + w, y + 6 + 16 * (lines > num ? lines - num : 0), 16); }
        else { float h = CV64ModHost_HudScale(), hw = h * CV64ModHost_HudWide(); IaRows(m, num, 160 + (x - 160) * hw, 160 + (x + w - 160) * hw, 240 + (y + 17 + 14 * (lines > num ? lines - num : 0) - 240) * h, 14 * h); }
        return true; }
    if (where == 2) return false;                                                       /* a text without a question, a door: no pointer */
    /* character */
    if ((o = IaObj(r, 0x12E)) != 0) { uint32_t w = cv64_rd32(r, o + 0x70); m->id = 0x12E; int c = IaPtr(w) ? (int16_t)cv64_rd16(r, w + 0x22) : -1; if (c == 0 || c == 1) { m->cur = c; m->side = true; m->n = 2; m->b[0] = { 25, 40, 160, 205 }; m->b[1] = { 160, 40, 295, 205 }; } return true; }
    /* save files, difficulty, copy, erase */
    if ((o = IaObj(r, 0x12F)) != 0) { int f = cv64_rd8(r, o + 9); uint32_t w = cv64_rd32(r, o + 0x70); m->id = 0x1200 + f; if (!IaPtr(w)) return true;
        if (f == 5) { m->cur = cv64_rd8(r, o + 0x6D); m->n = 3; m->b[0] = { 58, 38, 262, 90 }; m->b[1] = { 58, 97, 262, 149 }; m->b[2] = { 58, 157, 262, 209 }; }
        else if (f == 10) { if (cv64_rd8(r, o + 0x5A) == 1) { m->id = 0x1300; m->any = true; } else { m->id = 0x1301; m->side = true; m->cur = (int)cv64_rd32(r, 0x8018CA6Cu); m->n = 2; m->b[0] = { 100, 120, 156, 155 }; m->b[1] = { 156, 120, 215, 155 }; } }
        else if (f == 11) { m->side = true; m->cur = (int)cv64_rd32(r, 0x8018CA6Cu); m->n = 2; m->b[0] = { 95, 135, 148, 165 }; m->b[1] = { 148, 135, 205, 165 }; }
        else if (f != 7) { uint32_t mx = cv64_rd32(r, 0x80181470u); int row = cv64_rd8(r, o + 0x6D); if (row < 3 && mx >= 1 && mx <= 2) { m->cur = (int)cv64_rd32(r, 0x8018146Cu); IaRows(m, (int)mx + 1, 58, 262, 113 - 60 + 60.0f * row, 22.5f); } }
        return true; }
    /* data and options menus */
    if ((o = IaObj(r, 0x12B)) != 0) { m->id = 0x1400 + cv64_rd8(r, o + 9); if (cv64_rd8(r, o + 9) == 3) { m->cur = (int)cv64_rd32(r, o + 0x68); IaRows(m, 4, 58, 262, 88, 35); } else m->any = true; return true; }
    if (gs == 6 && (o = IaObj(r, 0x00F)) != 0) { m->id = 0x13; m->back = false; m->cur = (int)cv64_rd32(r, o + 0x68); IaRows(m, 2, 110, 210, 152, 29); m->n = 3; m->b[2] = { 110, 196, 210, 220 }; return true; }
    m->id = 1; m->any = true; return true; }
static int IaHitAt(const IaMenu& m, float x, float y) { for (int i = 0; i < m.n && i < 8; ++i) if (x >= m.b[i].x0 && x < m.b[i].x1 && y >= m.b[i].y0 && y < m.b[i].y1) return i; return -1; }
/* bit 0: a menu is open, bit 1: it can be left, bit 2: options side by side, bit 3: more than one option */
extern "C" __declspec(dllexport) int CV64ModHost_MenuState(void) { return s_iaPrompt; }
/* testing aid: CV64_MOUSESCRIPT="ms:what:a:b,..." what m move (x,y in 320x240), l left click, r right click, w wheel (a) */
static void IaMouseTest(ULONGLONG t) { static char s[2048]; static int on = -1; static unsigned done; if (on < 0) on = GetEnvironmentVariableA("CV64_MOUSESCRIPT", s, sizeof s) ? 1 : 0; if (!on || s_iaPlayT) return; HWND w = *(HWND*)(s_exe_base + RVA_G_HWND); if (!w) return; RECT c; GetClientRect(w, &c); unsigned i = 0; static LPARAM at;
    for (const char* p = s; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : nullptr, ++i) { unsigned ms; char k; int a = 0, b = 0; if (i < done || sscanf(p, "%u:%c:%d:%d", &ms, &k, &a, &b) < 2 || t < ms) continue; done = i + 1; if (k == 'm') at = MAKELPARAM(a * c.right / 320, b * c.bottom / 240);
        if (k == 'm') PostMessageA(w, WM_MOUSEMOVE, 0, at); else if (k == 'l') { PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, at); PostMessageA(w, WM_LBUTTONUP, 0, at); } else if (k == 'r') { PostMessageA(w, WM_RBUTTONDOWN, MK_RBUTTON, at); PostMessageA(w, WM_RBUTTONUP, 0, at); } else if (k == 'w') PostMessageA(w, WM_MOUSEWHEEL, MAKEWPARAM(0, a * WHEEL_DELTA), at); } }
static const UINT IA_WM = WM_APP + 0x64; static volatile LONG s_iaWant = 1;   /* the game should take the mouse by itself, without a click */
typedef void (*IaCapture)(bool);
static bool IaIsCaptured() { return *(const bool*)(s_exe_base + 0x706F40 + 0x28); }
/* window thread. true: the message was the pointer's */
static bool IaProc(HWND w, UINT m, WPARAM wp, LPARAM lp, LRESULT* res) {
    if (m == IA_WM) { *res = 0; if (s_iaTest) return true; IaCapture cap = (IaCapture)(s_exe_base + 0x21790); bool on = IaIsCaptured(); if (wp == 0 && on) cap(false); if (wp == 1 && !on && GetForegroundWindow() == w) { cap(true); static int n; if (n++ < 10) HostLog(nullptr, "input: the game took the mouse"); } return true; }
    if (s_orig) { if (m == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) { SetCursor(NULL); *res = TRUE; return true; } return false; }
    if (m == WM_SETFOCUS) InterlockedExchange(&s_iaWant, 1);
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN) && !(m == WM_KEYDOWN && (lp & 0x40000000))) IaUsed(4);
    static LPARAM last = -1; if (m == WM_MOUSEMOVE && lp != last) { if (s_iaStyle != 4) { static LPARAM base; static ULONGLONG t0; ULONGLONG t = GetTickCount64(); if (t - t0 > 400) { t0 = t; base = lp; } int dx = (short)LOWORD(lp) - (short)LOWORD(base), dy = (short)HIWORD(lp) - (short)HIWORD(base); if (dx * dx + dy * dy > 144) IaUsed(4); } last = lp;   /* a nudge of the table does not count */
        RECT c; if (GetClientRect(w, &c) && c.right > 0 && c.bottom > 0) { s_iaMx = (short)LOWORD(lp) * 320.0f / c.right; s_iaMy = (short)HIWORD(lp) * 240.0f / c.bottom; if (s_iaStyle == 4) InterlockedExchange(&s_iaMoved, 1); } }
    if (m == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && s_gameStarted && !IaIsCaptured()) { if (s_iaPointer) { SetCursor(s_iaCur ? s_iaCur : LoadCursorA(NULL, IDC_ARROW)); *res = TRUE; return true; } if (s_iaStyle != 4) { SetCursor(NULL); *res = TRUE; return true; } }
    if (!s_iaPointer) return false; *res = 0;
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) { s_iaMx = 0; RECT c; if (GetClientRect(w, &c) && c.right > 0 && c.bottom > 0) { s_iaMx = (short)LOWORD(lp) * 320.0f / c.right; s_iaMy = (short)HIWORD(lp) * 240.0f / c.bottom; } InterlockedExchange(&s_iaClick, 1); return true; }
    if (m == WM_RBUTTONDOWN || m == WM_RBUTTONDBLCLK) { InterlockedExchange(&s_iaBack, 1); return true; }
    if (m == WM_MOUSEWHEEL) { static int acc; acc += GET_WHEEL_DELTA_WPARAM(wp); while (acc >= WHEEL_DELTA) { acc -= WHEEL_DELTA; InterlockedDecrement(&s_iaWheel); } while (acc <= -WHEEL_DELTA) { acc += WHEEL_DELTA; InterlockedIncrement(&s_iaWheel); } return true; }
    return m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONDOWN || m == WM_MBUTTONUP; }
static void IaShowPointer(bool on) { if ((s_iaPointer != 0) == on) return; InterlockedExchange(&s_iaPointer, on); InterlockedExchange(&s_iaClick, 0); InterlockedExchange(&s_iaBack, 0); InterlockedExchange(&s_iaWheel, 0); InterlockedExchange(&s_iaMoved, 0); }
/* the game's own "button settings" page is open (options: object 12B goes list (3) -> 4 -> page (2) with option 0; pause: page 4). It
 * (the start/save menu takes the same steps in the same 12B, but it comes with 12D instead of 12C)
 * only knows three N64 layouts, which would undo the player's own: ours is always the first one, and the mods draw what each button does */
static bool IaButtonPage(uint8_t* r, int where) { static int last; static bool on; if (where != 3) { last = 0; return on = false; } uint32_t o = IaObj(r, 0x12B), pm = IaObj(r, 0x134); int f = o ? cv64_rd8(r, o + 9) : 0;
    if (f != last) { if (f == 2 && last == 4) on = cv64_rd32(r, o + 0x68) == 0 && IaObj(r, 0x12C) && !IaObj(r, 0x12D); else on = false; last = f; } return on || (pm && cv64_rd8(r, pm + 9) == 4); }
/* input thread, once per poll */
static void IaMouseKeys(uint8_t* r, uint32_t* keys) {
    static IaMenu m; static int lastId = -1, target = -1, wheel, wasCur; static bool click; static ULONGLONG phase, clickAt, okAt; static int hold; ULONGLONG t = GetTickCount64(); int where = IaWhere(r); bool open = IaFind(r, where, &m);
    InterlockedExchange(&s_iaPrompt, open ? 1 | (m.back ? 2 : 0) | (m.side ? 4 : 0) | (m.any || m.n > 1 ? 8 : 0) | (IaButtonPage(r, where) ? 16 : 0) : 0);
    if (cv64_rd16(r, 0x80389C38u)) cv64_wr16(r, 0x80389C38u, 0); if (s_iaPrompt & 16) *keys &= 0xFFF0u;
    static ULONGLONG since; static bool was; if (open != was) { was = open; since = t; } bool mouse = s_iaEnabled && s_iaMouse && s_iaStyle == 4;
    HWND w = *(HWND*)(s_exe_base + RVA_G_HWND);
    if (open && mouse) { if (IaIsCaptured()) { s_iaCaptured = true; static ULONGLONG at; if (t - at > 200) { at = t; PostMessageA(w, IA_WM, 0, 0); } } IaShowPointer(true); }
    else if (!open && s_iaPointer && t - since > 250) { IaShowPointer(false); }         /* back to the game: the mouse is the camera again */
    else if (open && !mouse && s_iaPointer) IaShowPointer(false);
    /* playing (or a scene): take the mouse once after starting, coming from a menu or back to the window. Let go on purpose, it stays free until a click */
    { static ULONGLONG at; if (!open && !s_iaPointer && where < 2 && s_iaStyle == 4 && s_iaWant && t - at > 200) { at = t; if (IaIsCaptured()) InterlockedExchange(&s_iaWant, 0); else if (GetForegroundWindow() == w && (int)cv64_rd32(r, 0x80342084u) == 2) PostMessageA(w, IA_WM, 1, 0); } if (open && mouse) InterlockedExchange(&s_iaWant, 1); }
    if (!open || !s_iaPointer) { target = -1; click = false; wheel = 0; hold = 0; lastId = -1; return; }
    if (m.id != lastId) { if (GetEnvironmentVariableA("CV64_MENULOG", nullptr, 0)) HostLog(nullptr, "pointer: menu %X, %d options, at %d", m.id, m.n, m.cur); lastId = m.id; target = -1; click = false; wheel = 0; hold = 0; InterlockedExchange(&s_iaClick, 0); InterlockedExchange(&s_iaMoved, 0); }
    if (m.cur >= m.n) m.cur = -1;
    if (InterlockedExchange(&s_iaMoved, 0) && !click) { int h = IaHitAt(m, s_iaMx, s_iaMy); target = h >= 0 && m.cur >= 0 ? h : -1; clickAt = t; }
    if (InterlockedExchange(&s_iaClick, 0)) { int h = IaHitAt(m, s_iaMx, s_iaMy); if (m.any || m.cur < 0) { if (m.any) okAt = t + 110; } else if (h >= 0) { target = h; click = true; clickAt = t; } }
    if (InterlockedExchange(&s_iaBack, 0)) { InterlockedExchange(&s_menuKey, VK_ESCAPE); InterlockedExchange64(&s_escUntil, (LONG64)t + 130); }
    wheel += InterlockedExchange(&s_iaWheel, 0); if (wheel > 6) wheel = 6; if (wheel < -6) wheel = -6; if (wheel) { target = -1; click = false; }
    if (t < okAt) { *keys |= CV64_BTN_A; return; }
    if (*keys & 0xF) { target = -1; click = false; }                                                                  /* keys or controller in use: they win */
    if (hold) { bool go = m.cur == wasCur; if (go && t < phase) { *keys |= hold; return; } if (!go || t >= phase) { hold = 0; phase = t + 45; } return; }
    if (t < phase) return;
    if (target >= 0 && (t - clickAt > 2500 || target >= m.n)) { target = -1; click = false; }
    int d = wheel ? wheel : target >= 0 && m.cur >= 0 ? target - m.cur : 0;
    if (d) { hold = m.side ? (d > 0 ? 1 : 2) : (d > 0 ? 4 : 8); wasCur = m.cur; phase = t + (wheel && m.cur < 0 ? 60 : 90); if (wheel) wheel += wheel > 0 ? -1 : 1; *keys |= hold; return; }
    if (click && target == m.cur) { click = false; target = -1; okAt = t + 110; *keys |= CV64_BTN_A; } }
/* testing aid: CV64_SCAN="t0,t1,t2,t3" finds the bytes that go a,b,a,b at those moments */
static void IaScan(uint8_t* r) { static int on = -1; static unsigned t[4]; static uint8_t* c[4]; static int n; if (on < 0) { char e[80]; on = GetEnvironmentVariableA("CV64_SCAN", e, sizeof e) && sscanf(e, "%u,%u,%u,%u", t, t + 1, t + 2, t + 3) == 4; } if (on != 1 || n > 3 || GetTickCount64() - s_iaT0 < t[n]) return;
    c[n] = (uint8_t*)malloc(0x800000); memcpy(c[n], r, 0x800000); if (++n < 4) return; int k = 0; for (uint32_t i = 0; i < 0x800000 && k < 60; ++i) if (c[0][i] == c[2][i] && c[1][i] == c[3][i] && c[0][i] != c[1][i] && ((c[0][i] < 4 && c[1][i] < 4) || (i >= 0x271000 && i < 0x280000) || (i >= 0x342000 && i < 0x354000))) { ++k; HostLog(nullptr, "SCAN %08X: %d %d", 0x80000000u | (i ^ 3), c[0][i], c[1][i]); } }
/* title screen: a third option, "quit the game", which the game itself does not have. The mark (0 start, 1 options) is given a 2 while on it */
static volatile LONG s_iaTitle;   /* 0 not there, 1 shown, 2 marked */
extern "C" __declspec(dllexport) int CV64ModHost_TitleQuit(void) { return s_iaTitle; }
static void IaTitle(uint32_t* keys) {
    static bool sel, block; static ULONGLONG up; static int was; uint8_t* r = HostGetRDRAM(); uint32_t o = r && (int)cv64_rd32(r, 0x80342084u) == 6 ? IaObj(r, 0x00F) : 0; int y = (int8_t)(*keys >> 24);
    int now = ((*keys & 8) || y > 40 ? 1 : 0) | ((*keys & 4) || y < -40 ? 2 : 0) | (*keys & 0x90 ? 4 : 0), dn = now & ~was; was = now; if (!o) { sel = block = false; InterlockedExchange(&s_iaTitle, 0); return; }
    int cur = (int)cv64_rd32(r, o + 0x68); if (block && !now) block = false;
    auto lit = [&](int c) { for (int i = 0; i < 2; ++i) { uint32_t m = cv64_rd32(r, o + 0x2C + i * 4); if (IaPtr(m)) cv64_wr32(r, m + 0x14, (cv64_rd32(r, m + 0x14) & 0xFFFFFFu) | (c == i ? 0xFF000000u : 0x80000000u)); } };   /* the words' own brightness */
    if (sel) { lit(2); if (dn & 3) { lit(dn & 1 ? 1 : 0); sel = false; block = true; cv64_wr32(r, o + 0x68, dn & 1 ? 1 : 0); } else { cv64_wr32(r, o + 0x68, 2); if (dn & 4) { HostLog(nullptr, "title: quit chosen"); PostMessageA(*(HWND*)(s_exe_base + RVA_G_HWND), WM_CLOSE, 0, 0); } } *keys = 0; }
    else if (!block && (dn & 1) && cur == 0) up = GetTickCount64() + 400;                  /* the game goes to its last option first, or it keeps "start" lit */
    else if (!block && (((dn & 2) && cur == 1) || (up > GetTickCount64() && cur == 1))) { up = 0; sel = block = true; lit(2); cv64_wr32(r, o + 0x68, 2); }
    if (block) *keys = 0; InterlockedExchange(&s_iaTitle, sel ? 2 : 1); }
/* taking and the close attack on one button: it takes; if a moment later the game did nothing with it (no text, no scene, no item
 * at the feet) it becomes the attack */
static bool IaItemNear(uint8_t* r) { uint32_t pd = cv64_rd32(r, 0x800D7AF8u), m = IaPtr(pd) ? cv64_rd32(r, pd + 0x0C) : 0; if (!IaPtr(m)) return false; for (uint32_t a = 0x80342060u; (a = IaObj(r, 0x27, a)) != 0; a += 0x74) { uint32_t q = cv64_rd32(r, a + 0x24); if (!IaPtr(q)) continue; float x = cv64_rdf(r, q + 0x40) - cv64_rdf(r, m + 0x40), y = cv64_rdf(r, q + 0x44) - cv64_rdf(r, m + 0x44), z = cv64_rdf(r, q + 0x48) - cv64_rdf(r, m + 0x48); if (x * x + z * z < 25 * 25 && fabsf(y) < 30) return true; } return false; }
static uint32_t IaTakeOrHit(uint8_t* r, bool down, bool play) { static ULONGLONG at, hit; static bool was, wait; ULONGLONG t = GetTickCount64(); if (!play) { wait = false; hit = 0; was = down; return 0; }
    if (down && !was) { at = t; wait = !IaItemNear(r); hit = 0; } was = down; if (wait && t - at >= 100) { wait = false; hit = t + 120; }
    if (t < hit) return CV64_BTN_L_C; return at && t - at < 90 ? CV64_BTN_R_C : 0; }
/* extra controller buttons, in the N64's terms. Everything the player had set up stays as it is */
static void IaTestClock(uint8_t* r) { if (s_iaPlayT && IaWhere(r) == 0) { s_iaPlayT = false; s_iaT0 = GetTickCount64(); HostLog(nullptr, "input: test clock starts"); } }
static void IaKeys(uint32_t* keys) {
    uint8_t* r = HostGetRDRAM(); if (!r) return; IaTestClock(r); IaMenuLog(r); IaScan(r); IaMouseKeys(r, keys); int w = IaWhere(r);
    { static ULONGLONG away; ULONGLONG t = GetTickCount64(); if (w) { if (!away) away = t; } else { if (away && t - away > 300) { AcquireSRWLockShared(&s_iaLock); InterlockedExchange(&s_iaHeld, s_iaPad.btn); ReleaseSRWLockShared(&s_iaLock); } away = 0; } InterlockedExchange(&s_iaPlay, w == 0); }
    XINPUT_STATE s; if (CV64ModHost_Pad(0, &s)) return; static WORD was; WORD b = s.Gamepad.wButtons, dn = b & ~was; was = b;
    const bool both = s_paBtn[PA_USE] && s_paBtn[PA_USE] == s_paBtn[PA_SHORT]; if (both) *keys |= IaTakeOrHit(r, w == 0 && (b & XINPUT_GAMEPAD_DPAD_RIGHT), w == 0);
    if (w == 0) { if (b & XINPUT_GAMEPAD_B) *keys |= CV64_BTN_Z; if (b & XINPUT_GAMEPAD_DPAD_DOWN) *keys |= CV64_BTN_D_C; if (!both) { if (b & XINPUT_GAMEPAD_DPAD_RIGHT) *keys |= CV64_BTN_R_C; if (b & XINPUT_GAMEPAD_DPAD_LEFT) *keys |= CV64_BTN_L_C; } if (b & XINPUT_GAMEPAD_X) *keys |= CV64_BTN_B; }
    else if (w > 1) { static const DWORD D[4] = { XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT }, N[4] = { 8, 4, 2, 1 }; if (b & 15) *keys &= ~(CV64_BTN_U_C | CV64_BTN_D_C | CV64_BTN_L_C | CV64_BTN_R_C); for (int i = 0; i < 4; ++i) if (b & D[i]) *keys |= N[i]; }
    if (w && (dn & XINPUT_GAMEPAD_B)) { InterlockedExchange(&s_menuKey, VK_ESCAPE); InterlockedExchange64(&s_escUntil, (LONG64)GetTickCount64() + 130); } }
/* the pointer's picture (32 bit, with transparency) */
static HCURSOR IaLoadCursor() { wchar_t p[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, (std::string(s_game_dir) + "\\mods\\free_camera\\icones\\cursor.png").c_str(), -1, p, MAX_PATH); HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED); HCURSOR out = NULL;
    IWICImagingFactory* f = nullptr; IWICBitmapDecoder* d = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr; UINT W = 0, H = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f)) && SUCCEEDED(f->CreateDecoderFromFilename(p, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)) && SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) && SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(cv->GetSize(&W, &H)) && W && H && W <= 128 && H <= 128) {
        BITMAPV5HEADER b = {}; b.bV5Size = sizeof b; b.bV5Width = W; b.bV5Height = -(LONG)H; b.bV5Planes = 1; b.bV5BitCount = 32; b.bV5Compression = BI_BITFIELDS; b.bV5RedMask = 0xFF0000; b.bV5GreenMask = 0xFF00; b.bV5BlueMask = 0xFF; b.bV5AlphaMask = 0xFF000000; void* px = nullptr; HBITMAP c = CreateDIBSection(NULL, (BITMAPINFO*)&b, 0, &px, NULL, 0), k = CreateBitmap(W, H, 1, 1, NULL);
        if (c && px && k && SUCCEEDED(cv->CopyPixels(nullptr, W * 4, W * H * 4, (BYTE*)px))) { ICONINFO ii = {}; ii.xHotspot = 1; ii.yHotspot = 1; ii.hbmMask = k; ii.hbmColor = c; out = (HCURSOR)CreateIconIndirect(&ii); } if (c) DeleteObject(c); if (k) DeleteObject(k); }
    if (cv) cv->Release(); if (fr) fr->Release(); if (d) d->Release(); if (f) f->Release(); if (SUCCEEDED(co)) CoUninitialize(); return out; }
static void IaInit() { s_iaT0 = GetTickCount64(); { std::string h = std::string(s_game_dir) + "\\mods\\host.ini"; s_iaForce = GetPrivateProfileIntA("Input", "button_icons", 0, h.c_str()); if (s_iaForce < 0 || s_iaForce > 4) s_iaForce = 0; s_iaMouse = GetPrivateProfileIntA("Input", "menu_mouse", 1, h.c_str()); IaLayout(h.c_str()); } s_iaCur = IaLoadCursor(); HostLog(nullptr, "input: pointer %s, mouse in menus %ld", s_iaCur ? "ok" : "picture missing", s_iaMouse); char e[8]; s_iaPlayT = GetEnvironmentVariableA("CV64_PADPLAY", e, sizeof e) != 0; s_iaTest = GetEnvironmentVariableA("CV64_PADTEST", e, sizeof e) != 0; HMODULE x = GetModuleHandleA("XINPUT1_4.dll"); bool a = false, b = false; if (x) { a = IaPatchPtr((void*)GetProcAddress(x, "XInputGetState"), (void*)&IaXInput) != nullptr; b = IaPatchPtr((void*)GetProcAddress(x, "XInputSetState"), (void*)&IaXVibe) != nullptr; }
    s_iaGaks = (IaGaks)PatchImport("USER32.dll", "GetAsyncKeyState", (void*)&IaKey); HostLog(nullptr, "input: controller %s, vibration %s, keys %s", a ? "ok" : "not found", b ? "ok" : "not found", s_iaGaks ? "ok" : "not found"); if (a) CloseHandle(CreateThread(NULL, 0, IaThread, NULL, 0, NULL)); }
