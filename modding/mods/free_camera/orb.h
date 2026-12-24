/* Carrie's magic ball (included by free_camera.cpp, input thread).
 * playerData+0x88 -> attack manager (0x76) +0x28 -> +0x68 -> ball (0xE7): +9 state (0 made, 1 waiting, 2 growing,
 * 3 charging, 4 charged, 5 let go, 6 flying, 7 end, 8 burst, 9 back to the start), +0x24 model, +0x50 work, +0x5C flags.
 * Work: +0x0C homing target, +0x1A minus its climb angle, +0x1C heading, +0x20 speed. */
static uint32_t OrbBall(uint8_t* ram) {
    if (s_char != 1) return 0; uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), m = cv64_addr_ok(pd, 0x90) ? cv64_rd32(ram, pd + 0x88) : 0;
    if (!cv64_addr_ok(m, 0x74) || (cv64_rd16(ram, m) & 0x7FF) != 0x76) return 0; uint32_t d = cv64_rd32(ram, m + 0x28), b = cv64_addr_ok(d, 0x6C) ? cv64_rd32(ram, d + 0x68) : 0;
    return cv64_addr_ok(b, 0x74) && (cv64_rd16(ram, b) & 0x7FF) == 0xE7 ? b : 0;
}
/* tests: CV64_ORBLOG=1 writes every state change and how each shot ended */
static void OrbLog(uint8_t* ram, uint32_t b, uint32_t v) {
    static int on = -1; if (on < 0) on = GetEnvironmentVariableA("CV64_ORBLOG", nullptr, 0) > 0; if (!on || !b) return;
    static int was = -1; static ULONGLONG at; static float nearest; static bool btn; static uint32_t fl; ULONGLONG t = GetTickCount64(); int s = cv64_rd8(ram, b + 9);
    uint32_t w = cv64_rd32(ram, b + 0x50), m = cv64_rd32(ram, b + 0x24), pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), f = cv64_rd32(ram, pd + 4) & 0x3800; if (!cv64_addr_ok(w, 0xA8) || !cv64_addr_ok(m, 0x50)) return;
    float p[3]; for (int i = 0; i < 3; ++i) p[i] = cv64_rdf(ram, m + 0x40 + i * 4); float dist = -1; if (s_lockPosValid) { float x = p[0] - s_lockPos[0], y = p[1] - s_lockPos[1], z = p[2] - s_lockPos[2]; dist = sqrtf(x * x + y * y + z * z); }
    int life = -1; if (st.lockObj) { uint32_t d = cv64_rd32(ram, st.lockObj + 0x28), a = cv64_addr_ok(d, 0x0C) ? cv64_rd32(ram, d + 8) : 0; if (cv64_addr_ok(a, 0x9C)) life = (int16_t)cv64_rd16(ram, a + 8); }
    bool now = (v & CV64_BTN_B) != 0; if (now != btn) { btn = now; api->Log("free_camera", "orb: button %s (state %d)", now ? "down" : "up", s); } if (f != fl) { fl = f; api->Log("free_camera", "orb: attack flags %04X", f); }
    {   /* turns of the body bigger than 25 degrees from one poll to the next */
        static float ly; static bool lh; uint32_t mm = cv64_rd32(ram, pd + PD_MODEL); if (cv64_addr_ok(mm, 0x60)) { float y = (int16_t)cv64_rd16(ram, mm + MODEL_YAW) * 360.0f / 65536.0f; if (lh && fabsf(WrapDeg(y - ly)) > 25) api->Log("free_camera", "orb: body turned %.0f (now %.0f, walking %d)", WrapDeg(y - ly), y, OrbWalking(v)); ly = y; lh = true; } }
    {   /* tests: 2 also keeps the locked enemy alive */
        static int heal = -1; if (heal < 0) { char e[8]; heal = GetEnvironmentVariableA("CV64_ORBLOG", e, sizeof e) && e[0] == '2'; }
        if (heal && life > 0 && life < 8) { uint32_t d = cv64_rd32(ram, st.lockObj + 0x28); cv64_wr16(ram, cv64_rd32(ram, d + 8) + 8, 8); }
        static uint32_t lps; uint32_t ps = cv64_rd32(ram, pd + 0x48) & 0x0C000000u; if (ps != lps) { lps = ps; api->Log("free_camera", "orb: busy %08X", ps); } }
    if (s == 6 && dist >= 0 && dist < nearest) nearest = dist;
    if (s != was) { api->Log("free_camera", "orb: state %d -> %d after %d ms, ball %.0f %.0f %.0f, lock %08X dist %.0f life %d, speed %.1f, homing %08X flags %08X", was, s, (int)(t - at), p[0], p[1], p[2], st.lockObj, dist, life, cv64_rdf(ram, w + 0x20), cv64_rd32(ram, w + 0x0C), cv64_rd32(ram, b + 0x5C));
        if (was == 6) api->Log("free_camera", "orb: SHOT ended, nearest to target %.0f", nearest); if (s == 6) nearest = 1e6f; was = s; at = t; }
}
/* her throw: how long each frame stays is a constant, 0x3F80 = 1.0: in the arms' own animation (0x803D91F0, lui a2), where the ball
 * leaves the hand, and in the body's one (Carrie_attack_init, lui a3) */
