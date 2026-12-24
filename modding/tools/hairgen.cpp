/* hairgen in.raw w h out.raw kind : redraws the hair part of a character texture with fine strands that
 * follow the direction of the painted locks. kind 0 = Reinhardt (orange), 1 = Carrie (purple). */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <cstdint>
#include <algorithm>
using namespace std; typedef vector<float> F; static int W, H;
static void Blur(F& a, float s) {   /* three box passes, clamped */
    int r = max(1, (int)(s * 0.95f)); F t(a.size());
    for (int p = 0; p < 3; ++p) {
        for (int y = 0; y < H; ++y) { double c = 0; float* q = &a[(size_t)y * W]; for (int x = -r; x <= r; ++x) c += q[min(W - 1, max(0, x))]; for (int x = 0; x < W; ++x) { t[(size_t)y * W + x] = (float)(c / (2 * r + 1)); c += q[min(W - 1, x + r + 1)] - q[max(0, x - r)]; } }
        for (int x = 0; x < W; ++x) { double c = 0; for (int y = -r; y <= r; ++y) c += t[(size_t)min(H - 1, max(0, y)) * W + x]; for (int y = 0; y < H; ++y) { a[(size_t)y * W + x] = (float)(c / (2 * r + 1)); c += t[(size_t)min(H - 1, y + r + 1) * W + x] - t[(size_t)max(0, y - r) * W + x]; } }
    }
}
static float SS(float a, float b, float x) { x = min(1.0f, max(0.0f, (x - a) / (b - a))); return x * x * (3 - 2 * x); }
static float At(const F& a, float x, float y) { x = min(W - 1.001f, max(0.0f, x)); y = min(H - 1.001f, max(0.0f, y)); int i = (int)x, j = (int)y; float u = x - i, v = y - j; const float* p = &a[(size_t)j * W + i]; return (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[W] * (1 - u) + p[W + 1] * u) * v; }
static F Lic(const F& n, const F& dx, const F& dy, int len, float step) {
    F o(n.size()); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { float s = At(n, (float)x, (float)y), k = 1;
        for (int d = -1; d <= 1; d += 2) { float px = (float)x, py = (float)y, lx = dx[(size_t)y * W + x] * d, ly = dy[(size_t)y * W + x] * d;
            for (int i = 1; i <= len; ++i) { px += lx * step; py += ly * step; if (px < 0 || py < 0 || px >= W || py >= H) break; float w = 1 - (float)i / (len + 1); s += At(n, px, py) * w; k += w; size_t q = (size_t)(int)py * W + (int)px; float nx = dx[q], ny = dy[q]; if (nx * lx + ny * ly < 0) { nx = -nx; ny = -ny; } lx = nx; ly = ny; } }
        o[(size_t)y * W + x] = s / k; }
    return o;
}
static void Norm(F& a, const F& m) { double s = 0, q = 0, n = 0; for (size_t i = 0; i < a.size(); ++i) if (m[i] > .5f) { s += a[i]; q += (double)a[i] * a[i]; ++n; } s /= n; double d = sqrt(max(1e-9, q / n - s * s)); for (auto& v : a) v = (float)max(-2.2, min(2.2, (v - s) / d)); }
int main(int c, char** v) {
    if (c < 6) return 1; W = atoi(v[2]); H = atoi(v[3]); int kind = atoi(v[5]); size_t N = (size_t)W * H; vector<uint8_t> d(N * 4); FILE* f = fopen(v[1], "rb"); if (!f || fread(d.data(), 1, N * 4, f) != N * 4) return 2; fclose(f);
    F m(N), lum(N); F ch[3], sk[3]; for (auto& x : ch) x.resize(N); for (auto& x : sk) x.resize(N); float z = W / 2048.0f; if (kind == 1 && W == 1024) z = 0.5f;
    for (size_t i = 0; i < N; ++i) { float r = d[i * 4], g = d[i * 4 + 1], b = d[i * 4 + 2]; lum[i] = r * .3f + g * .59f + b * .11f;
        m[i] = d[i * 4 + 3] < 128 ? 0 : kind == 0 ? SS(.80f, .70f, b / (g + 1)) * SS(1.15f, 1.3f, r / (g + 1)) : max(SS(1.05f, 1.2f, b / (r + 1)) * SS(1.1f, 1.3f, b / (g + 1)), 0.0f); }
    F ms = m; { Blur(ms, kind ? 9.0f : 12.0f); for (size_t i = 0; i < N; ++i) ms[i] = kind ? max(m[i], SS(.55f, .75f, ms[i])) : SS(.38f, .62f, ms[i]); m = ms; }   /* close the white scratches */
    Blur(ms, 5 * (W / 2048.0f));
    F wm = ms; float cs = kind ? 9.0f : 13.0f; F wa(N), wb(N); for (size_t i = 0; i < N; ++i) { bool white = kind && lum[i] > 160; wa[i] = white ? 0 : m[i] * m[i]; wb[i] = (1 - m[i]) * (1 - m[i]); }
    for (int k = 0; k < 3; ++k) { for (size_t i = 0; i < N; ++i) { ch[k][i] = d[i * 4 + k] * wa[i]; sk[k][i] = d[i * 4 + k] * wb[i]; } Blur(ch[k], cs); Blur(sk[k], 9); }
    Blur(wa, cs); Blur(wb, 9);
    /* direction of the locks: smallest eigenvector of the structure tensor */
    F l2 = lum; Blur(l2, 3); F xx(N), xy(N), yy(N); for (int y = 1; y < H - 1; ++y) for (int x = 1; x < W - 1; ++x) { size_t i = (size_t)y * W + x; float gx = l2[i + 1] - l2[i - 1], gy = l2[i + W] - l2[i - W], w = m[i]; xx[i] = gx * gx * w; xy[i] = gx * gy * w; yy[i] = gy * gy * w; }
    float ts = kind ? 40.0f : 75.0f; Blur(xx, ts); Blur(xy, ts); Blur(yy, ts); F dx(N), dy(N); for (size_t i = 0; i < N; ++i) { float a = .5f * atan2f(2 * xy[i], xx[i] - yy[i]) + 1.5707963f; dx[i] = cosf(a); dy[i] = sinf(a); }
    if (kind == 1) for (size_t i = 0; i < N; ++i) { if (dy[i] < 0) { dx[i] = -dx[i]; dy[i] = -dy[i]; } dx[i] *= .35f; dy[i] = .65f + .35f * dy[i]; float l = sqrtf(dx[i] * dx[i] + dy[i] * dy[i]); dx[i] /= l; dy[i] /= l; }
    srand(7); F n1(N), n2(N); for (auto& q : n1) q = rand() / (float)RAND_MAX; for (auto& q : n2) q = rand() / (float)RAND_MAX; Blur(n1, 1.0f); Blur(n2, 7);
    F fine = Lic(n1, dx, dy, 46, 1.5f), lock = Lic(n2, dx, dy, 60, 3.0f); Norm(fine, m); Norm(lock, m);
    for (size_t i = 0; i < N; ++i) {
        float t = fine[i], k = lock[i], a = SS(.36f, .64f, wm[i] + .10f * t + .06f * k); if (a <= 0 && m[i] < .02f) continue; float s = 1 + .17f * t + .15f * k, hi = max(0.0f, t * .6f + k * .6f - .9f);
        for (int z2 = 0; z2 < 3; ++z2) { static const float HC[2][3] = { { 255, 205, 120 }, { 205, 190, 255 } }; float hair = wa[i] > 1e-4f ? ch[z2][i] / wa[i] : d[i * 4 + z2]; hair = hair * s + (HC[kind][z2] - hair) * min(.40f, hi * .26f);
            float skin = m[i] > .02f && wb[i] > 1e-4f ? sk[z2][i] / wb[i] : d[i * 4 + z2]; if (m[i] > .02f && m[i] < .98f && wb[i] <= 1e-4f) skin = hair; d[i * 4 + z2] = (uint8_t)min(255.0f, max(0.0f, hair * a + skin * (1 - a))); }
    }
    f = fopen(v[4], "wb"); fwrite(d.data(), 1, N * 4, f); fclose(f); return 0;
}
