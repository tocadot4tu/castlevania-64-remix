/* The Nintendo 64 controller of ORIGINAL MODE (included by input_auto.h). The launcher's guide asks for every button once and writes
 * mods\\host.ini [N64]: guid = the controller, then one line per control:
 *   b3 = button 3    h0:1 = hat 0, direction 1    a2:0:32767 = axis 2, at rest 0, pressed 32767 (the stick: all the way)
 * Any USB adapter or N64 style controller works that way. Without a guide, or with another controller, the usual places are used. */
enum { NB_A, NB_B, NB_Z, NB_START, NB_L, NB_R, NB_CU, NB_CD, NB_CL, NB_CR, NB_DU, NB_DD, NB_DL, NB_DR, NB_SX, NB_SY, NB_N };
static const char* const NB_KEY[NB_N] = { "a", "b", "z", "start", "l", "r", "c_up", "c_down", "c_left", "c_right", "d_up", "d_down", "d_left", "d_right", "stick_right", "stick_up" };
static const uint32_t NB_BIT[NB_SX] = { CV64_BTN_A, CV64_BTN_B, CV64_BTN_Z, CV64_BTN_START, CV64_BTN_L, CV64_BTN_R, CV64_BTN_U_C, CV64_BTN_D_C, CV64_BTN_L_C, CV64_BTN_R_C, CV64_BTN_U_DPAD, CV64_BTN_D_DPAD, CV64_BTN_L_DPAD, CV64_BTN_R_DPAD };
struct NbBind { char t; int i, rest, full; }; static NbBind s_nb[NB_N]; static char s_nbGuid[40]; static volatile LONG s_n64Keys; static float s_nbDead = 0.08f, s_nbSens = 1;
struct SdGuid { BYTE d[16]; };
static struct { void* (*Open)(int); void (*Close)(void*); int (*Attached)(void*); BYTE (*Btn)(void*, int); short (*Axis)(void*, int); BYTE (*Hat)(void*, int); SdGuid (*Guid)(int); void (*GuidStr)(SdGuid, char*, int); const char* (*Name)(void*); int (*Rumble)(void*, WORD, WORD, DWORD); } sj;
static void NbInit(HMODULE d) {
    auto g = [&](const char* n) { return (void*)GetProcAddress(d, n); };
    *(void**)&sj.Open = g("SDL_JoystickOpen"); *(void**)&sj.Close = g("SDL_JoystickClose"); *(void**)&sj.Attached = g("SDL_JoystickGetAttached"); *(void**)&sj.Btn = g("SDL_JoystickGetButton"); *(void**)&sj.Axis = g("SDL_JoystickGetAxis"); *(void**)&sj.Hat = g("SDL_JoystickGetHat");
    *(void**)&sj.Guid = g("SDL_JoystickGetDeviceGUID"); *(void**)&sj.GuidStr = g("SDL_JoystickGetGUIDString"); *(void**)&sj.Name = g("SDL_JoystickName"); *(void**)&sj.Rumble = g("SDL_JoystickRumble");
    std::string h = OrHost(); { int z = GetPrivateProfileIntA("N64", "deadzone", 8, h.c_str()), v = GetPrivateProfileIntA("N64", "sensitivity", 100, h.c_str()); s_nbDead = (z < 0 ? 0 : z > 40 ? 40 : z) / 100.0f; s_nbSens = (v < 50 ? 50 : v > 150 ? 150 : v) / 100.0f; } GetPrivateProfileStringA("N64", "guid", "", s_nbGuid, sizeof s_nbGuid, h.c_str()); int n = 0;
    for (int i = 0; i < NB_N; ++i) { char v[40]; GetPrivateProfileStringA("N64", NB_KEY[i], "", v, sizeof v, h.c_str()); NbBind b = {}; if (sscanf(v, "%c%d:%d:%d", &b.t, &b.i, &b.rest, &b.full) >= 2 && (b.t == 'b' || (b.t == 'h' && b.rest) || (b.t == 'a' && b.rest != b.full))) { s_nb[i] = b; ++n; } }
    if (!sj.Open || !sj.Close || !sj.Attached || !sj.Btn || !sj.Axis || !sj.Hat || !sj.Guid || !sj.GuidStr) s_nbGuid[0] = 0;
    HostLog(nullptr, "N64 controller: %s, %d controls set, dead zone %.2f, sensitivity %.2f", s_nbGuid[0] ? s_nbGuid : "no guide done", n, s_nbDead, s_nbSens); }
