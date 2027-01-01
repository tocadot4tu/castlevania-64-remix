/* Lock-on and camera style logic (input thread; included by free_camera.cpp). Drawing is in lockmark.h. */
static bool LockFree() { return cs.lock_free && cs.style == 0; }
/* style key (keyboard, or Back on the controller): 3D -> Normal -> Action -> Battle -> 3D. Kept in mod.ini. */
static void StyleUpdate(uint8_t* ram, uint32_t data, uint32_t keys, bool ok) {
    static bool padWas; static ULONGLONG cup; bool pad = GameHasFocus() && (PadButtons() & 0x20) != 0; ULONGLONG now = GetTickCount64();
    bool req = InterlockedExchange(&s_styleReq, 0) != 0 || (pad && !padWas); padWas = pad; int set = (int)InterlockedExchange(&s_styleSet, 0); if (!ok) return;
    static int showView = -1; static ULONGLONG cycMs, cycAt; if (showView < 0) { char e[12]; showView = GetEnvironmentVariableA("CV64_SHOWVIEW", e, sizeof e) ? 1 : 0; cycMs = GetEnvironmentVariableA("CV64_STYLECYCLE", e, sizeof e) ? atoi(e) : 0; cycAt = now; }   /* tests */
    ViewText(ram, cfg.hide_view_text && !showView); if (cycMs && now - cycAt > cycMs) { cycAt = now; req = true; }
    if (keys & CV64_BTN_U_C) cup = now; uint32_t mode = cv64_rd32(ram, data + 4); int to = cs.style;
    if (req && cs.key) to = (cs.style + 1) & 3;
    else if (set) to = set - 1;
    else if (cs.style > 0 && mode >= 1 && mode <= 3 && (int)mode != cs.style && now - cup < 900) to = (int)mode;   /* the game's own way of changing it (C-up) */
    if (set && to == cs.style) { s_styleUsed = true; s_toastStyle = to; InterlockedIncrement(&s_toast); }   /* already there: just say which */
    if (to != cs.style) { cs.style = to; s_styleUsed = true; s_toastStyle = to; InterlockedIncrement(&s_toast); char b[4]; snprintf(b, sizeof b, "%d", to); WritePrivateProfileStringA("Camera", "style", b, cs.ini);
        api->Log("free_camera", "camera style %d", to); if (to == 0 && mode >= 1 && mode <= 3) cv64_wr32(ram, data + 4, 1); }
    if (cs.style > 0 && mode >= 1 && mode <= 3 && (int)mode != cs.style) cv64_wr32(ram, data + 4, (uint32_t)cs.style);
}
/* locked: a push of the right stick to a side changes the target; its up/down still tilts the view */
static void LockFlick(float* rx, float*, bool aim) {
    static bool out; float x = s_padRX / 32768.0f; if (!st.lockObj || aim) { out = false; return; }   /* the controller's own stick: the exe also feeds the mouse into rx */
    if (!out && fabsf(x) > 0.7f) { out = true; InterlockedExchange(&s_lockCycle, x > 0 ? 1 : -1); } else if (fabsf(x) < 0.35f) out = false; if (fabsf(x) > 0.2f) *rx = 0;
}
static int EnemyTopLife(uint32_t o, uint32_t a);
static int StageCross(uint8_t* ram, const float* a, const float* b);
/* nothing of the stage between the player and that enemy (chest or head height): no locking through walls and floors */
static bool LockSees(uint8_t* ram, float x, float y, float z, const EnemyCand& e) {
    float a[3] = { x, y, z }, b[3] = { e.x, e.y, e.z }; if (!StageCross(ram, a, b)) return true; a[1] += 10; b[1] += 6; return StageCross(ram, a, b) == 0;
}
static bool LockAlive(uint8_t* ram, uint32_t o, uint16_t id) {
    if (!cv64_addr_ok(o, 0x74) || cv64_rd16(ram, o) != id) return false; uint32_t d = cv64_rd32(ram, o + 0x28); return cv64_addr_ok(d, 8) && (int32_t)cv64_rd32(ram, d + 4) >= 0 && cv64_rd32(ram, o + 0x24) != 0;
}
/* no life left: its body still falls for a while, but the mark need not stay on it */
static bool LockDead(uint8_t* ram, uint32_t o) {
    uint32_t d = cv64_rd32(ram, o + 0x28), a = cv64_addr_ok(d, 0x0C) ? cv64_rd32(ram, d + 8) : 0; return cv64_addr_ok(a, 0x9C) && EnemyTopLife(o, a) > 0 && (int16_t)cv64_rd16(ram, a + 8) <= 0;
}
/* One target for the free camera and the aim. The key (Q, RB) locks the enemy nearest the middle of the view and lets go when
 * pressed again; the wheel (or the right stick) steps to the next one; a defeated target hands over to the next one close by.
 * A lock made with the wheel while aiming ends with the aim. No enemy around: the key brings the view behind the player. */
