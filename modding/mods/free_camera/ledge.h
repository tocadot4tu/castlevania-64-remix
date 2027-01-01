/* Included by free_camera.cpp, runs after the camera on every input poll:
 *  - LedgeGuard: while the walk key is held the character never steps off a drop (old Tomb Raider style);
 *  - KillMeter: the special bar fills with the enemies he kills;
 *  - TutContext: tells the tutorial what is around the player, so each hint shows when it is useful. */
static struct { int on, key; float drop; } ledge;
struct LgTri { float o[9]; uint8_t v; };   /* v: what the floor is; 0x80 = deadly fall, 0xA2 = lava */
static LgTri s_lgT[4000]; static int s_lgN; static bool s_lgWalls;   /* walls too, for the sight test */
static uint8_t s_lgCur, s_lgHit;   /* kind of the triangle being read, and of the floor LgFloor found last */
static bool LgKind(uint16_t t) { s_lgCur = (uint8_t)t; t >>= 8; return t == 1 || (s_lgWalls && t == 2); }
            /* floor triangles near the player (input thread only) */
static void LgAdd(const float* o, float px, float pz, float r) {
    if (s_lgN >= 4000) return; float x0 = min(o[0], min(o[3], o[6])), x1 = max(o[0], max(o[3], o[6])), z0 = min(o[2], min(o[5], o[8])), z1 = max(o[2], max(o[5], o[8]));
    if (x0 > px + r || x1 < px - r || z0 > pz + r || z1 < pz - r) return; s_lgT[s_lgN].v = s_lgCur; memcpy(s_lgT[s_lgN++].o, o, sizeof(float) * 9);
}
static void LgCollect(uint8_t* ram, float px, float pz, float r) {
    s_lgN = 0; static bool placed[0x100]; memset(placed, 0, sizeof placed); float o[9];
    for (int c = 0; c < 9; ++c) { uint32_t q = 0x8018CAB0u + (uint32_t)c * 0x54;
        for (int k = 0; k < 3; ++k) { uint32_t p = cv64_rd32(ram, q + 0x34 + k * 4), n = cv64_rd16(ram, q + 0x1A + k * 2); if (n > 4000 || !MmRam(p, n * 20)) continue;
            for (uint32_t t = 0; t < n; ++t) { if (!LgKind(cv64_rd16(ram, p + t * 20))) continue; for (int j = 0; j < 9; ++j) o[j] = (int16_t)cv64_rd16(ram, p + t * 20 + 2 + j * 2); LgAdd(o, px, pz, r); } }
        uint32_t p3 = cv64_rd32(ram, q + 0x40), n3 = cv64_rd16(ram, q + 0x20); if (n3 > 600 || !MmRam(p3, n3 * 20)) continue;
        for (uint32_t t = 0; t < n3; ++t) { uint32_t a = p3 + t * 20; if ((cv64_rd16(ram, a) >> 8) != 0x18) continue; uint32_t id = cv64_rd16(ram, a + 8); if (id >= 0x100) continue;
            float x = (int16_t)cv64_rd16(ram, a + 2), y = (int16_t)cv64_rd16(ram, a + 4), z = (int16_t)cv64_rd16(ram, a + 6), sn = (int16_t)cv64_rd16(ram, a + 10) / 32767.0f, cs = (int16_t)cv64_rd16(ram, a + 12) / 32767.0f;
            uint32_t e = 0x8018CF00u + id * 0x1C, mp = cv64_rd32(ram, e), mn = cv64_rd16(ram, e + 0x12); if (mn > 2000 || !MmRam(mp, mn * 20)) continue; placed[id] = true;
            for (uint32_t w = 0; w < mn; ++w) { if (!LgKind(cv64_rd16(ram, mp + w * 20))) continue;
                for (int j = 0; j < 3; ++j) { float X = (int16_t)cv64_rd16(ram, mp + w * 20 + 2 + j * 6), Y = (int16_t)cv64_rd16(ram, mp + w * 20 + 4 + j * 6), Z = (int16_t)cv64_rd16(ram, mp + w * 20 + 6 + j * 6); o[j * 3] = x + X * cs - Z * sn; o[j * 3 + 1] = y + Y; o[j * 3 + 2] = z + Z * cs + X * sn; }
                LgAdd(o, px, pz, r); } } }
    static struct { uint32_t dl, tri, n, id; } pc[256]; int np = 0;      /* loose pieces: platforms, lifts, rooms */
    for (uint32_t i = 0; i < 0x100; ++i) { uint32_t e = 0x8018CF00u + i * 0x1C, p = cv64_rd32(ram, e), n = cv64_rd16(ram, e + 0x12), d = cv64_rd32(ram, e + 0x0C); if (placed[i] || !p || !d || !n || n > 2000 || !MmRam(p, n * 20)) continue; pc[np].dl = d; pc[np].tri = p; pc[np].n = n; pc[np++].id = i; }
    for (int i = 0; i < MM_FIGN && np; ++i) { uint32_t f = MM_FIGS + (uint32_t)i * 0xA8; if (!(cv64_rd16(ram, f) & 0x2000) || !cv64_addr_ok(cv64_rd32(ram, f + 4), 0x60)) continue; uint32_t d = cv64_rd32(ram, f + 0x34); if (!d) continue;
        for (int k = 0; k < np; ++k) if (pc[k].dl == d) { for (uint32_t w = 0; w < pc[k].n; ++w) { uint32_t t = pc[k].tri + w * 20; if (!LgKind(cv64_rd16(ram, t))) continue; bool ok = true;
                for (int j = 0; j < 3; ++j) { for (int c = 0; c < 3; ++c) o[j * 3 + c] = (int16_t)cv64_rd16(ram, t + 2 + j * 6 + c * 2); MmPlace(ram, f, o + j * 3); for (int c = 0; c < 3; ++c) if (!(fabsf(o[j * 3 + c]) < 1e5f)) ok = false; }
                if (ok) LgAdd(o, px, pz, r); } break; } }
}
/* the highest floor under (x, z) that is not above top; -1e9 when there is none */
static float LgFloor(float x, float z, float top) {
    float best = -1e9f; s_lgHit = 0;
    for (int i = 0; i < s_lgN; ++i) { const float* o = s_lgT[i].o; float d = (o[5] - o[8]) * (o[0] - o[6]) + (o[6] - o[3]) * (o[2] - o[8]); if (fabsf(d) < 1e-3f) continue;
        float a = ((o[5] - o[8]) * (x - o[6]) + (o[6] - o[3]) * (z - o[8])) / d, b = ((o[8] - o[2]) * (x - o[6]) + (o[0] - o[6]) * (z - o[8])) / d, c = 1 - a - b; if (a < -0.002f || b < -0.002f || c < -0.002f) continue;
        float y = a * o[1] + b * o[4] + c * o[7]; if (y <= top && y > best) { best = y; s_lgHit = s_lgT[i].v; } }
    return best;
}
/* how many surfaces of the stage the line a -> b crosses (LgCollect with s_lgWalls first) */
static int LgCross(const float* a, const float* b) {
    int n = 0; const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2]; float at[8];
    for (int i = 0; i < s_lgN; ++i) { const float* o = s_lgT[i].o; float e1[3], e2[3], q[3]; for (int k = 0; k < 3; ++k) { e1[k] = o[3 + k] - o[k]; e2[k] = o[6 + k] - o[k]; q[k] = a[k] - o[k]; }
        float hx = dy * e2[2] - dz * e2[1], hy = dz * e2[0] - dx * e2[2], hz = dx * e2[1] - dy * e2[0], det = e1[0] * hx + e1[1] * hy + e1[2] * hz; if (fabsf(det) < 1e-4f) continue; float f = 1 / det, u = f * (q[0] * hx + q[1] * hy + q[2] * hz); if (u < 0 || u > 1) continue;
        float cx = q[1] * e1[2] - q[2] * e1[1], cy = q[2] * e1[0] - q[0] * e1[2], cz = q[0] * e1[1] - q[1] * e1[0], v = f * (dx * cx + dy * cy + dz * cz); if (v < 0 || u + v > 1) continue; float t = f * (e2[0] * cx + e2[1] * cy + e2[2] * cz); if (t <= 0.02f || t >= 0.98f) continue;
        bool dup = false; for (int k = 0; k < n; ++k) if (fabsf(at[k] - t) < 0.01f) dup = true; if (dup) continue; at[n++] = t; if (n == 8) break; }   /* the seam of two triangles is one surface */
    return n;
}
static int StageCross(uint8_t* ram, const float* a, const float* b) {
    s_lgWalls = true; LgCollect(ram, (a[0] + b[0]) / 2, (a[2] + b[2]) / 2, max(fabsf(a[0] - b[0]), fabsf(a[2] - b[2])) / 2 + 2); s_lgWalls = false; return LgCross(a, b);
}
static bool LgPlayer(uint8_t* ram, float* p, float* v) {
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0x80) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (!cv64_addr_ok(m, 0x60)) return false;
    for (int i = 0; i < 3; ++i) { p[i] = cv64_rdf(ram, m + 0x40 + i * 4); v[i] = cv64_rdf(ram, pd + 0x74 + i * 4); if (!(fabsf(p[i]) < 1e6f) || !(fabsf(v[i]) < 100.0f)) return false; } return true;
}
/* true when the floor ends within reach along (dx, dz): a hole or a drop deeper than ledge.drop */
static bool LgDrop(const float* p, float dx, float dz, float reach) {
    for (int i = 1; i <= 3; ++i) { float l = reach * i / 3, y = LgFloor(p[0] + dx * l, p[2] + dz * l, p[1] + 14.0f); if (y < p[1] - ledge.drop) return true; } return false;
}
static void LedgeGuard(uint8_t* ram, uint32_t* keys) {
    bool tilt = false; if (InputStyle() != 4) { PadNow pn; int tx = cv64_keys_get_x(*keys), ty = cv64_keys_get_y(*keys); tilt = PadState(&pn) && tx * tx + ty * ty < 50 * 50; }   /* controller: the stick tilted a little is the slow walk */
    if (DoorOpening(ram)) return;
    if (!ledge.on || !(tilt || (ledge.key && (GetAsyncKeyState(ledge.key) & 0x8000) && GameHasFocus())) || st.dodgeStart || sp.on || cv64_rd16(ram, ADDR_SYS_CURRENT_MENU)) return;
    int sx = cv64_keys_get_x(*keys), sy = cv64_keys_get_y(*keys); float m = sqrtf((float)(sx * sx + sy * sy)); if (m < 4) return;
    float p[3], v[3]; if (!LgPlayer(ram, p, v)) return; float yaw = s_mmYaw * DEG, ux = sx / m, uy = sy / m, dx = cosf(yaw) * ux - sinf(yaw) * uy, dz = -sinf(yaw) * ux - cosf(yaw) * uy, sp_ = sqrtf(v[0] * v[0] + v[2] * v[2]);
    LgCollect(ram, p[0], p[2], 40.0f); if (fabsf(LgFloor(p[0], p[2], p[1] + 6.0f) - p[1]) > 6.0f) return;      /* in the air, or on something unknown: leave him alone */
    float reach = 5.0f + sp_ * 7.0f; bool stop = LgDrop(p, dx, dz, reach); if (!stop && sp_ > 0.2f) stop = LgDrop(p, v[0] / sp_, v[2] / sp_, 3.0f + sp_ * 6.0f) && v[0] * dx + v[2] * dz > 0;
    static bool was; static int logs; if (stop && !was && logs++ < 40) api->Log("free_camera", "ledge: held at (%.0f, %.0f, %.0f), %d floor triangles", p[0], p[1], p[2], s_lgN); was = stop; if (stop) *keys = cv64_keys_set_xy(*keys, 0, 0);
}
#include "descend.h"
/* ---- special bar: every enemy killed adds a share by how tough it was; hurting a boss fills it too (taking his whole life
 * is worth boss_fill). What the special itself kills does not count. */