static void* NbFind(int n) { if (!s_nbGuid[0]) return nullptr; for (int i = 0; i < n; ++i) { char g[40] = ""; sj.GuidStr(sj.Guid(i), g, sizeof g); if (!_stricmp(g, s_nbGuid)) if (void* j = sj.Open(i)) return j; }
    static int was = -1; if (n != was) { was = n; for (int i = 0; i < n; ++i) { char g[40] = ""; sj.GuidStr(sj.Guid(i), g, sizeof g); HostLog(nullptr, "N64 controller: another one is here, %s", g); } } return nullptr; }
static float NbVal(void* j, const NbBind& b) { return b.t == 'b' ? (sj.Btn(j, b.i) ? 1.0f : 0.0f) : b.t == 'h' ? ((sj.Hat(j, b.i) & b.rest) ? 1.0f : 0.0f) : b.t == 'a' ? (sj.Axis(j, b.i) - b.rest) / (float)(b.full - b.rest) : 0.0f; }
static uint32_t NbStick(float x, float y) {   /* the N64's stick goes to about 80 each way */
    float m = sqrtf(x * x + y * y); if (m <= s_nbDead || m <= 0) return 0; { float k = (m - s_nbDead) / (1 - s_nbDead) * s_nbSens / m; x *= k; y *= k; } auto c = [](float v) { int i = (int)lrintf(v * 80); return i > 80 ? 80 : i < -80 ? -80 : i; }; return (uint32_t)(uint8_t)(int8_t)c(x) << 16 | (uint32_t)(uint8_t)(int8_t)c(y) << 24; }
static uint32_t NbRaw(void* j) { uint32_t k = 0; for (int i = 0; i < NB_SX; ++i) if (s_nb[i].t && NbVal(j, s_nb[i]) > 0.5f) k |= NB_BIT[i]; return k | NbStick(NbVal(j, s_nb[NB_SX]), NbVal(j, s_nb[NB_SY])); }
/* any other controller: the N64's buttons on the nearest places */
static uint32_t NbPad(const IaPad& p) {
    static const struct { WORD x; uint32_t n; } M[] = { { XINPUT_GAMEPAD_A, CV64_BTN_A }, { XINPUT_GAMEPAD_X, CV64_BTN_B }, { XINPUT_GAMEPAD_B, CV64_BTN_D_C }, { XINPUT_GAMEPAD_Y, CV64_BTN_L_C }, { XINPUT_GAMEPAD_START, CV64_BTN_START }, { XINPUT_GAMEPAD_LEFT_SHOULDER, CV64_BTN_L }, { XINPUT_GAMEPAD_RIGHT_SHOULDER, CV64_BTN_R },
        { XINPUT_GAMEPAD_DPAD_UP, CV64_BTN_U_DPAD }, { XINPUT_GAMEPAD_DPAD_DOWN, CV64_BTN_D_DPAD }, { XINPUT_GAMEPAD_DPAD_LEFT, CV64_BTN_L_DPAD }, { XINPUT_GAMEPAD_DPAD_RIGHT, CV64_BTN_R_DPAD } };
    uint32_t k = 0; for (auto& m : M) if (p.btn & m.x) k |= m.n; if (p.lt > 90) k |= CV64_BTN_Z; if (p.rt > 90) k |= CV64_BTN_R;
    if (p.rx > 16000) k |= CV64_BTN_R_C; if (p.rx < -16000) k |= CV64_BTN_L_C; if (p.ry > 16000) k |= CV64_BTN_U_C; if (p.ry < -16000) k |= CV64_BTN_D_C; return k | NbStick(p.lx / 32767.0f, p.ly / 32767.0f); }
static void NbKeys(uint32_t* keys) { if (!IaFocus()) return; uint32_t k = (uint32_t)s_n64Keys; *keys |= k & 0xFFFF; if (k >> 16) *keys = (*keys & 0xFFFF) | (k & 0xFFFF0000u); }