static const uint32_t ORB_ANIM[] = { 0x803D91F0u, 0x803D469Cu, 0x803D46BCu, 0x803D48C4u, 0x803D48E4u };
static void OrbAnim(uint8_t* ram) {
    static float want = -1; static uint32_t half; if (want != cfg.orb_anim) { want = cfg.orb_anim; float f = 1.0f / (want < 1 ? 1 : want > 3 ? 3 : want); uint32_t u; memcpy(&u, &f, 4); half = u >> 16; }
    bool todo = false; for (uint32_t a : ORB_ANIM) { uint32_t c = cv64_rd32(ram, a), op = c >> 16, v = c & 0xFFFF; if (op != (a == ORB_ANIM[0] ? 0x3C06u : 0x3C07u) || v < 0x3E80 || v > 0x3F80) return; todo |= v != half; } if (!todo) return;
    typedef void (*InvalidateFn)(void*, uint32_t, size_t); InvalidateFn inv = (InvalidateFn)ExePtr(RVA_INVALIDATE_CODE); void* dev = ExePtr(RVA_G_DEV);
    for (uint32_t a : ORB_ANIM) { cv64_wr32(ram, a, (cv64_rd32(ram, a) & 0xFFFF0000u) | half); inv(dev, a, 4); } api->Log("free_camera", "Carrie's throw: speed %.2f", want);
}
/* While she throws, the game itself turns her to a near target every frame (0x803D4A18: beq t5,zero = no target). Walking another way
 * with a lock, that fights the walk: her body jerked back and forth. The ball finds the enemy alone, so then she keeps her course. */
static bool OrbWalking(uint32_t v) { int x = cv64_keys_get_x(v), y = cv64_keys_get_y(v); return x * x + y * y > 20 * 20; }
static void OrbNoTurn(uint8_t* ram, uint32_t v) {
    const uint32_t A = 0x803D4A18u, orig = 0x11A00027u, off = 0x10000027u; uint32_t c = cv64_rd32(ram, A); if (c != orig && c != off) return;
    uint32_t want = cfg.orb_follow && st.lockObj && OrbWalking(v) ? off : orig; if (c == want) return;
    typedef void (*InvalidateFn)(void*, uint32_t, size_t); cv64_wr32(ram, A, want); ((InvalidateFn)ExePtr(RVA_INVALIDATE_CODE))(ExePtr(RVA_G_DEV), A, 4);
}
/* in flight: towards the locked enemy (or the one a charged ball follows), wherever it is now. Angles are set outright, so the
 * frame rate does not matter; the last step is shortened to end on the target instead of jumping over it. */