#include "secret.h"
static struct { float base, perLife, lo, hi, boss; } kill;
/* back at the logo, the title or the save menu after playing: the next file, maybe with the other character, starts with an empty bar */
static void MeterMenu(uint8_t* ram) {
    static bool played; int gs = (int32_t)cv64_rd32(ram, 0x80342084u); if (gs == 2 && s_meterShow) played = true;
    if (played && (gs == 1 || gs == 6 || gs == 7)) { played = false; api->Log("free_camera", "special bar: emptied at the menu (was %.0f%%)", s_meter * 100); s_meter = 0; }
}
struct KmK { uint32_t o, a; int hp, top; bool dead; ULONGLONG t; }; static KmK s_km[64];
static int EnemyTopLife(uint32_t o, uint32_t a) { ULONGLONG n = GetTickCount64(); for (auto& x : s_km) if (x.o == o && x.a == a && x.t && n - x.t < 1500) return x.top; return 0; }
static void KillMeter(uint8_t* ram) {
    typedef KmK K; auto& k = s_km; ULONGLONG now = GetTickCount64(); static ULONGLONG spAt; if (sp.on) spAt = now; bool own = spAt && now - spAt < 2000, fight = cv64_rd16(ram, 0x80389E78u) != 0;
    int32_t n = (int32_t)cv64_rd32(ram, 0x800D7FC0u); if (n < 0 || n > 64) n = 0;
    for (int i = 0; i < n; ++i) { uint32_t e = 0x800D7FC4u + (uint32_t)i * 8u; if (!(cv64_rd16(ram, e) & 1)) continue; uint32_t o = cv64_rd32(ram, e + 4), d = cv64_addr_ok(o, 0x74) ? cv64_rd32(ram, o + 0x28) : 0, a = cv64_addr_ok(d, 0x0C) ? cv64_rd32(ram, d + 8) : 0;
        if (a < 0x800D8248u || a >= 0x800D8248u + 128 * 0x9C || !(cv64_rd16(ram, a) & 0x2000)) continue; int hp = (int16_t)cv64_rd16(ram, a + 8); K* q = nullptr; K* f = &k[0];
        for (auto& x : k) { if (x.o == o && x.a == a && now - x.t < 1500) { q = &x; break; } if (x.t < f->t) f = &x; }
        if (!q) { if (hp <= 0) continue; q = f; *q = K{ o, a, hp, hp, false, now }; } q->t = now; }
    for (auto& x : k) { if (!x.t || x.dead || now - x.t > 1500) continue; int hp = (int16_t)cv64_rd16(ram, x.a + 8); if (hp == x.hp) continue; if (hp > x.hp) { x.hp = hp; if (hp > x.top) x.top = hp; continue; }
        bool boss = fight && x.top >= cfg.special_boss_hp; float g = 0; if (boss) g = kill.boss * (x.hp - max(hp, 0)) / x.top; else if (hp <= 0) { g = kill.base + kill.perLife * x.top; g = min(kill.hi, max(kill.lo, g)); }
        if (hp <= 0) { x.dead = true; SecKill(ram, x.o); } x.hp = hp; if (g <= 0) continue; if (own) g = 0; float mt = s_meter + g; s_meter = mt > 0.9995f ? 1.0f : mt;
        static int logs; if (logs++ < 200) api->Log("free_camera", "special bar: %s (life %d) +%.1f%% -> %.0f%%", boss ? "boss hurt" : "enemy killed", x.top, g * 100, s_meter * 100); }
}
static void TutContext(uint8_t* ram, uint32_t keys) {
    if (!tut.enabled || !s_tutActive) return; static ULONGLONG at; static LONG c; ULONGLONG now = GetTickCount64();
    if (now - at > 200) { at = now; c = 0; float p[3], v[3]; if (s_meterShow && LgPlayer(ram, p, v)) {
            for (int i = 0; i < 384; ++i) { uint32_t o = 0x80342060u + (uint32_t)i * 0x74u; if ((cv64_rd16(ram, o) & 0x7FF) != 0x27) continue; uint32_t m = cv64_rd32(ram, o + 0x24); if (!cv64_addr_ok(m, 0x50)) continue;
                float x = cv64_rdf(ram, m + 0x40) - p[0], y = cv64_rdf(ram, m + 0x44) - p[1], z = cv64_rdf(ram, m + 0x48) - p[2]; if (x * x + z * z > 45 * 45 || fabsf(y) > 30) continue; c |= cv64_rd16(ram, o + 0x38) ? TUT_USE : TUT_SAVE; }
            EnemyCand ec[64]; int n = GatherEnemies(ram, ec, 64); float best = 1e9f; for (int i = 0; i < n; ++i) { float x = ec[i].x - p[0], z = ec[i].z - p[2], d = sqrtf(x * x + z * z); if (fabsf(ec[i].y - p[1]) < 80 && d < best) best = d; }
            bool aim = st.aim > 0.8f; if (best < 220) c |= TUT_AIM; if (best < (cs.lock_free ? 260 : aim ? 300 : 0)) c |= TUT_LOCK; if (s_fixedZone && cs.style == 0) c |= TUT_CAM; if (aim && best < 110) c |= TUT_DODGE; if (best < 260 && (int16_t)cv64_rd16(ram, 0x80389C42u) > 0) c |= TUT_SUB;
            if (s_meter > 0.999f && !cfg.bar_infinite) c |= TUT_SPECIAL;     /* only once the bar has filled */
            float s = sqrtf(v[0] * v[0] + v[2] * v[2]); if (ledge.on) { LgCollect(ram, p[0], p[2], 50.0f); float yaw = s_mmYaw * DEG, dx = s > 0.3f ? v[0] / s : -sinf(yaw), dz = s > 0.3f ? v[2] / s : -cosf(yaw);
                if (fabsf(LgFloor(p[0], p[2], p[1] + 6) - p[1]) < 6 && fabsf(v[1]) < 0.1f) { bool pit = false; for (int i = 1; i <= 4 && !pit; ++i) pit = LgFloor(p[0] + dx * i * 9, p[2] + dz * i * 9, p[1] + 14) < p[1] - 40; if (pit) c |= TUT_WALK; } } }
        InterlockedExchange(&s_tutCtx, c); }
    if (keys & CV64_BTN_R_C) InterlockedOr(&s_tutDone, c & (TUT_USE | TUT_SAVE));
}
static void OnInputAfter(int control, uint32_t* keys, void*) {
    if (control != 0) return; uint8_t* ram = api->GetRDRAM(); if (!ram) return; TutContext(ram, *keys); MeterMenu(ram); if (s_meterShow || sp.on) KillMeter(ram); SecretUpdate(ram, keys); MarkUpdate(ram); if (s_meterShow || ds.phase) DescendUpdate(ram, keys); if (s_meterShow && s_freeOk && !ds.phase) LedgeGuard(ram, keys);
}
