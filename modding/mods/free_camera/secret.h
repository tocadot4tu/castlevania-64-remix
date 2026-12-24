/* Secret boss (included by free_camera.cpp).
 * Kill 50 skeletons, go back to where the game begins and type the password. A recording echoes from afar, then a
 * guard jumps out from behind the scenery. The game runs him as one of its own skeletons (walking, hitting, being hit,
 * dying): only the pieces drawn on each bone, his size, life and the leaps are ours. Pieces: obrigueido.dat. */
static const uint32_t SEC_BASE = 0x80700000u, SEC_CFG = 0x80718000u, SEC_REQ = 0x80600630u;
static struct { int on, goal, life; float size, jumpAt; char dir[MAX_PATH], ini[MAX_PATH]; } sc;
static struct { int phase, kills, typed; ULONGLONG t0, key, leapT, nextLeap, gone; uint32_t obj, actor, root, tab[17]; float from[3], to[3], pos[17][3]; int hp; bool leap, landed, loaded, away, throwIt; LARGE_INTEGER q; } sec;
static struct { bool on, gone; float t0, next; } sth;
static struct { bool on; float t0, len, face; bool placed; float p[3]; } sdn;
static struct { bool spent;  bool on; float p[3], v[3], t0, last; } stp;     /* the cartridge in the air */
/* a spot the player can see: this far beyond him, seen from the camera, a little to one side */
static void SecSpot(uint8_t* ram, const float* p, float far_, float side, float* o) { float dx = p[0] - cv64_rdf(ram, ADDR_HOOK_EYE), dz = p[2] - cv64_rdf(ram, ADDR_HOOK_EYE + 8), l = hypotf(dx, dz); if (l < 1) { dx = 0; dz = -1; l = 1; } dx /= l; dz /= l; o[0] = p[0] + dx * far_ - dz * side; o[2] = p[2] + dz * far_ + dx * side; }
static std::vector<uint8_t> s_secDat;
static uint32_t SecBe(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void SecSound(const char* f) {
    typedef BOOL (WINAPI *Fn)(LPCSTR, HMODULE, DWORD); static Fn ps = (Fn)GetProcAddress(LoadLibraryA("winmm.dll"), "PlaySoundA"); if (!ps) return;
    if (!f) { ps(nullptr, nullptr, 0); return; } char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\%s", sc.dir, f); ps(p, nullptr, 0x00020000 | 0x0001 | 0x0002);
}
/* the music and the cartridge's crack have channels of their own: nothing else cuts them. The crack's device is opened
 * together with the music, since opening one in the middle of the fight would cost a frame */
struct SecHdr { char* data; DWORD len, rec; DWORD_PTR user; DWORD flags, loops; SecHdr* next; DWORD_PTR res; };
struct SecChan { const char* file; void* dev; SecHdr h; std::vector<char> pcm; };
static SecChan s_chMusic = { "obrigueido.wav" }, s_chCrack = { "obrigueido_fita.wav" };
enum { CH_CLOSE, CH_OPEN, CH_PLAY, CH_LOOP };
static void SecChanDo(SecChan& c, int what) {
    typedef UINT (WINAPI *HO)(void**, UINT, const void*, DWORD_PTR, DWORD_PTR, DWORD); typedef UINT (WINAPI *H3)(void*, void*, UINT); typedef UINT (WINAPI *H1)(void*);
    static HMODULE wm = LoadLibraryA("winmm.dll"); static HO fo = (HO)GetProcAddress(wm, "waveOutOpen"); static H3 fp = (H3)GetProcAddress(wm, "waveOutPrepareHeader"), fu = (H3)GetProcAddress(wm, "waveOutUnprepareHeader"), fw = (H3)GetProcAddress(wm, "waveOutWrite");
    static H1 fr = (H1)GetProcAddress(wm, "waveOutReset"), fc = (H1)GetProcAddress(wm, "waveOutClose"); if (!fo || !fp || !fu || !fw || !fr || !fc) return;
    if (what == CH_CLOSE) { if (c.dev) { fr(c.dev); fu(c.dev, &c.h, sizeof c.h); fc(c.dev); c.dev = nullptr; } return; }
    if (!c.dev) {
        if (c.pcm.empty()) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\%s", sc.dir, c.file); FILE* f = fopen(p, "rb"); if (!f) return; fseek(f, 0, SEEK_END); long n = ftell(f) - 44; fseek(f, 44, SEEK_SET); if (n > 0) { c.pcm.resize(n & ~3); if (fread(c.pcm.data(), 1, c.pcm.size(), f) != c.pcm.size()) c.pcm.clear(); } fclose(f); if (c.pcm.empty()) return; }
#pragma pack(push, 1)
        struct { WORD tag, ch; DWORD rate, bps; WORD al, bits, cb; } fm = { 1, 2, 44100, 176400, 4, 16, 0 };
#pragma pack(pop)
        if (fo(&c.dev, 0xFFFFFFFFu, &fm, 0, 0, 0)) { c.dev = nullptr; api->Log("free_camera", "secret: no sound device"); return; }
        c.h = {}; c.h.data = c.pcm.data(); c.h.len = (DWORD)c.pcm.size(); fp(c.dev, &c.h, sizeof c.h); }
    if (what == CH_OPEN) return; fr(c.dev); if (what == CH_LOOP) { c.h.flags |= 0x4 | 0x8; c.h.loops = 0xFFFFFFFFu; } fw(c.dev, &c.h, sizeof c.h);
}
static void SecMusic(bool on) { SecChanDo(s_chMusic, on ? CH_LOOP : CH_CLOSE); SecChanDo(s_chCrack, on ? CH_OPEN : CH_CLOSE); }
static void SecInit(const char* dir, const char* ini) {
    snprintf(sc.dir, sizeof sc.dir, "%s", dir); snprintf(sc.ini, sizeof sc.ini, "%s\\segredo.ini", dir);
    sc.on = GetPrivateProfileIntA("Secret", "enabled", 1, ini); sc.goal = GetPrivateProfileIntA("Secret", "skeletons", 50, ini); sc.life = GetPrivateProfileIntA("Secret", "boss_life", 400, ini); sc.size = GetPrivateProfileIntA("Secret", "boss_size", 135, ini) / 1000.0f; sc.jumpAt = 15.5f;
    sec.kills = GetPrivateProfileIntA("Segredo", "caveiras", 0, sc.ini);
    { char e[16]; if (GetEnvironmentVariableA("CV64_SECKILLS", e, sizeof e)) sec.kills = atoi(e); if (GetEnvironmentVariableA("CV64_SECJUMP", e, sizeof e)) sc.jumpAt = (float)atof(e); if (GetEnvironmentVariableA("CV64_SECLIFE", e, sizeof e)) sc.life = atoi(e); }   /* for tests */
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\obrigueido.dat", dir); FILE* f = fopen(p, "rb"); if (f) { fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 300 && n < 0x17F00) { s_secDat.resize(n); if (fread(s_secDat.data(), 1, n, f) != (size_t)n) s_secDat.clear(); } fclose(f); }
    if (s_secDat.size() < 300 || memcmp(s_secDat.data(), "OBRG", 4) || SecBe(&s_secDat[4]) != 17 || SecBe(&s_secDat[8]) + 12 + 17 * 16 != s_secDat.size()) { sc.on = 0; api->Log("free_camera", "secret: off (no pieces)"); }
}
static void SecKill(uint8_t* ram, uint32_t o) {
    if (!sc.on || (cv64_rd16(ram, o) & 0x7FF) != 0xA8 || o == sec.obj) return; ++sec.kills; char b[12]; snprintf(b, sizeof b, "%d", sec.kills); WritePrivateProfileStringA("Segredo", "caveiras", b, sc.ini); api->Log("free_camera", "secret: skeleton %d of %d", sec.kills, sc.goal);
}
static void SecLoad(uint8_t* ram) {
    const uint8_t* h = &s_secDat[12]; const uint8_t* b = h + 17 * 16; uint32_t n = SecBe(&s_secDat[8]);
    for (uint32_t i = 0; i < 17; ++i) { sec.tab[i] = SecBe(h + i * 16) & 0x00FFFFFFu; for (int k = 0; k < 3; ++k) { uint32_t v = SecBe(h + i * 16 + 4 + k * 4); memcpy(&sec.pos[i][k], &v, 4); } }
    for (uint32_t i = 0; i + 4 <= n; i += 4) cv64_wr32(ram, SEC_BASE + i, SecBe(b + i)); sec.loaded = true;
}
static void SecBones(uint8_t* ram, uint32_t m, uint32_t* out, int& n, int d) { while (cv64_addr_ok(m, 0x64) && n < 17 && d < 12) { out[n++] = m; SecBones(ram, cv64_rd32(ram, m + 0x0C), out, n, d + 1); m = cv64_rd32(ram, m + 0x08); } }
static void SecBar(uint8_t* ram, bool on) {
    for (uint32_t i = 0, o = 0x80342060u; i < 384; ++i, o += 0x74) if ((cv64_rd16(ram, o) & 0x7FF) == 0x129) { uint32_t h = cv64_rd32(ram, o + 0x70); if (!cv64_addr_ok(h, 0x40)) return;
        if (on) { cv64_wr32(ram, h + 0x18, sec.actor + 8); cv64_wr16(ram, h + 0x1C, (uint16_t)sc.life); cv64_wr16(ram, h + 0x1E, (uint16_t)sc.life); cv64_wr8(ram, h, cv64_rd8(ram, h) | 4); cv64_wr8(ram, o + 0x6D, 1); }
        else if (cv64_rd32(ram, h + 0x18) == sec.actor + 8) { cv64_wr32(ram, h + 0x18, 0); cv64_wr8(ram, h, cv64_rd8(ram, h) & ~4); } return; }
}
static void SecEnd(uint8_t* ram, const char* why) { if (sec.phase >= 3) { SecBar(ram, false); if (cv64_rd16(ram, 0x80389E78u) == 0xA8) cv64_wr16(ram, 0x80389E78u, 0); } SecMusic(false); api->Log("free_camera", "secret: over (%s)", why); if (sdn.on || sth.on) cv64_wr32(ram, ADDR_POSE, 0); sdn.on = stp.on = sth.on = false; cv64_wr32(ram, SEC_REQ, 0); sec.phase = 0; sec.obj = sec.root = sec.actor = 0; sec.typed = 0; }
static float SecNow() { LARGE_INTEGER n, f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f); return (float)(n.QuadPart - sec.q.QuadPart) / f.QuadPart; }
/* a jump: from[] to to[] in T seconds; true when he lands */
static bool SecArc(uint8_t* ram, float t, float T, float high) {
    float u = t / T; bool end = u >= 1; if (end) u = 1; float p[3]; for (int k = 0; k < 3; ++k) p[k] = sec.from[k] + (sec.to[k] - sec.from[k]) * u; p[1] += high * 4 * u * (1 - u); for (int k = 0; k < 3; ++k) cv64_wrf(ram, sec.root + 0x40 + k * 4, p[k]); return end;
}
static void SecDress(uint8_t* ram) {   /* also after he is beaten: the giant head flying at the camera is a bug the author chose to keep */
    uint32_t b[17]; int n = 0; SecBones(ram, cv64_rd32(ram, sec.root + 0x0C), b, n, 0); if (n != 17) return;
    for (int i = 0; i < 17; ++i) { cv64_wr32(ram, b[i] + 0x34, i == 3 ? (stp.on ? (SEC_CFG + 0x40) & 0xFFFFFF : sec.tab[3]) : i == 10 && stp.on ? sec.tab[3] : sec.tab[i]); if (i && i != 3) for (int k = 0; k < 3; ++k) cv64_wrf(ram, b[i] + 0x40 + k * 4, sec.pos[i][k]); cv64_wrf(ram, b[i] + 0x58, 1); cv64_wrf(ram, b[i] + 0x5C, 1); cv64_wrf(ram, b[i] + 0x60, 1); }
    for (int k = 0; k < 3; ++k) cv64_wrf(ram, sec.root + 0x58 + k * 4, sc.size);
}
/* ---- the little dance: hips roll one way, chest and legs the other ---- */
struct SecM { float m[3][3]; };
static SecM SecMul(const SecM& a, const SecM& b) { SecM r; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j]; return r; }
static SecM SecRot(float x, float y, float z) { float cx = cosf(x), sx = sinf(x), cy = cosf(y), sy = sinf(y), cz = cosf(z), sz = sinf(z); return { { { cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx }, { sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx }, { -sy, cy * sx, cy * cx } } }; }
static void SecHold(uint8_t* ram, bool on) { if (cv64_rd16(ram, sec.obj) && cv64_rd32(ram, sec.obj + 0x70) == SEC_CFG) { uint16_t f = cv64_rd16(ram, sec.obj + 2); cv64_wr16(ram, sec.obj + 2, (uint16_t)(on ? f | 0x4000 : f & ~0x4000)); } }
static SecM SecT(const SecM& a) { SecM r; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = a.m[j][i]; return r; }
static SecM SecCols(const float* x, const float* y, const float* z) { SecM r; for (int i = 0; i < 3; ++i) { r.m[i][0] = x[i]; r.m[i][1] = y[i]; r.m[i][2] = z[i]; } return r; }
/* an arm bone that points along u and whose elbow folds towards f */
static SecM SecArm(float ux, float uy, float uz, float fx, float fy, float fz, float& bend) {
    float u[3] = { ux, uy, uz }, f[3] = { fx, fy, fz }, l = sqrtf(ux * ux + uy * uy + uz * uz), g = sqrtf(fx * fx + fy * fy + fz * fz); for (int k = 0; k < 3; ++k) { u[k] /= l; f[k] /= g; } float d = u[0] * f[0] + u[1] * f[1] + u[2] * f[2]; bend = -acosf(max(-1.0f, min(1.0f, d)));
    float y[3]; for (int k = 0; k < 3; ++k) y[k] = d * u[k] - f[k]; l = sqrtf(y[0] * y[0] + y[1] * y[1] + y[2] * y[2]); for (int k = 0; k < 3; ++k) y[k] /= l; float z[3] = { u[1] * y[2] - u[2] * y[1], u[2] * y[0] - u[0] * y[2], u[0] * y[1] - u[1] * y[0] }; return SecCols(u, y, z);
}
struct SecV { float x, y, z; };
static SecV SecAt(const SecV& o, const SecM& m, float x, float y, float z) { return { o.x + m.m[0][0] * x + m.m[0][1] * y + m.m[0][2] * z, o.y + m.m[1][0] * x + m.m[1][1] * y + m.m[1][2] * z, o.z + m.m[2][0] * x + m.m[2][1] * y + m.m[2][2] * z }; }
/* upper arm from s so that the wrist gets to t, elbow out to the side */
static SecM SecReach(const SecV& s, const SecV& t, float l1, float l2, float out, float& bend) {
    float d[3] = { t.x - s.x, t.y - s.y, t.z - s.z }, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), r = min(l, (l1 + l2) * 0.985f); for (float& v : d) v /= l;
    float c = (l1 * l1 + r * r - l2 * l2) / (2 * l1 * r), q = sqrtf(max(0.0f, 1 - c * c)), p[3] = { out, 0.15f, -0.45f }, k = p[0] * d[0] + p[1] * d[1] + p[2] * d[2], g = 0; for (int i = 0; i < 3; ++i) { p[i] -= k * d[i]; g += p[i] * p[i]; } g = sqrtf(g);
    float u[3], f[3]; for (int i = 0; i < 3; ++i) { u[i] = d[i] * c + p[i] / g * q; f[i] = (d[i] * r - u[i] * l1) / l2; } return SecArm(u[0], u[1], u[2], f[0], f[1], f[2], bend);
}
static void SecDance(uint8_t* ram, float t, float len, const float* pl) {   /* his back to the player, turned a little */
    if (sp.on) return; for (int k = 0; k < 3; ++k) sdn.p[k] = cv64_rdf(ram, sec.root + 0x40 + k * 4); sdn.face = atan2f(pl[0] - sdn.p[0], pl[2] - sdn.p[2]) + 3.14159265f + 0.75f; sdn.on = true; sdn.t0 = t; sdn.len = len;
}
static void SecDancePose(uint8_t* ram, float t) {   /* hands on the knees, feet planted, hips to the beat. His own frame: x = his left, y = up, z = where he looks */
    uint32_t b[17]; int n = 0; SecBones(ram, cv64_rd32(ram, sec.root + 0x0C), b, n, 0); t -= sdn.t0; if (n != 17 || sp.on || t > sdn.len) { sdn.on = false; return; }
    float w = max(0.0f, min(1.0f, min(t / 0.2f, (sdn.len - t) / 0.15f))), s = sinf(t * 8.8f) * w, c = sinf(t * 17.6f) * w; uint32_t a = ADDR_POSE + 4; int cnt = 0; const float K = 3.14159265f / 32768;
    static const SecM P0 = { { { 0, 0, 1 }, { -1, 0, 0 }, { 0, -1, 0 } } }, T0 = { { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } } }, F0 = { { { 0, 0, 1 }, { 0, -1, 0 }, { 1, 0, 0 } } };
    float th = 1.00f + 0.05f * c, sh = 0.58f + 0.03f * c, bl, br; SecM A[17], I = SecRot(0, 0, 0); for (auto& m : A) m = I; const SecV O = { 0, 0, 0 };
    SecM pel = SecMul(SecRot(0.62f + 0.42f * c, 0.22f * s, 0.46f * s), P0), tor = SecMul(SecRot(0.92f, 0, -0.06f * s), T0);
    SecM ll = SecMul(SecRot(-(th - 0.13f * s), 0, 0.42f + 0.17f * s), P0), lr = SecMul(SecRot(-(th + 0.13f * s), 0, -0.42f + 0.17f * s), P0), sl = SecMul(SecRot(sh, 0, 0.10f), P0), sr = SecMul(SecRot(sh, 0, -0.10f), P0);
    SecV kl = SecAt(SecAt(O, pel, 9.6f, 0, 9.4f), ll, 40.3f, 0, 0), kr = SecAt(SecAt(O, pel, 9.8f, 0, -8.7f), lr, 41.5f, 0, 0), al = SecAt(kl, sl, 46, 0, 0), ar = SecAt(kr, sr, 44.7f, 0, 0), ch = SecAt(O, pel, -4, 0, 0);
    SecV hl = { kl.x + 2, kl.y + 9, kl.z - 3 }, hr = { kr.x - 2, kr.y + 9, kr.z - 3 }; SecM ul = SecReach(SecAt(ch, tor, 26.9f, 0, 19.6f), hl, 20.1f, 23.2f, 1, bl), ur = SecReach(SecAt(ch, tor, 27.4f, 0, -18.6f), hr, 20.6f, 24.4f, -1, br);
    float ry = (int16_t)cv64_rd16(ram, sec.root + 0x4E) * K; A[0] = SecMul(SecRot(0, sdn.face - ry, 0), pel);   /* the game keeps turning him to the player: undone at the hips */
    A[1] = SecMul(SecT(pel), tor); A[2] = SecMul(SecT(tor), SecMul(SecRot(0, 1.45f, 0), SecMul(SecRot(0, 0, 0.14f * s), F0))); A[4] = SecMul(SecT(tor), ul); A[5] = SecRot(0, 0, bl); A[7] = SecMul(SecT(tor), ur); A[8] = SecRot(0, 0, br);
    A[11] = SecMul(SecT(pel), ll); A[12] = SecMul(SecT(ll), sl); A[13] = SecMul(SecT(sl), SecMul(SecRot(0, 0.4f, 0), F0)); A[14] = SecMul(SecT(pel), lr); A[15] = SecMul(SecT(lr), sr); A[16] = SecMul(SecT(sr), SecMul(SecRot(0, -0.4f, 0), F0));
    auto put = [&](uint32_t at, int v) { cv64_wr32(ram, a, at); cv64_wr32(ram, a + 4, (uint32_t)(uint16_t)(int16_t)v << 16); a += 8; ++cnt; };
    for (int i = 0; i < 17; ++i) { const SecM& m = A[i]; float r[3] = { atan2f(m.m[2][1], m.m[2][2]), asinf(max(-1.0f, min(1.0f, -m.m[2][0]))), atan2f(m.m[1][0], m.m[0][0]) }; for (int k = 0; k < 3; ++k) put(b[i] + 0x4C + k * 2, (int)lroundf(r[k] / K)); }
    float ox = (-(al.x + ar.x) / 2) * sc.size, oz = (-(al.z + ar.z) / 2) * sc.size, lift = (9.4f - min(al.y, ar.y) - cv64_rdf(ram, b[0] + 0x44)) * sc.size, cf = cosf(sdn.face), sf = sinf(sdn.face);   /* the feet stay, the hips move */
    cv64_wrf(ram, sec.root + 0x40, sdn.p[0] + cf * ox + sf * oz); cv64_wrf(ram, sec.root + 0x44, sdn.p[1] + lift); cv64_wrf(ram, sec.root + 0x48, sdn.p[2] - sf * ox + cf * oz);
    cv64_wr32(ram, ADDR_POSE, (uint32_t)cnt); sdn.placed = true; SecHold(ram, true);
}
/* ---- the cartridge: drawn by an empty bone of his, with a place of its own in the world ---- */
static void SecThrow(uint8_t* ram, float t, const float* pl) {
    float a = (int16_t)cv64_rd16(ram, sec.root + 0x4E) * 3.14159265f / 32768; (void)a; stp.p[0] = cv64_rdf(ram, sec.root + 0x40); stp.p[1] = cv64_rdf(ram, sec.root + 0x44) + 15; stp.p[2] = cv64_rdf(ram, sec.root + 0x48);
    float d[3] = { pl[0] - stp.p[0], pl[1] + 9 - stp.p[1], pl[2] - stp.p[2] }, l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); if (l < 1) return; for (int k = 0; k < 3; ++k) stp.v[k] = d[k] / l * 135; stp.on = true; stp.spent = false; stp.t0 = stp.last = t; if (rand() % 4 == 0) SecSound("obrigueido_golpe.wav"); static int lg; if (lg++ < 60) api->Log("free_camera", "secret: cartridge thrown from %.0f away", l);
}
/* the hit is handed to the player's own collision record, as a blow of the boss: the game takes the life, makes him
 * cry out and reel, and ignores it while he cannot be hurt */
