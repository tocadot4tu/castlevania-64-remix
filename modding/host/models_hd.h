/* Rounder models: every lit, smooth-shaded triangle (characters, enemies, items) is bent to follow its
 * corner normals and split in 9 ("curved PN triangles"). The game's data is not touched; it happens
 * between GLideN64 and OpenGL. Edges only depend on their two ends, so neighbours still meet. */
struct SpVtx { float x, y, z, w, n[3], tag, c[4], fc[4], s, t, bc0, bc1; uint32_t modify; uint8_t hw, clip; int16_t flag; };
static_assert(sizeof(SpVtx) == 0x58, "SPVertex");
struct DrawTri { uint32_t mode, elemType, nv, ne; uint8_t flat; uint8_t pad[7]; SpVtx* v; uint16_t* e; const void* comb; };
typedef void (*ProcVtxFn)(uint32_t v, SpVtx* p);
static ProcVtxFn s_procVtx; static int s_roundOn, s_roundDbg; static float s_rA = 1, s_rB = 1, s_rZ; static LONG s_roundTris, s_roundDraws; static LONGLONG s_roundTicks;
static const uintptr_t RVA_GSP = 0x22D010; static const float RTAG = 7531.25f;

/* Every model point ever seen, by its position in the model. Copies of a point whose normals differ a
 * little (the seams in Carrie's cape and arms) share one mean normal; opposite ones are sharp corners
 * (blades, boxes) and stay straight. Either way neighbours agree, so faces do not come apart. */