static void OrbSteer(uint8_t* ram, uint32_t b) {
    uint32_t w = cv64_rd32(ram, b + 0x50), m = cv64_rd32(ram, b + 0x24); if (!cv64_addr_ok(w, 0xA8) || !cv64_addr_ok(m, 0x50)) return;
    float sp1 = 10.0f * cfg.orb_speed, t[3]; bool have = false; uint32_t fl = cv64_rd32(ram, b + 0x5C);
    if (cfg.orb_follow) { if (st.lockObj && s_lockPosValid) { for (int i = 0; i < 3; ++i) t[i] = s_lockPos[i]; have = true; }
        else { uint32_t o = cv64_rd32(ram, w + 0x0C); if ((fl & 4) && cv64_addr_ok(o, 0x74)) { EnemyCand ec[64]; int n = GatherEnemies(ram, ec, 64); for (int i = 0; i < n; ++i) if (ec[i].obj == o) { t[0] = ec[i].x; t[1] = ec[i].y; t[2] = ec[i].z; have = true; } } } }
    if (!have) { if (!(fl & 4)) cv64_wrf(ram, w + 0x20, sp1); return; }
    float x = t[0] - cv64_rdf(ram, m + 0x40), y = t[1] - cv64_rdf(ram, m + 0x44), z = t[2] - cv64_rdf(ram, m + 0x48), h = sqrtf(x * x + z * z), d = sqrtf(h * h + y * y);
    if (st.lockObj) cv64_wr32(ram, b + 0x5C, fl & ~4u);
    if (d > 1) { cv64_wr16(ram, w + 0x1A, (uint16_t)(int16_t)lroundf(-atan2f(y, h) / DEG * 65536.0f / 360.0f)); cv64_wr16(ram, w + 0x1C, (uint16_t)(int16_t)lroundf(atan2f(x, z) / DEG * 65536.0f / 360.0f)); }
    if (!st.lockObj) cv64_wr32(ram, b + 0x5C, fl & ~4u);
    cv64_wrf(ram, w + 0x20, d < sp1 ? d : sp1);
}
/* The game shoots when the button is let go, and only if the one ball it has is ready: a quick press during the last shot was lost.
 * Such a press is kept for a moment: the button stays down for the game until the ball is ready, then it is let go. Holding still charges. */
static uint32_t OrbUpdate(uint8_t* ram, uint32_t v) {
    static bool was, pend; static ULONGLONG until, flyAt; static int cut, prev = -1; const uint32_t in = v; uint32_t b = OrbBall(ram); if (!b) { was = pend = false; return v; }
    OrbAnim(ram); OrbNoTurn(ram, v); ULONGLONG t = GetTickCount64(); int s = cv64_rd8(ram, b + 9); if (s == 6 && prev != 6) flyAt = t; prev = s; if (s == 6) OrbSteer(ram, b);
    bool held = (v & CV64_BTN_B) != 0; if (!s_meterShow || sp.on) { was = held; pend = false; cut = 0; OrbLog(ram, b, v); return v; }
    uint32_t pd = cv64_rd32(ram, ADDR_PTR_PLAYER_DATA), act = cv64_rd32(ram, pd + 4) & 0x3800, fl = cv64_rd32(ram, b + 0x5C);
    if (cfg.orb_buffer > 0) {
        if (was && !held) { pend = true; until = t + (ULONGLONG)cfg.orb_buffer; } was = held;
        if (act & 0x1000 && cut > 0) { pend = false; cut = 0; }                       /* that shot is on its way */
        if (cut && (s == 1 || s >= 7)) cut = 0;                                       /* it did not come out: once more */
        if (pend && t > until) { pend = false; cut = 0; }
        bool next = pend || held;                                                    /* another shot is wanted: a ball that is only fading, or lost, makes room */
        if (next && (s == 7 || (s == 6 && t - flyAt > (ULONGLONG)(st.lockObj && s_lockPosValid ? cfg.orb_recall * 2 : cfg.orb_recall)))) { cv64_wr8(ram, b + 8, 0); cv64_wr8(ram, b + 9, 8); }
        if (pend) { uint32_t f4 = cv64_rd32(ram, pd + 4);   /* the game's own conditions for a shot (0x803D3DF0): let go in any other moment, the ball is lost */
            bool ready = s >= 2 && s <= 4 && (fl & 1) && !(fl & 0x0C000000u) && !act && !(cv64_rd32(ram, pd + 0x48) & 0x0C000000u) && (f4 & 9) != 9 && !(f4 & 0x00300000u) /* setting off or braking: refused too */; if (ready && cut < 60) { ++cut; v &= ~CV64_BTN_B; } else if (!ready && !cut) v |= CV64_BTN_B; }
    }
    OrbLog(ram, b, in); return v;
}