static bool SecDown(uint8_t* ram) { uint32_t pd = cv64_rd32(ram, 0x800D7AF8u); return cv64_addr_ok(pd, 0x60) && (cv64_rd32(ram, pd + 4) & 0xC0000); }   /* reeling or on the floor */
static void SecStrike(uint8_t* ram, const float* pl) {
    const uint32_t P = 0x800D8248u; uint32_t pd = cv64_rd32(ram, 0x800D7AF8u), col = cv64_rd32(ram, P + 0x60), own = cv64_rd32(ram, sec.actor + 0x60); int hp = (int16_t)cv64_rd16(ram, 0x80389C3Eu);
    auto entry = [](uint32_t a) { return a >= 0x800D8248u && a < 0x800D8248u + 128 * 0x9C; };
    if (hp <= 0 || !cv64_addr_ok(pd, 0x60) || (cv64_rd32(ram, pd + 4) & 0xC0000) || !(cv64_rd16(ram, P) & 0x2000) || !entry(col) || !entry(own)) return;
    float l = hypotf(stp.v[0], stp.v[2]); if (l < 1) l = 1; float v[8] = { pl[0], stp.p[1], pl[2], stp.v[0] / l * 3, 0.3f, stp.v[2] / l * 3, 3.0f, 0.8f };
    cv64_wr32(ram, P + 0x1C, own); cv64_wr32(ram, P + 0x20, col); for (int k = 0; k < 8; ++k) cv64_wrf(ram, P + 0x24 + k * 4, v[k]);
    cv64_wr16(ram, P + 0x44, 1); cv64_wr16(ram, P + 0x48, 2); cv64_wr16(ram, P + 0x4A, (uint16_t)max(0, min(6, hp - 1)));
    for (uint32_t c = cv64_rd32(ram, P + 0x64), k = 0; k < 8 && c != P && entry(c) && !(cv64_rd16(ram, c) & 0x2000); ++k) { cv64_wr32(ram, c + 0x6C, own); for (int j = 0; j < 8; ++j) cv64_wrf(ram, c + 0x70 + j * 4, v[j]); uint32_t nx = cv64_rd32(ram, c + 0x34); if (nx == c) break; c = nx; }
    cv64_wr32(ram, P + 0x4C, 1);
}
static void SecTape(uint8_t* ram, float t, const float* pl, bool play) {
    float dt = min(0.1f, t - stp.last); stp.last = t; for (int k = 0; k < 3; ++k) stp.p[k] += stp.v[k] * dt; float age = t - stp.t0;
    if (age > 2.2f) { stp.on = false; return; }
    if (stp.spent) { stp.v[1] -= 150 * dt; if (stp.p[1] < pl[1] - 1 || age > 0.8f) { stp.on = false; return; } }   /* bounced off him */
    else if (play && !sp.on && !SecDown(ram) && hypotf(stp.p[0] - pl[0], stp.p[2] - pl[2]) < 5 && stp.p[1] > pl[1] - 2 && stp.p[1] < pl[1] + 20) { SecStrike(ram, pl); SecChanDo(s_chCrack, CH_PLAY); s_camKick = GetTickCount64();
        static int lg; if (lg++ < 60) api->Log("free_camera", "secret: cartridge hit (life %d)", (int16_t)cv64_rd16(ram, 0x80389C3Eu)); stp.spent = true; stp.t0 = t; age = 0; stp.v[0] *= -0.22f; stp.v[2] *= -0.22f; stp.v[1] = 48; }
    float yaw = atan2f(stp.v[0], stp.v[2]), sp_ = age * 13, z = sc.size * 1.25f; SecM m = SecMul(SecRot(0, yaw, 0), SecMul(SecRot(sp_, 0, 0), SecRot(1.5708f, 0, 0)));   /* tumbling forward, label towards you */
    int32_t f[16] = {}; for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) f[r * 4 + c] = (int32_t)lroundf(m.m[c][r] * z * 65536); } float mid[3]; for (int c = 0; c < 3; ++c) mid[c] = m.m[c][0] * 16 * z; for (int c = 0; c < 3; ++c) f[12 + c] = (int32_t)lroundf((stp.p[c] - mid[c]) * 65536); f[15] = 65536;
    uint32_t M = SEC_CFG + 0x80, L = SEC_CFG + 0x40; for (int i = 0; i < 16; i += 2) { cv64_wr32(ram, M + i * 2, ((uint32_t)f[i] & 0xFFFF0000u) | ((uint32_t)f[i + 1] >> 16)); cv64_wr32(ram, M + 0x20 + i * 2, ((uint32_t)f[i] << 16) | ((uint32_t)f[i + 1] & 0xFFFF)); }
    const uint32_t D[8] = { 0xDA380002u, M & 0xFFFFFF, 0xDE000000u, sec.tab[10], 0xD8380002u, 0x40, 0xDF000000u, 0 }; for (int i = 0; i < 8; ++i) cv64_wr32(ram, L + i * 4, D[i]);
}
/* the throw: only his right arm is ours (up and back, then forward), so he keeps walking and can be hit meanwhile */
static void SecSwing(uint8_t* ram, float t, const float* pl) {
    uint32_t b[17]; int n = 0; SecBones(ram, cv64_rd32(ram, sec.root + 0x0C), b, n, 0); float a = t - sth.t0; if (n != 17 || sp.on || a > 0.62f) { sth.on = false; return; }
    static const float U[4][3] = { { -0.50f, -0.85f, 0.10f }, { -0.60f, 0.62f, -0.45f }, { -0.30f, 0.05f, 0.95f }, { -0.45f, -0.80f, 0.35f } }, F[4][3] = { { -0.20f, -0.80f, 0.50f }, { -0.05f, 0.80f, -0.60f }, { 0.05f, -0.15f, 0.98f }, { -0.15f, -0.75f, 0.60f } }, T[4] = { 0, 0.24f, 0.36f, 0.62f };
    int k = a < T[1] ? 0 : a < T[2] ? 1 : 2; float w = (a - T[k]) / (T[k + 1] - T[k]), u[3], f[3], bend; w = w * w * (3 - 2 * w); for (int i = 0; i < 3; ++i) { u[i] = U[k][i] + (U[k + 1][i] - U[k][i]) * w; f[i] = F[k][i] + (F[k + 1][i] - F[k][i]) * w; }
    static const SecM T0 = { { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } } }; SecM up = SecMul(SecT(T0), SecArm(u[0], u[1], u[2], f[0], f[1], f[2], bend)); float r[3] = { atan2f(up.m[2][1], up.m[2][2]), asinf(max(-1.0f, min(1.0f, -up.m[2][0]))), atan2f(up.m[1][0], up.m[0][0]) }; const float K = 3.14159265f / 32768;
    for (int i = 0; i < 9; ++i) { float v = i < 3 ? r[i] : i == 5 ? bend : 0; cv64_wr32(ram, ADDR_POSE + 4 + i * 8, b[7 + i / 3] + 0x4C + i % 3 * 2); cv64_wr32(ram, ADDR_POSE + 8 + i * 8, (uint32_t)(uint16_t)(int16_t)lroundf(v / K) << 16); } cv64_wr32(ram, ADDR_POSE, 9);
    if (!sth.gone && a > 0.33f) { sth.gone = true; SecThrow(ram, t, pl); }
}
static void SecretUpdate(uint8_t* ram, uint32_t* keys) {
    if (sth.on) cv64_wr32(ram, ADDR_POSE, 0);
    if (sdn.on) { cv64_wr32(ram, ADDR_POSE, 0); SecHold(ram, false); }   /* written again below only while he is really there */
    if (!sc.on) return; float p[3], v[3]; bool play = s_meterShow && LgPlayer(ram, p, v); ULONGLONG now = GetTickCount64();
    if (sec.phase) { if (play) sec.gone = now; else if (now - sec.gone > 4000) { SecEnd(ram, "left the game"); return; } if (cv64_rd16(ram, 0x80389EEEu)) return; }
    if (!sec.phase) {
        if (!play || sec.kills < sc.goal || cv64_rd16(ram, 0x80389C90u) != 0 || hypotf(p[0] - 1661, p[2] - 2503) > 330 || fabsf(p[1]) > 40 || !GameHasFocus()) { sec.typed = 0; return; }
        static const char W[] = "MUITOOBRIGUEIDO"; static bool was[26]; for (int i = 0; i < 26; ++i) { bool dn = (GetAsyncKeyState('A' + i) & 0x8000) != 0, hit = dn && !was[i]; was[i] = dn; if (!hit) continue; char c = (char)('A' + i);
            if (now - sec.key > 3000) sec.typed = 0; sec.key = now; if (c == W[sec.typed]) ++sec.typed; else sec.typed = c == W[0]; }
        if (sec.typed >= 3 && now - sec.key < 1500) *keys = 0;                                  /* the letters are words now, not steps */
        if (W[sec.typed]) return; sec.typed = 0; bool clean = true; for (uint32_t a = SEC_BASE; a < SEC_CFG + 0x20 && !sec.loaded; a += 4) if (cv64_rd32(ram, a)) { clean = false; break; } if (!clean) { api->Log("free_camera", "secret: memory in use"); return; }
        sec.phase = 1; sec.gone = now; QueryPerformanceCounter(&sec.q); SecMusic(true); api->Log("free_camera", "secret: password"); return; }
    float t = SecNow();
    if (sec.phase == 1) { if (t < sc.jumpAt - 0.25f || !play) return; SecLoad(ram);
        float e[3]; for (int k = 0; k < 3; ++k) e[k] = cv64_rdf(ram, ADDR_HOOK_EYE + k * 4); float dx = p[0] - e[0], dz = p[2] - e[2], l = hypotf(dx, dz); if (l < 1) { dx = 0; dz = -1; l = 1; } dx /= l; dz /= l;
        for (int k = 0; k < 3; ++k) sec.to[k] = p[k]; SecSpot(ram, p, 44, 17, sec.to); sec.from[0] = p[0] + dx * 190; sec.from[1] = p[1] - 26; sec.from[2] = p[2] + dz * 190;
        cv64_wr32(ram, SEC_CFG, (uint32_t)(uint16_t)(int16_t)sec.to[0] << 16 | (uint16_t)(int16_t)sec.to[1]); cv64_wr32(ram, SEC_CFG + 4, (uint32_t)(uint16_t)(int16_t)sec.to[2] << 16 | 0x20A8u); cv64_wr32(ram, SEC_CFG + 8, 0x00010000u); cv64_wr32(ram, SEC_CFG + 12, 4);
        cv64_wr32(ram, SEC_REQ + 4, SEC_CFG); cv64_wr32(ram, SEC_REQ + 8, 0); cv64_wr32(ram, SEC_REQ, 1); sec.phase = 2; return; }
    if (sec.phase == 2) { if (!sec.obj) sec.obj = cv64_rd32(ram, SEC_REQ + 8); if (!sec.obj) { if (t > sc.jumpAt + 4) SecEnd(ram, "could not be created"); return; }
        uint32_t r = cv64_rd32(ram, sec.obj + 0x24), d = cv64_rd32(ram, sec.obj + 0x28), a = cv64_addr_ok(d, 12) ? cv64_rd32(ram, d + 8) : 0; if (!cv64_addr_ok(r, 0x64) || a < 0x800D8248u || a >= 0x800D8248u + 128 * 0x9C || !(cv64_rd16(ram, a) & 0x2000)) { if (t > sc.jumpAt + 6) SecEnd(ram, "never woke up"); return; }
        sec.root = r; sec.actor = a; sec.hp = sc.life; cv64_wr16(ram, a + 8, (uint16_t)sc.life); QueryPerformanceCounter(&sec.q); sec.landed = false; sec.leap = sec.away = sec.throwIt = false; sec.nextLeap = 0; sec.phase = 3; api->Log("free_camera", "secret: he is here (object %08X, actor %08X)", sec.obj, a); t = 0; }
    if (sec.phase == 3) {
        bool alive = (cv64_rd16(ram, sec.obj) & 0x7FF) == 0xA8 && cv64_rd32(ram, sec.obj + 0x70) == SEC_CFG && cv64_rd32(ram, sec.obj + 0x24) == sec.root; int hp = alive ? (int16_t)cv64_rd16(ram, sec.actor + 8) : 0;
        if (!alive || hp <= 0) { bool won = sec.hp < sc.life; if (alive) SecDress(ram); if (won) { SecMusic(false); SecSound("obrigueido_fim.wav"); s_toastText = L"Muito obrigueido!"; s_toastStyle = 101; InterlockedIncrement(&s_toast); sec.kills = 0; WritePrivateProfileStringA("Segredo", "caveiras", "0", sc.ini); WritePrivateProfileStringA("Segredo", "derrotado", "1", sc.ini); }
            uint32_t r = sec.root, o = sec.obj; SecEnd(ram, won ? "beaten" : "vanished"); if (won) { sec.phase = 4; sec.root = r; sec.obj = o; sec.gone = now; QueryPerformanceCounter(&sec.q); } return; }
        if (hp != sec.hp) { static int lg; if (lg++ < 60) api->Log("free_camera", "secret: life %d -> %d", sec.hp, hp); sec.hp = hp; } SecDress(ram);
        if (!sec.landed) { cv64_wr16(ram, sec.actor + 8, (uint16_t)sc.life); if (SecArc(ram, t, 1.15f, 75)) { sec.landed = true; sec.nextLeap = now + 6500; sth.next = t + 3; SecDance(ram, t, 2.6f, p); cv64_wr16(ram, 0x80389E78u, 0xA8); SecBar(ram, true); s_toastText = L"MUITO OBRIGUEIDO"; s_toastStyle = 101; InterlockedIncrement(&s_toast); api->Log("free_camera", "secret: landed, the fight is on"); } return; }
        float x = cv64_rdf(ram, sec.root + 0x40), y = cv64_rdf(ram, sec.root + 0x44), z = cv64_rdf(ram, sec.root + 0x48);
        if (stp.on) SecTape(ram, t, p, play);
        if (sdn.on) { if (play) SecDancePose(ram, t); else sdn.on = false; if (!sdn.on && sdn.placed) { cv64_wrf(ram, sec.root + 0x44, sdn.p[1]); sdn.placed = false; } if (!sdn.on && sec.throwIt && play) SecThrow(ram, t, p); if (!sdn.on) sec.throwIt = false; return; }
        if (sec.leap) { if (SecArc(ram, (now - sec.leapT) * 0.001f, 0.85f, 30)) { sec.leap = false; if (sec.away && play) { sec.throwIt = true; if (rand() % 6 == 0) SecDance(ram, t, 1.75f, p); else { sec.throwIt = false; sth.next = 0; } } else if (play && rand() % 8 == 0) SecDance(ram, t, 1.45f, p); sec.nextLeap = now + 2400 + rand() % 1500; } }
        else if (play && !sp.on) { float d = hypotf(p[0] - x, p[2] - z); bool level = fabsf(p[1] - y) < 12, angry = hp <= sc.life / 2;
            if (SecDown(ram)) sth.next = max(sth.next, t + 0.9f);   /* fair play: he waits for you to get up */
            if (sth.on) SecSwing(ram, t, p);
            else if (now > sec.nextLeap && level && d > 1 && d < 260 && (d < 34 || rand() % 3 == 0)) { sec.from[0] = x; sec.from[1] = y; sec.from[2] = z; sec.away = d < 45;
                if (sec.away) { static int sd = 1; sd = -sd; SecSpot(ram, p, 62, 20.0f * sd, sec.to); sec.to[1] = y; } else { float k = (d - 7) / d; sec.to[0] = x + (p[0] - x) * k; sec.to[1] = p[1]; sec.to[2] = z + (p[2] - z) * k; SecSound("obrigueido_golpe.wav"); } sec.leap = true; sec.leapT = now; }
            else if (now > sec.nextLeap && d >= 34) sec.nextLeap = now + 1800;
            else if (t > sth.next && (int16_t)cv64_rd16(ram, 0x80389C3Eu) > 0 && !stp.on && d > 14 && d < 230 && fabsf(p[1] - y) < 40) { sth.on = true; sth.gone = false; sth.t0 = t; sth.next = t + (angry ? 1.0f : 1.4f) + (rand() % 100) * (angry ? 0.004f : 0.008f); SecSwing(ram, t, p); } }
        return; }
    if (sec.phase == 4) { bool same = (cv64_rd16(ram, sec.obj) & 0x7FF) == 0xA8 && cv64_rd32(ram, sec.obj + 0x24) == sec.root && cv64_rd32(ram, sec.obj + 0x70) == SEC_CFG; if (same) SecDress(ram); if (!same || t > 12) { sec.phase = 0; sec.obj = sec.root = 0; } }
}