struct RPoint { uint64_t key; float sum[3], seen[4][3]; int n, hard; };
static std::vector<RPoint> s_rp; static int s_rpUsed;
static RPoint* RoundPoint(float x, float y, float z, const float* n) {
    if (s_rp.empty()) s_rp.assign(65536, RPoint{}); if (s_rpUsed > 45000) { s_rp.assign(65536, RPoint{}); s_rpUsed = 0; }
    uint64_t k = (uint64_t)(uint16_t)(int)x | (uint64_t)(uint16_t)(int)y << 16 | (uint64_t)(uint16_t)(int)z << 32 | 1ull << 48; size_t i = (size_t)((k * 0x9E3779B97F4A7C15ull) >> 48);
    while (s_rp[i].key && s_rp[i].key != k) i = (i + 1) & 65535; RPoint& r = s_rp[i]; float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]); if (l < 1e-4f) return &r;
    if (!r.key) { r.key = k; ++s_rpUsed; } float u[3] = { n[0] / l, n[1] / l, n[2] / l };
    for (int q = 0; q < r.n; ++q) { float d = r.seen[q][0] * u[0] + r.seen[q][1] * u[1] + r.seen[q][2] * u[2]; if (d > 0.995f) return &r; if (d < 0.1f) r.hard = 1; }
    if (r.n < 4) { for (int q = 0; q < 3; ++q) { r.seen[r.n][q] = u[q]; r.sum[q] += u[q]; } ++r.n; }
    return &r;
}
static void ProcVtxHook(uint32_t v, SpVtx* p) {

    float mx = p[v].x, my = p[v].y, mz = p[v].z; s_procVtx(v, p); SpVtx& t = p[v]; t.tag = 0; const uint8_t* g = (const uint8_t*)s_exe_base + RVA_GSP; uint32_t gm = *(const uint32_t*)(g + 0xD40);
    if (!s_roundOn || (gm & 0x220000) != 0x220000 || t.hw) return;                              /* lit and smooth */
    const float (*P)[4] = (const float (*)[4])(g + 0x84C), (*M)[4] = (const float (*)[4])(g + 0x88C);
    float l3 = P[0][3] * P[0][3] + P[1][3] * P[1][3] + P[2][3] * P[2][3]; if (l3 < 1e-8f) return; /* flat 2D drawing */
    float l0 = P[0][0] * P[0][0] + P[1][0] * P[1][0] + P[2][0] * P[2][0], l1 = P[0][1] * P[0][1] + P[1][1] * P[1][1] + P[2][1] * P[2][1]; if (l0 < 1e-8f || l1 < 1e-8f) return;
    s_rA = sqrtf(l0 / l3); s_rB = sqrtf(l1 / l3); s_rZ = (P[0][2] * P[0][3] + P[1][2] * P[1][3] + P[2][2] * P[2][3]) / l3;
    const RPoint* rp = RoundPoint(mx, my, mz, t.n); if (!rp->key) return; if (!rp->hard) { t.n[0] = rp->sum[0]; t.n[1] = rp->sum[1]; t.n[2] = rp->sum[2]; }
    float n[3], k = t.n[0] * t.n[0] + t.n[1] * t.n[1] + t.n[2] * t.n[2]; if (k < 1e-6f) return;
    n[0] = (t.n[0] * M[0][0] + t.n[1] * M[1][0] + t.n[2] * M[2][0]) / s_rA; n[1] = (t.n[0] * M[0][1] + t.n[1] * M[1][1] + t.n[2] * M[2][1]) / s_rB; n[2] = t.n[0] * M[0][3] + t.n[1] * M[1][3] + t.n[2] * M[2][3];
    k = n[0] * n[0] + n[1] * n[1] + n[2] * n[2]; if (k < 1e-12f) return; k = 1 / sqrtf(k); t.n[0] = n[0] * k; t.n[1] = n[1] * k; t.n[2] = n[2] * k; t.tag = rp->hard ? RTAG + 1 : RTAG;
}
struct V3 { float x, y, z; };
static V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; } static V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; } static V3 operator*(V3 a, float k) { return { a.x * k, a.y * k, a.z * k }; } static float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
/* control point a third of the way from p to q */
static V3 RoundCtl(V3 p, V3 q, V3 n, V3 m, bool hp, bool hq) {
    V3 d = q - p, c = p + d * (1 / 3.0f); if (hp || (!hq && Dot(n, m) < 0.1f)) return c; float h = Dot(d, n) / 3, lim = 0.12f * sqrtf(Dot(d, d)); h = h > lim ? lim : h < -lim ? -lim : h; return c - n * h;
}
/* box-art light: a warm key light from above and a bright outline where the surface turns away */
static float s_artLight = 1;
static void ArtLight(SpVtx& o, float amount) {
    V3 n = { o.n[0], o.n[1], o.n[2] }, v = { -o.x / s_rA, -o.y / s_rB, -o.w }; float ln = sqrtf(Dot(n, n)), lv = sqrtf(Dot(v, v)); if (ln < 1e-4f || lv < 1e-4f) return;
    n = n * (1 / ln); v = v * (1 / lv); float key = max(0.0f, Dot(n, V3{ -0.45f, 0.70f, -0.55f })), f = min(1.0f, max(0.0f, Dot(n, v))), rim = (1 - f) * (1 - f) * (1 - f) * (0.45f + 0.55f * max(0.0f, n.y + 0.3f));
    static const float W[3] = { 1.0f, 0.93f, 0.82f }, C[3] = { 0.80f, 0.88f, 1.0f };
    for (int k = 0; k < 3; ++k) { float a = o.c[k] * (0.74f + 0.52f * key * W[k]) + 0.34f * rim * C[k] * min(1.0f, 0.35f + o.c[k]); o.c[k] = min(1.0f, o.c[k] + (a - o.c[k]) * amount); }
}
static void DrawTriHook(uint8_t* ctx, DrawTri* p) {
    /* the compiler gave ContextImpl::drawTriangles and CombinerProgramBuilderCommon::_writeAlphaTest the same code:
     * the second one passes a stringstream and must go through untouched (it crashed on every new shader) */
    if (*(uintptr_t*)ctx != s_exe_base + 0x1C6B68) { void* ob = *(void**)(ctx + 0x68); typedef void (*F1)(void*, DrawTri*); (*(F1**)ob)[1](ob, p); return; }
    void* obj = *(void**)(ctx + 0x68); typedef void (*Fn)(void*, DrawTri*); Fn fn = (*(Fn**)obj)[1];
    static std::vector<SpVtx> V; static std::vector<uint16_t> E; DrawTri q = *p; static std::vector<uint16_t> I;
    static int told; if (s_roundOn && told < 6 && s_rA != 1) { ++told; HostLog(nullptr, "models: draw mode %u type %x nv %u ne %u flat %d e %p tag %.2f gm %x", p->mode, p->elemType, p->nv, p->ne, p->flat, (void*)p->e, p->v ? p->v[0].tag : 0, *(uint32_t*)((uint8_t*)s_exe_base + RVA_GSP + 0xD40)); }
    if (s_roundOn && p->mode == 4 && !p->e && p->nv >= 3 && p->nv <= 3000) { I.resize(p->nv); for (uint32_t i = 0; i < p->nv; ++i) I[i] = (uint16_t)i; q.e = I.data(); q.ne = p->nv / 3 * 3; }
    const uint16_t* e = q.e; const uint32_t ne = q.ne; q = *p;
    if (s_roundOn && p->mode == 4 && e && ne >= 3 && ne <= 3000 && !p->flat && p->v) {
        LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0); int lit = 0; V.clear(); E.clear(); float ia = 1 / s_rA, ib = 1 / s_rB;
        bool big = false;                                                 /* scenery (water, ground) stays as it is: whole batch or nothing */
        for (uint32_t i = 0; i + 2 < ne && !big; i += 3) for (int k = 0; k < 3; ++k) { const SpVtx &A = p->v[e[i + k]], &B = p->v[e[i + (k + 1) % 3]]; float dx = (A.x - B.x) * ia, dy = (A.y - B.y) * ib, dz = A.w - B.w; if (A.w < 1 || dx * dx + dy * dy + dz * dz > 40.0f * 40.0f) big = true; }
        for (uint32_t i = 0; i + 2 < ne && !big; i += 3) {
            const SpVtx* c[3] = { &p->v[e[i]], &p->v[e[i + 1]], &p->v[e[i + 2]] }; uint16_t b = (uint16_t)V.size();
            bool ok = c[0]->tag >= RTAG && c[1]->tag >= RTAG && c[2]->tag >= RTAG && !c[0]->modify && !c[1]->modify && !c[2]->modify && c[0]->w > 1 && c[1]->w > 1 && c[2]->w > 1;
            if (!ok) { for (int k = 0; k < 3; ++k) { V.push_back(*c[k]); if (s_roundDbg) V.back().c[0] = V.back().c[1] = V.back().c[2] = 0; V.back().bc0 = k == 0; V.back().bc1 = k == 1; E.push_back((uint16_t)(b + k)); } continue; }
            V3 P[3], N[3]; bool H[3]; for (int k = 0; k < 3; ++k) { H[k] = c[k]->tag > RTAG; P[k] = { c[k]->x * ia, c[k]->y * ib, c[k]->w }; N[k] = { c[k]->n[0], c[k]->n[1], c[k]->n[2] }; } ++lit;
            V3 b01 = RoundCtl(P[0], P[1], N[0], N[1], H[0], H[1]), b10 = RoundCtl(P[1], P[0], N[1], N[0], H[1], H[0]), b12 = RoundCtl(P[1], P[2], N[1], N[2], H[1], H[2]), b21 = RoundCtl(P[2], P[1], N[2], N[1], H[2], H[1]), b20 = RoundCtl(P[2], P[0], N[2], N[0], H[2], H[0]), b02 = RoundCtl(P[0], P[2], N[0], N[2], H[0], H[2]);
            V3 m = (b01 + b10 + b12 + b21 + b20 + b02) * (1 / 6.0f), ctr = (P[0] + P[1] + P[2]) * (1 / 3.0f), mid = m + (m - ctr) * 0.5f;
            for (int y = 0; y <= 3; ++y) for (int x = 0; x <= 3 - y; ++x) {                       /* v = y/3, u = x/3 */
                float u1 = x / 3.0f, u2 = y / 3.0f, u0 = 1 - u1 - u2; if (u0 < 1e-5f) u0 = 0; SpVtx o = *c[0];
                float* d = &o.x; const float *f0 = &c[0]->x, *f1 = &c[1]->x, *f2 = &c[2]->x; for (int k = 0; k < 20; ++k) if (k != 7) d[k] = f0[k] * u0 + f1[k] * u1 + f2[k] * u2;   /* everything up to s, t */
                if (!((x == 0 && y == 0) || x == 3 || y == 3)) {
                    V3 r = P[0] * (u0 * u0 * u0) + P[1] * (u1 * u1 * u1) + P[2] * (u2 * u2 * u2) + b01 * (3 * u0 * u0 * u1) + b10 * (3 * u0 * u1 * u1) + b12 * (3 * u1 * u1 * u2) + b21 * (3 * u1 * u2 * u2) + b20 * (3 * u2 * u2 * u0) + b02 * (3 * u2 * u0 * u0) + mid * (6 * u0 * u1 * u2);
                    o.z += s_rZ * (r.z - o.w); o.x = r.x * s_rA; o.y = r.y * s_rB; o.w = r.z; }
                if (s_artLight > 0) ArtLight(o, s_artLight * (1 - (H[0] ? u0 : 0) - (H[1] ? u1 : 0) - (H[2] ? u2 : 0))); if (s_roundDbg) { o.c[0] = o.n[0] * .5f + .5f; o.c[1] = o.n[1] * .5f + .5f; o.c[2] = H[0] || H[1] || H[2] ? 1.0f : 0.0f; } o.bc0 = u0; o.bc1 = u1; V.push_back(o);
            }
            static const uint8_t T[27] = { 0,1,4, 1,5,4, 1,2,5, 2,6,5, 2,3,6, 4,5,7, 5,8,7, 5,6,8, 7,8,9 }; for (uint8_t t : T) E.push_back((uint16_t)(b + t));
        }
        if (lit && V.size() < 60000) { q.v = V.data(); q.e = E.data(); q.nv = (uint32_t)V.size(); q.ne = (uint32_t)E.size(); s_roundTris += lit; ++s_roundDraws; }
        QueryPerformanceCounter(&t1); s_roundTicks += t1.QuadPart - t0.QuadPart;
        static ULONGLONG last; ULONGLONG now = GetTickCount64(); if (now - last > 5000) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); if (last) HostLog(nullptr, "models: %.0f curved triangles/s in %.0f draws/s, %.2f ms per second", s_roundTris * 1000.0 / (now - last), s_roundDraws * 1000.0 / (now - last), s_roundTicks * 1e6 / f.QuadPart / (now - last)); last = now; s_roundTris = s_roundDraws = 0; s_roundTicks = 0; }
    }
    fn(obj, &q);
}
static void ModelsHdInit(int on, int light) {
    s_artLight = light ? 1.0f : 0.0f; char dbg[8]; s_roundDbg = GetEnvironmentVariableA("CV64_ROUNDDBG", dbg, sizeof dbg) != 0;
    uint8_t* a = (uint8_t*)s_exe_base + 0x9BE90; uint8_t* b = (uint8_t*)s_exe_base + 0xA81A0; DWORD old; char e[8]; if (!on || GetEnvironmentVariableA("CV64_NOROUND", e, sizeof e)) return;
    static const uint8_t SA[12] = { 0x40, 0x53, 0x55, 0x56, 0x57, 0x48, 0x81, 0xEC, 0x98, 0, 0, 0 }, SB[12] = { 0x48, 0x8B, 0x49, 0x68, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0x60, 0x08, 0xCC };
    uint8_t* t = (uint8_t*)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!t || memcmp(a, SA, 12) || memcmp(b, SB, 12)) return;
    memcpy(t, a, 12); static const uint8_t J[6] = { 0xFF, 0x25, 0, 0, 0, 0 }; memcpy(t + 12, J, 6); void* back = a + 12; memcpy(t + 18, &back, 8); s_procVtx = (ProcVtxFn)t;
    uint8_t j[12] = { 0x48, 0xB8, 0,0,0,0,0,0,0,0, 0xFF, 0xE0 }; void* f = (void*)&ProcVtxHook; memcpy(j + 2, &f, 8); VirtualProtect(a, 12, PAGE_EXECUTE_READWRITE, &old); memcpy(a, j, 12); VirtualProtect(a, 12, old, &old);
    f = (void*)&DrawTriHook; memcpy(j + 2, &f, 8); VirtualProtect(b, 12, PAGE_EXECUTE_READWRITE, &old); memcpy(b, j, 12); VirtualProtect(b, 12, old, &old); FlushInstructionCache(GetCurrentProcess(), NULL, 0);
    s_roundOn = 1; HostLog(nullptr, "models: curved triangles on");
}