static void LockUpdate(uint8_t* ram, uint32_t keys, bool aim, float dt, float yaw0, float pitch0) {
    static bool padWas; static ULONGLONG keyAt; ULONGLONG now = GetTickCount64(); LONG cyc = InterlockedExchange(&s_lockCycle, 0); bool clr = InterlockedExchange(&s_lockClear, 0) != 0, key = InterlockedExchange(&s_lockKey, 0) != 0;
    LARGE_INTEGER nk; QueryPerformanceCounter(&nk); if (cyc && nk.QuadPart - st.lockCycleAt < st.freq.QuadPart / 4) cyc = 0; if (cyc) st.lockCycleAt = nk.QuadPart;
    bool pad = (keys & CV64_BTN_R) != 0; if (cs.lock_free && pad && !padWas) key = true; padWas = pad; if (key && now - keyAt < 200) key = false; if (key) keyAt = now;   /* the exe also turns Q into R: one press */
    s_lockPosValid = false; uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), root = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (!cv64_addr_ok(root, 0x60)) { st.lockObj = 0; return; }
    bool want = false; if (key) { if (st.lockObj) clr = true; else { cyc = 1; want = true; } }
    if (clr || (!aim && st.lockObj && !st.lockKeep)) { if (st.lockObj) api->Log("free_camera", "lock off"); st.lockObj = 0; if (!want) cyc = 0; }
    if (!aim && !st.lockObj && !want) cyc = 0;
    const float px = cv64_rdf(ram, root + 0x40), py = cv64_rdf(ram, root + 0x44) + cfg.aim_lock_height, pz = cv64_rdf(ram, root + 0x48);
    float pull = 0;   /* >0: the view follows the lock this frame */
    if (cyc || st.lockObj) {
        EnemyCand ec[64]; int ne = GatherEnemies(ram, ec, 64), cur = -1, pick = -1; float rel[64], dist[64], reach = aim ? cfg.aim_lock_range : cs.lock_reach;
        for (int i = 0; i < ne; ++i) { float x = ec[i].x - px, z = ec[i].z - pz; dist[i] = sqrtf(x * x + z * z); rel[i] = WrapDeg(atan2f(-x, -z) / DEG - st.yaw); if (ec[i].obj == st.lockObj) cur = i; }
        if (st.lockObj && cur < 0 && !(LockAlive(ram, st.lockObj, st.lockId) && now - st.lockSeen < (LockDead(ram, st.lockObj) ? 250u : 4000u))) {   /* defeated or gone (a short blink of its hit box is forgiven) */
            float best = 1e9f; if (cs.lock_next && st.lockKeep) for (int i = 0; i < ne; ++i) { if (dist[i] > 260 || fabsf(ec[i].y - py) > 90 || fabsf(rel[i]) > 120) continue; float q = dist[i] + fabsf(rel[i]); if (q < best && LockSees(ram, px, py, pz, ec[i])) { best = q; pick = i; } }
            st.lockObj = 0; if (pick < 0) api->Log("free_camera", "lock: target gone"); cyc = 0; }
        else if (cyc && !st.lockObj) { float best = 1e9f;   /* nearest the middle of the view, the close ones first */
            for (int i = 0; i < ne; ++i) { if (dist[i] > reach || (!aim && fabsf(rel[i]) > 75 && dist[i] > 110)) continue; float q = fabsf(rel[i]) + dist[i] * (aim ? 0.02f : 0.16f) + (aim ? 0 : fabsf(ec[i].y - py) * 0.5f); if (q < best && (aim || LockSees(ram, px, py, pz, ec[i]))) { best = q; pick = i; } } }
        else if (cyc) { float base = cur >= 0 ? rel[cur] : 0, best = 1e9f, wrap = 1e9f; int wp = -1;   /* the next one around, right or left */
            for (int i = 0; i < ne; ++i) { if (i == cur || dist[i] > reach) continue; float d = (rel[i] - base) * (cyc > 0 ? -1.0f : 1.0f); if (!(d > 0.5f && d < best) && d >= wrap) continue; if (!aim && !LockSees(ram, px, py, pz, ec[i])) continue; if (d > 0.5f && d < best) { best = d; pick = i; } if (d < wrap) { wrap = d; wp = i; } } if (pick < 0) pick = wp; }
        if (pick >= 0) { if (!st.lockObj && want) st.lockKeep = true; else if (!st.lockObj && cyc) st.lockKeep = false;
            st.lockObj = ec[pick].obj; st.lockId = cv64_rd16(ram, st.lockObj); cur = pick; st.lockOffY = st.lockOffP = 0; st.lockSide = rel[cur] >= 0 ? -1.0f : 1.0f; api->Log("free_camera", "lock on %08X (%d candidates)", st.lockObj, ne); }
        if (st.lockObj) {
            if (cur >= 0) { s_lockPos[0] = ec[cur].x; s_lockPos[1] = ec[cur].y; s_lockPos[2] = ec[cur].z; st.lockSeen = now; }
            {   /* while its hit box is off (a boss between attacks, a fall) the mark goes on with its body */
                static uint32_t bo; static float off[3]; uint32_t m = cv64_rd32(ram, st.lockObj + 0x24); bool ok = cv64_addr_ok(m, 0x50); float b[3]; for (int i = 0; i < 3 && ok; ++i) b[i] = cv64_rdf(ram, m + 0x40 + i * 4);
                if (ok && cur >= 0) { bo = st.lockObj; for (int i = 0; i < 3; ++i) off[i] = s_lockPos[i] - b[i]; } else if (ok && bo == st.lockObj && ValidVec(b[0], b[1], b[2])) for (int i = 0; i < 3; ++i) s_lockPos[i] = b[i] + off[i]; }
            const float ex = s_lockPos[0], ey = s_lockPos[1], ez = s_lockPos[2], flat = sqrtf((ex - px) * (ex - px) + (ez - pz) * (ez - pz)); s_lockPosValid = true;
            if (flat > reach * 1.5f) { st.lockObj = 0; s_lockPosValid = false; api->Log("free_camera", "lock: too far"); }
            else if (aim) {
                /* the reticle is the centre of the view, whose ray passes through the shoulder pivot (player + right * shoulder_offset, anchor height +
                 * height_offset), not the player: aim from that pivot, so the reticle sits on the enemy. The pivot moves with the yaw: a few passes. */
                float bb = st.aim * st.aim * (3.0f - 2.0f * st.aim), offR = cfg.aim_shoulder * bb * (st.side == 0.0f ? 1.0f : st.side), pvy = (st.anchorValid ? st.anchorY : py - cfg.aim_lock_height + cfg.follow_height) + cfg.aim_height * bb, wy = st.yaw, wp = st.pitch;
                for (int it = 0; it < 3; ++it) { float fx = px + cosf(wy * DEG) * offR - ex, fz = pz - sinf(wy * DEG) * offR - ez, fl = sqrtf(fx * fx + fz * fz); wy = atan2f(fx, fz) / DEG; wp = atan2f(pvy - ey, fl > 1.0f ? fl : 1.0f) / DEG; }
                float k = 1.0f - expf(-cfg.aim_lock_speed * dt); st.yaw = WrapDeg(st.yaw + WrapDeg(wy - st.yaw) * k); st.pitch += (wp - st.pitch) * k; st.lockOffY = st.lockOffP = 0;
            } else {
                /* free camera: player and enemy side by side in the view. The mouse still looks around; left alone, the view comes back. */
                float my = WrapDeg(st.yaw - yaw0), mp = st.pitch - pitch0; if (fabsf(my) + fabsf(mp) > 0.05f) st.lockIdle = now;
                st.lockOffY += my; bool letGo = fabsf(st.lockOffY) > 80.0f && fabsf(my) > 0.05f; st.lockOffP = max(-25.0f, min(25.0f, st.lockOffP + mp)); if (now - st.lockIdle > 1200) { float q = expf(-1.6f * dt); st.lockOffY *= q; st.lockOffP *= q; }
                float wy = atan2f(px - ex, pz - ez) / DEG + st.lockSide * cs.lock_side + st.lockOffY, up = atan2f(ey - py, flat > 20 ? flat : 20) / DEG, wp = 15.0f - 0.45f * up + st.lockOffP; wp = max(-12.0f, min(38.0f, wp));
                pull = (flat - 10.0f) / 45.0f; pull = pull < 0.0f ? 0.0f : pull > 1.0f ? 1.0f : pull;   /* on top of the enemy its direction means nothing: the view rests */
                float e = WrapDeg(wy - st.yaw), k = 1.0f - expf(-cs.lock_cam * dt * pull), kp = 1.0f - expf(-cs.lock_cam * 0.6f * dt), step = e * k, lim = 260.0f * dt; st.yaw = WrapDeg(st.yaw + max(-lim, min(lim, step))); st.pitch += (wp - st.pitch) * kp;
                if (letGo) { st.lockObj = 0; s_lockPosValid = false; st.lockOffY = st.lockOffP = 0; api->Log("free_camera", "lock off (looked away)"); }
            }
        }
    }
    if (want && !st.lockObj && !aim) { st.recenterAt = now; st.recenterYaw = WrapDeg((int16_t)cv64_rd16(ram, root + MODEL_YAW) * 360.0f / 65536.0f + 90.0f + 180.0f); api->Log("free_camera", "lock: nobody around, view behind the player"); }
    if (st.recenterAt) { if (st.lockObj || aim || now - st.recenterAt > 600 || fabsf(WrapDeg(st.yaw - yaw0)) > 1.5f && now - st.recenterAt > 60) st.recenterAt = 0;
        else { float k = 1.0f - expf(-11.0f * dt); st.yaw = WrapDeg(st.yaw + WrapDeg(st.recenterYaw - st.yaw) * k); st.pitch += (15.0f - st.pitch) * k; } }
}
static bool OrbWalking(uint32_t v);
/* locked without the aim: an attack turns the player to the target first */
static uint32_t LockAttack(uint8_t* ram, uint32_t v, bool aim) {
    static uint32_t was; uint32_t now = v & (CV64_BTN_B | CV64_BTN_D_C), edge = now & ~was; was = now; ULONGLONG t = GetTickCount64(); if (aim || !st.lockObj || !s_lockPosValid || DoorOpening(ram)) { st.faceUntil = 0; return v; }
    const bool ball = s_char == 1 && cfg.orb_follow; if (ball && !(now & CV64_BTN_D_C) && OrbWalking(v)) { st.faceUntil = 0; return v; }   /* Carrie on the move: her ball finds the enemy, she keeps her course */
    if (edge) st.faceUntil = t + 70; if (t >= st.faceUntil) return v; uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0x80) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (!cv64_addr_ok(m, 0x60)) return v;
    if (fabsf(cv64_rdf(ram, pd + 0x78)) > 0.1f) return v;   /* in the air the jump keeps its direction */
    float a = WrapDeg(atan2f(s_lockPos[0] - cv64_rdf(ram, m + 0x40), s_lockPos[2] - cv64_rdf(ram, m + 0x48)) / DEG - 90.0f), have = (int16_t)cv64_rd16(ram, m + MODEL_YAW) * 360.0f / 65536.0f;
    if (edge && fabsf(WrapDeg(a - have)) < (ball ? 12.0f : 50.0f)) { st.faceUntil = 0; return v; }   /* near enough: the game's own homing does the rest, the run is not touched */
    cv64_wr16(ram, m + MODEL_YAW, (uint16_t)(int16_t)lroundf(a * 65536.0f / 360.0f)); return v;
}
/* in a place with its own camera: a fight (enemies close by), a lock, or its key keep the free camera */
static bool LockWantsCamera(uint8_t* ram, uint32_t keys) {
    static ULONGLONG until; ULONGLONG now = GetTickCount64(); if (!LockFree()) return false; if (st.lockObj || s_lockKey || (keys & CV64_BTN_R)) { until = max(until, now + 1500); return true; }
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (!cs.fight_free || !cv64_addr_ok(m, 0x50)) return now < until;
    EnemyCand ec[64]; int n = GatherEnemies(ram, ec, 64); const float x = cv64_rdf(ram, m + 0x40), y = cv64_rdf(ram, m + 0x44), z = cv64_rdf(ram, m + 0x48);
    for (int i = 0; i < n; ++i) if (fabsf(ec[i].y - y) < 90 && (ec[i].x - x) * (ec[i].x - x) + (ec[i].z - z) * (ec[i].z - z) < 200.0f * 200.0f) { until = now + 4000; break; } return now < until;
}
static int EnemyTopLife(uint32_t o, uint32_t a);
/* what DrawTarget shows: the locked enemy (in the original cameras, the one held with the game's own R) */
static void MarkUpdate(uint8_t* ram) {
    int kind = 0; uint32_t o = 0; float p[3] = { 0, 0, 0 }; if (s_meterShow) HideGameMarker(ram);
    if (st.lockObj && s_lockPosValid) { kind = 1; o = st.lockObj; for (int i = 0; i < 3; ++i) p[i] = s_lockPos[i]; }
    else if (s_meterShow && cv64_rd32(ram, ADDR_R_LOCK_VIEW)) { uint32_t t = cv64_rd32(ram, 0x800D5F18u), d = cv64_addr_ok(t, 0x74) && (cv64_rd16(ram, t) & 0x7FF) == 0x7A ? cv64_rd32(ram, t + 0x70) : 0;
        if (cv64_addr_ok(d, 0x74)) { uint16_t f = cv64_rd16(ram, d); o = cv64_rd32(ram, d + 0x30); if (!(f & 0x8000) && (f & 0xA) && cv64_addr_ok(o, 0x74)) { kind = 1; for (int i = 0; i < 3; ++i) p[i] = cv64_rdf(ram, d + 0x3C + i * 4); } } }
    {   /* test: CV64_MARKTEST=1 puts the mark on the player's chest (checks the projection) */
        static int mt = -1; if (mt < 0) mt = GetEnvironmentVariableA("CV64_MARKTEST", nullptr, 0) > 0; if (mt) { uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0x10) ? cv64_rd32(ram, pd + PD_MODEL) : 0; if (cv64_addr_ok(m, 0x50)) { s_tm.x = cv64_rdf(ram, m + 0x40); s_tm.y = cv64_rdf(ram, m + 0x44) + 9; s_tm.z = cv64_rdf(ram, m + 0x48); s_tm.hp = 0.6f; s_tm.obj = 1; s_tm.kind = 1; return; } } }
    if (!kind) { s_tm.kind = 0; return; }
    float life = 1; uint32_t d = cv64_rd32(ram, o + 0x28), a = cv64_addr_ok(d, 0x0C) ? cv64_rd32(ram, d + 8) : 0; int top = cv64_addr_ok(a, 0x9C) ? EnemyTopLife(o, a) : 0; if (top > 0) { life = (int16_t)cv64_rd16(ram, a + 8) / (float)top; life = life < 0 ? 0 : life > 1 ? 1 : life; }
    s_tm.x = p[0]; s_tm.y = p[1]; s_tm.z = p[2]; s_tm.hp = life; s_tm.obj = o; s_tm.kind = kind;
}
