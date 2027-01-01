/* Lock-on marker and camera styles (included by free_camera.cpp before DrawReticle).
 *  - DrawTarget: the mark that sits on the enemy. Locked: a turning red ring whose gauge is the enemy's life. Not locked: a small
 *    diamond where the game's own spinning marker used to be (its model is kept hidden by HideGameMarker).
 *  - camera styles: 0 the mod's 3D camera, 1..3 the game's own modes. DrawToast shows the name when it changes. */
static struct { volatile int kind; float x, y, z, hp; uint32_t obj; } s_tm;   /* kind 0 none, 1 locked, 2 the game's near target, 3 far target */
static struct { int style, key; volatile LONG req; bool lock_free, fight_free, lock_next; float lock_side, lock_cam, lock_reach, mark_size; char ini[MAX_PATH]; } cs;
static volatile LONG s_toast; static volatile int s_toastStyle; static bool s_fixedZone; static std::wstring s_toastText;
struct GlKeep {   /* everything the overlays touch, put back at the end */
    GLint fb = 0, prog = 0, vao = 0, buf = 0, act = 0, tex = 0, smp = 0, vp[4], b1 = 0, b2 = 0, b3 = 0, b4 = 0, be = 0; GLboolean pm[4], en[5]; PFN_BindFB bind;
    static const GLenum* Caps() { static const GLenum c[5] = { GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_SCISSOR_TEST }; return c; }
    GlKeep(int w, int h) { static PFN_BindFB f = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer"); bind = f;
        glGetIntegerv(0x8B8D, &prog); glGetIntegerv(0x85B5, &vao); glGetIntegerv(0x8894, &buf); glGetIntegerv(0x84E0, &act); pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex); if (pglBindSampler) { glGetIntegerv(0x8919, &smp); pglBindSampler(0, 0); }
        if (bind) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb); bind(GL_DRAW_FRAMEBUFFER, 0); }
        glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(0x80C9, &b1); glGetIntegerv(0x80C8, &b2); glGetIntegerv(0x80CB, &b3); glGetIntegerv(0x80CA, &b4); glGetIntegerv(0x8009, &be); glGetBooleanv(GL_COLOR_WRITEMASK, pm);
        for (int i = 0; i < 5; ++i) { en[i] = glIsEnabled(Caps()[i]); glDisable(Caps()[i]); }
        glViewport(0, 0, w, h); glEnable(GL_BLEND); glColorMask(1, 1, 1, 1); pglBlendEquation(0x8006); pglBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); }
    ~GlKeep() { glBindTexture(GL_TEXTURE_2D, (unsigned)tex); if (pglBindSampler) pglBindSampler(0, (unsigned)smp); pglActiveTexture((unsigned)act); pglBindBuffer(0x8892, (unsigned)buf); pglBindVertexArray((unsigned)vao); pglUseProgram((unsigned)prog);
        pglBlendFuncSeparate((unsigned)b1, (unsigned)b2, (unsigned)b3, (unsigned)b4); pglBlendEquation((unsigned)be); glColorMask(pm[0], pm[1], pm[2], pm[3]); glViewport(vp[0], vp[1], vp[2], vp[3]);
        for (int i = 0; i < 5; ++i) if (en[i]) glEnable(Caps()[i]); else glDisable(Caps()[i]); if (bind) bind(GL_DRAW_FRAMEBUFFER, (unsigned)fb); }
};
static void OvQuad(int W, int H, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1) {
    float X0 = x0 / W * 2 - 1, X1 = x1 / W * 2 - 1, Y0 = y0 / H * 2 - 1, Y1 = y1 / H * 2 - 1; float v[16] = { X0, Y0, u0, v0, X1, Y0, u1, v0, X0, Y1, u0, v1, X1, Y1, u1, v1 };
    pglBindVertexArray(s_hbVao); pglBindBuffer(0x8892, s_hbVbo); pglBufferData(0x8892, sizeof v, v, 0x88E8); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static unsigned s_tmProg; static int s_tmA, s_tmB;
static bool TmShader() {
    static int ok; if (ok) return ok > 0; if (!pglUniform4f || !s_hbProg) return false; ok = -1; const char* g = (const char*)glGetString(0x8B8C); int a = 1, b = 10; if (g) sscanf(g, "%d.%d", &a, &b); bool m = a * 100 + b >= 140;
    const char* vs = m ? "#version 140\nin vec2 aPos; in vec2 aUV; out vec2 v; void main(){ v=aUV; gl_Position=vec4(aPos,0.0,1.0); }\n" : "#version 110\nattribute vec2 aPos; attribute vec2 aUV; varying vec2 v; void main(){ v=aUV; gl_Position=vec4(aPos,0.0,1.0); }\n";
    const char* fs[2] = { m ? "#version 140\n#define V in\nout vec4 oC;\n" : "#version 110\n#define V varying\n#define oC gl_FragColor\n",
        "V vec2 v; uniform vec4 uA; uniform vec4 uB;\n"   /* uA: life, life a moment ago, alpha, time   uB: kind, appear 0..1, hit flash, one pixel */
        "const float PI=3.14159265;\n"
        "vec4 acc=vec4(0.0);\n"
        "void put(vec3 c,float a){ a=clamp(a,0.0,1.0); acc.rgb=mix(acc.rgb,c,a/max(a+acc.a*(1.0-a),0.0001)); acc.a=a+acc.a*(1.0-a); }\n"
        "float cv(float d){ return clamp(0.5-d/uB.w,0.0,1.0); }\n"
        "vec2 rot(vec2 p,float a){ float s=sin(a), c=cos(a); return vec2(p.x*c-p.y*s,p.x*s+p.y*c); }\n"
        "vec2 fold(vec2 p,float n){ float a=atan(p.x,p.y), k=2.0*PI/n; a=mod(a+k*0.5,k)-k*0.5; return length(p)*vec2(sin(a),cos(a)); }\n"
        "float blade(vec2 q,float r0,float r1,float w){ float t=(q.y-r0)/(r1-r0); return max(abs(q.x)-w*(1.0-t),max(r0-q.y,q.y-r1)*0.7); }\n"   /* points outward */
        "float dia(vec2 p,float w,float h){ return (abs(p.x)/w+abs(p.y)/h-1.0)*min(w,h)*0.75; }\n"
        "void main(){ float r=length(v), px=uB.w; vec3 red=vec3(0.95,0.10,0.13), hot=vec3(1.0,0.55,0.42), ivory=vec3(1.0,0.95,0.86), ink=vec3(0.05,0.0,0.015);\n"
        " if(uB.x>1.5){ vec2 p=v; vec3 c=uB.x<2.5?vec3(1.0,0.80,0.42):vec3(0.82,0.80,0.76); float o=abs(dia(p,0.34,0.52))-0.045; put(ink,0.55*cv(o-0.05)); put(c,cv(o)); put(c,cv(dia(p,0.10,0.16)));\n"
        "  oC=vec4(acc.rgb,acc.a*uA.z); return; }\n"
        " float in1=uB.y, t=uA.w, fl=uB.z;\n"
        " acc=vec4(red,exp(-abs(r-0.70)*8.5)*0.42*in1*(1.0+fl)*(1.0-smoothstep(1.1,1.40,r)));\n"
        " float an=atan(v.x,v.y)/(2.0*PI); an=an<0.0?an+1.0:an;\n"                                          /* the gauge: from the top, clockwise */
        " float ring=abs(r-0.70)-0.060; put(ink,0.72*cv(ring-0.028)); float w=px/(2.0*PI*0.70);\n"
        " float life=uA.x>=0.999?1.0:clamp((uA.x*in1-an)/w+0.5,0.0,1.0), past=clamp((uA.y*in1-an)/w+0.5,0.0,1.0);\n"
        " put(ivory,cv(ring)*past*0.85); put(mix(mix(red,hot,smoothstep(0.03,-0.06,r-0.72)*0.55),ivory,fl*0.8),cv(ring)*life);\n"
        " float gap=0.0; vec2 q=fold(rot(v,t*0.55+(1.0-in1)*2.6),3.0); float bl=blade(q,0.84,1.22,0.120);\n"  /* three blades turn outside */
        " put(ink,0.60*cv(bl-0.030)); put(mix(red,ivory,smoothstep(0.86,1.20,r)*0.75+fl*0.3),cv(bl));\n"
        " q=fold(rot(v,-t*0.9+PI/3.0),3.0); float ia=max(abs(r-0.50)-0.018,abs(atan(q.x,q.y))*0.50-0.30); put(ink,0.45*cv(ia-0.022)); put(ivory,0.85*cv(ia));\n"   /* thin arcs turn inside, the other way */
        " float ge=dia(v,0.115,0.185); put(ink,0.65*cv(ge-0.035)); put(mix(red,ivory,0.35+0.65*smoothstep(-0.01,-0.07,ge)),cv(ge));\n"
        " oC=vec4(acc.rgb,acc.a*uA.z); }\n" };
    unsigned V = pglCreateShader(0x8B31), F = pglCreateShader(0x8B30); int r = 0; pglShaderSource(V, 1, &vs, nullptr); pglCompileShader(V); pglShaderSource(F, 2, fs, nullptr); pglCompileShader(F);
    s_tmProg = pglCreateProgram(); pglAttachShader(s_tmProg, V); pglAttachShader(s_tmProg, F); pglBindAttribLocation(s_tmProg, 0, "aPos"); pglBindAttribLocation(s_tmProg, 1, "aUV"); pglLinkProgram(s_tmProg); pglGetProgramiv(s_tmProg, 0x8B82, &r);
    if (!r) { api->Log("free_camera", "target mark: shader failed"); return false; } s_tmA = pglGetUniformLocation(s_tmProg, "uA"); s_tmB = pglGetUniformLocation(s_tmProg, "uB"); ok = 1; api->Log("free_camera", "target mark: ready"); return true;
}
static void DrawTarget(int W, int H) {
    static uint32_t obj; static int kind; static float alpha, in, hp, past, flash, sx, sy, depth; static LONGLONG lt, fq; static double clock_; static bool have; LONGLONG n; QueryPerformanceCounter((LARGE_INTEGER*)&n); if (!fq) QueryPerformanceFrequency((LARGE_INTEGER*)&fq);
    float dt = lt ? (float)(n - lt) / fq : 0; lt = n; if (dt > 0.1f) dt = 0.1f; clock_ += dt; if (clock_ > 600) clock_ = 0;
    int k = s_tm.kind; if (!s_meterShow) k = 0; uint8_t* ram = api->GetRDRAM(); if (!ram || W <= 0 || H <= 0) return; float w[3] = { s_tm.x, s_tm.y, s_tm.z }; uint32_t o = s_tm.obj; float life = s_tm.hp;
    if (k && (o != obj || (k == 1) != (kind == 1))) { if (o != obj || !have) { have = false; hp = past = life; } in = 0; flash = 0; if (alpha < 0.3f) alpha = 0.3f; } if (k) { kind = k; obj = o; }
    alpha += (k ? 7.0f : -7.0f) * dt; if (alpha > 1) alpha = 1; if (alpha <= 0) { alpha = 0; have = false; return; }
    in += (1 - in) * (1 - expf(-11.0f * dt)); if (k) { if (life < hp - 0.001f) flash = 1; hp = life; } flash *= expf(-6.0f * dt); if (flash < 0.4f) past += (hp - past) * (1 - expf(-7.0f * dt)); if (past < hp) past = hp;
    if (k) { float s[3]; if (!CfCamera(ram, 0, W, H, true) || !CfProj(w, s)) { have = false; return; } float tx = (s[0] * 0.5f + 0.5f) * W, ty = (s[1] * 0.5f + 0.5f) * H, f = have && fabsf(tx - sx) + fabsf(ty - sy) < H * 0.3f ? 1 - expf(-38.0f * dt) : 1; sx += (tx - sx) * f; sy += (ty - sy) * f; depth = s[2]; have = true; }
    if (!have || !TmShader()) return;
    float near_ = 90.0f / max(depth, 30.0f), rad = H * (kind == 1 ? 0.047f * min(1.25f, max(0.62f, near_)) : 0.026f * min(1.1f, max(0.7f, near_))) * cs.mark_size * (0.5f + 0.5f * HudK()), ext = kind == 1 ? 1.45f : 1.0f;
    if (kind == 1) rad *= (1 + 1.3f * (1 - in)) * (1 + 0.10f * flash); float e = alpha * alpha * (3 - 2 * alpha);
    GlKeep keep(W, H); pglUseProgram(s_tmProg); pglUniform4f(s_tmA, hp, past, e * (kind == 1 ? 0.96f : 0.85f), (float)clock_); pglUniform4f(s_tmB, (float)kind, in, flash, 1.0f / rad);
    OvQuad(W, H, sx - rad * ext, sy - rad * ext, sx + rad * ext, sy + rad * ext, -ext, -ext, ext, ext);
}
static void DrawToast(int W, int H) {
    static unsigned tex; static int tw, th, seen; static float shown = 99; static ULONGLONG lt; ULONGLONG n = GetTickCount64(); float dt = lt ? (n - lt) * 0.001f : 0; lt = n; if (dt > 0.1f) dt = 0.1f; shown += dt;
    if (LONG w = InterlockedExchange(&s_subLost, 0)) { s_toastStyle = 110 + (int)w; InterlockedIncrement(&s_toast); }
    int q = s_toast; bool paint = q != seen; if (paint) { seen = q; shown = shown < 2.2f ? 0.2f : 0; } if (shown > 2.4f || W <= 0 || H <= 0 || !TutShader()) return;
    GlKeep keep(W, H);
    if (paint) { static const wchar_t* PT[4] = { L"C\u00E2mera 3D livre", L"C\u00E2mera original: Normal", L"C\u00E2mera original: A\u00E7\u00E3o", L"C\u00E2mera original: Batalha" }; static const wchar_t* EN[4] = { L"Free 3D camera", L"Original camera: Normal", L"Original camera: Action", L"Original camera: Battle" };
        std::swap(tex, s_tutTex); std::swap(tw, s_tutW); std::swap(th, s_tutH); static const wchar_t* LP[4] = { L"Faca perdida: sem cristais", L"\u00C1gua benta perdida: sem cristais", L"Cruz perdida: sem cristais", L"Machado perdido: sem cristais" }; static const wchar_t* LE[4] = { L"Knife lost: no jewels left", L"Holy water lost: no jewels left", L"Cross lost: no jewels left", L"Axe lost: no jewels left" };
        TutPaint(s_toastStyle > 110 ? std::wstring((mm.pt ? LP : LE)[(s_toastStyle - 111) & 3]) : s_toastStyle == 101 ? s_toastText : s_toastStyle == 100 ? std::wstring(mm.pt ? L"Foto salva na pasta capturas" : L"Picture saved in the folder capturas") : (InputStyle() == 4 ? L"{" + std::to_wstring((s_toastStyle & 3) + 1) + L"}" : PadAct("camera_style")) + L" " + (mm.pt ? PT : EN)[s_toastStyle & 3], (int)(H * (0.25f + 0.75f * HudK())), false); std::swap(tex, s_tutTex); std::swap(tw, s_tutW); std::swap(th, s_tutH); }
    if (!tw) return; float a = min(1.0f, min(shown / 0.18f, (2.4f - shown) / 0.4f)); a = a * a * (3 - 2 * a); glBindTexture(GL_TEXTURE_2D, tex); pglUseProgram(s_tutProg); pglUniform4f(s_tutLoc, 1, 1, 1, a);
    float x0 = floorf(W * 0.016f), y0 = floorf(H * 0.025f - th * 0.22f); OvQuad(W, H, x0, y0, x0 + tw, y0 + th, 0, 1, 1, 0);
}
/* what the buttons do, at the bottom of every menu; names and pictures follow the device in use */
static int s_menuKeys = 1;
static void DrawMenuKeys(int W, int H) {   /* small, in the two bottom corners: moving on the left, choosing and going back on the right */
    static unsigned tex[2]; static int tw[2], th[2], seen = -1, seenH; static float a; static ULONGLONG lt; static int mk; ULONGLONG n = GetTickCount64(); float dt = lt ? (n - lt) * 0.001f : 0; lt = n; if (dt > 0.1f) dt = 0.1f;
    int now = s_menuKeys && W > 0 && H > 0 ? MenuState() : 0; if (now) mk = now; a += (now ? dt : -dt) / 0.2f; if (a > 1) a = 1; if (a <= 0) { a = 0; return; } HudBarInit(); if (!TutShader()) return;
    GlKeep keep(W, H); int st = InputStyle(), key = mk | st << 8;
    if (key != seen || H != seenH) { seen = key; seenH = H; bool pad = st != 4, p = mm.pt; std::wstring t[2];
        if (mk & 8) t[0] = std::wstring(mk & 4 ? (pad ? L"{\u2190}{\u2192}" : L"{A}{D}") : (pad ? L"{\u2191}{\u2193}" : L"{W}{S}")) + (p ? L" Mover" : L" Move");
        t[1] = (pad ? PadCap("a") : L"{Enter}") + (p ? L" Selecionar" : L" Select"); if (mk & 2) t[1] += L"   " + (pad ? PadCap("b") : std::wstring(L"{Esc}")) + (p ? L" Voltar" : L" Back");
        s_tutBare = true; for (int i = 0; i < 2; ++i) { if (t[i].empty()) { tw[i] = 0; continue; } std::swap(tex[i], s_tutTex); std::swap(tw[i], s_tutW); std::swap(th[i], s_tutH); TutPaint(t[i], (int)(H * 0.62f), false); std::swap(tex[i], s_tutTex); std::swap(tw[i], s_tutW); std::swap(th[i], s_tutH); } s_tutBare = false; }
    pglUseProgram(s_tutProg); pglUniform4f(s_tutLoc, 1, 1, 1, a * a * (3 - 2 * a));
    for (int i = 0; i < 2; ++i) if (tw[i]) { glBindTexture(GL_TEXTURE_2D, tex[i]); float m = floorf(W * 0.012f), x0 = i ? W - m - tw[i] : m, y0 = floorf(H * 0.008f - th[i] * 0.22f); OvQuad(W, H, x0, y0, x0 + tw[i], y0 + th[i], 0, 1, 1, 0); }
}
/* over the game's "button settings" page: what every key or button really does, for the device in use */
static void HelpRows(std::vector<std::wstring>& v) {
    bool pad = InputStyle() != 4, p = mm.pt; auto C = [](const std::wstring& s) { return L"{" + s + L"}"; }; auto add = [&](const std::wstring& b, const wchar_t* pt, const wchar_t* en) { if (!b.empty()) v.push_back(b + L" " + (p ? pt : en)); };
    if (pad) { bool one = PadAct("use") == PadAct("short_attack"); add(PadCap("ls"), L"Andar", L"Move"); { bool m = PadAct("run") == PadAct("map"); add(PadAct("run"), m ? L"Correr; parado: minimapa" : L"Correr", m ? L"Run; standing: minimap" : L"Run"); } add(PadAct("walk"), L"Andar devagar; na beira, usar desce", L"Walk slowly; at an edge, use climbs down"); add(PadAct("jump"), L"Pular", L"Jump"); add(PadAct("crouch"), L"Abaixar e deslizar", L"Crouch and slide"); add(PadAct("attack"), L"Atacar", L"Attack");
        if (one) add(PadAct("use"), L"Pegar, usar ou ataque curto", L"Take, use or close attack"); else { add(PadAct("use"), L"Pegar e usar", L"Take and use"); add(PadAct("short_attack"), L"Ataque curto", L"Close attack"); }
        add(PadAct("aim"), L"Mira precisa", L"Precise aim"); add(PadAct("subweapon"), L"Arma secund\u00E1ria", L"Subweapon"); add(PadAct("weapon_prev") + PadAct("weapon_next"), L"Trocar de arma", L"Switch weapon"); add(PadAct("lock"), L"Travar no inimigo", L"Lock on"); add(PadAct("target_prev") + PadAct("target_next"), L"Trocar de advers\u00E1rio", L"Switch enemy"); add(PadAct("special"), L"Especial", L"Special"); add(PadAct("camera_style"), L"Trocar a c\u00E2mera", L"Camera style"); if (PadAct("run") != PadAct("map")) add(PadAct("map"), L"Minimapa", L"Minimap"); add(PadAct("shoulder"), L"Trocar de ombro", L"Switch shoulder");
        int s = InputStyle(); add(C(s == 1 ? L"Options" : s == 3 ? L"+" : L"Menu"), L"Abrir o menu", L"Open the menu"); return; }
    char h[MAX_PATH]; GetModuleFileNameA(nullptr, h, MAX_PATH); { char* s = strrchr(h, '\\'); if (s) strcpy(s, "\\mods\\host.ini"); } int walk = GetPrivateProfileIntA("Keys", "walk_key", VK_LCONTROL, h); auto K = [&](int k) { return k ? C(TutKey(k)) : std::wstring(); };
    add(L"{W}{A}{S}{D}", L"Andar", L"Move"); add(K(cfg.run_key), L"Correr", L"Run"); add(K(walk), L"Andar devagar; na beira, usar desce", L"Walk slowly; at an edge, use climbs down"); add(K(TutBind(0, VK_SPACE)), L"Pular", L"Jump"); add(K(TutBind(3, 'C')), L"Abaixar e deslizar", L"Crouch and slide"); add(K(TutBind(1, VK_LBUTTON)), L"Atacar", L"Attack"); add(K(TutBind(8, 'R')), L"Ataque curto", L"Close attack"); add(K(TutBind(9, 'E')), L"Pegar e usar", L"Take and use");
    add(K(cfg.aim_button), L"Mira precisa", L"Precise aim"); add(K(TutBind(7, 'F')), L"Arma secund\u00E1ria", L"Subweapon"); add(L"{Tab}", L"Trocar de arma", L"Switch weapon"); add(K(cfg.aim_lock_key), L"Travar no inimigo", L"Lock on"); add(K(cfg.special_key), L"Especial", L"Special"); add(L"{1}{2}{3}{4}", L"C\u00E2mera", L"Camera"); add(K(mm.key), L"Minimapa", L"Minimap"); add(L"{Enter}", L"Abrir o menu", L"Open the menu");
}
static void DrawButtonPage(int W, int H) {
    static unsigned tex[20], white; static int tw[20], th[20], n, seen = -1, seenH; static float a; static ULONGLONG lt; ULONGLONG t = GetTickCount64(); float dt = lt ? (t - lt) * 0.001f : 0; lt = t; if (dt > 0.1f) dt = 0.1f;
    a += (W > 0 && H > 0 && (MenuState() & 16) ? dt / 0.25f : -dt / 0.15f); if (a > 1) a = 1; if (a <= 0) { a = 0; return; } HudBarInit(); if (!TutShader()) return; GlKeep keep(W, H); int st = InputStyle();
    if (st != seen || H != seenH) { seen = st; seenH = H; std::vector<std::wstring> v; v.push_back(mm.pt ? L"Controles" : L"Controls"); v.push_back(st == 4 ? std::wstring(L" ") : mm.pt ? L"Para trocar os bot\u00F5es: launcher, p\u00E1gina Controle" : L"To change the buttons: launcher, page Controle"); HelpRows(v); n = min(20, (int)v.size());
        s_tutBare = true; for (int i = 0; i < n; ++i) { std::swap(tex[i], s_tutTex); std::swap(tw[i], s_tutW); std::swap(th[i], s_tutH); TutPaint(v[i], (int)(H * (i == 0 ? 1.55f : i == 1 ? 0.80f : 1.02f)), false); std::swap(tex[i], s_tutTex); std::swap(tw[i], s_tutW); std::swap(th[i], s_tutH); } s_tutBare = false; }
    if (!white) { glGenTextures(1, &white); glBindTexture(GL_TEXTURE_2D, white); unsigned px[4] = { ~0u, ~0u, ~0u, ~0u }; GLint ub = 0; glGetIntegerv(0x88EF, &ub); if (ub) pglBindBuffer(0x88EC, 0); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, px); if (ub) pglBindBuffer(0x88EC, (unsigned)ub); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST); }
    float e = a * a * (3 - 2 * a), pw = min(W * 0.94f, H * 1.36f), x0 = floorf((W - pw) / 2), x1 = x0 + pw, y0 = floorf(H * 0.10f), y1 = floorf(H * 0.95f), l = max(1.0f, floorf(H / 540.0f)); pglUseProgram(s_tutProg); glBindTexture(GL_TEXTURE_2D, white);
    pglUniform4f(s_tutLoc, 0.075f, 0.05f, 0.04f, 0.995f * e); OvQuad(W, H, x0, y0, x1, y1, 0, 0, 1, 1); pglUniform4f(s_tutLoc, 0.77f, 0.60f, 0.31f, e); OvQuad(W, H, x0, y0, x1, y0 + l, 0, 0, 1, 1); OvQuad(W, H, x0, y1 - l, x1, y1, 0, 0, 1, 1); OvQuad(W, H, x0, y0, x0 + l, y1, 0, 0, 1, 1); OvQuad(W, H, x1 - l, y0, x1, y1, 0, 0, 1, 1);
    pglUniform4f(s_tutLoc, 1, 1, 1, e); auto put = [&](int i, float x, float y) { if (!tw[i]) return; glBindTexture(GL_TEXTURE_2D, tex[i]); x = floorf(x); y = floorf(y); OvQuad(W, H, x, y, x + tw[i], y + th[i], 0, 1, 1, 0); };   /* y counts up from the bottom */
    put(0, (W - tw[0]) * 0.5f, y1 - th[0] * 0.98f); put(1, (W - tw[1]) * 0.5f, y0 - th[1] * 0.1f); int rows = (n - 2 + 1) / 2; float top = H * 0.80f, step = min(H * 0.085f, H * 0.62f / max(rows, 1));
    for (int i = 2; i < n; ++i) { int k = i - 2, c = k / rows; put(i, x0 + pw * (c ? 0.50f : 0.03f), top - step * (k % rows + 1) - th[i] * 0.2f); }
}
/* title screen: the word for the option the host adds (quit the game) */
static void DrawTitleQuit(int W, int H) {
    static int (*f)() = (int (*)())HostFn("CV64ModHost_TitleQuit"); static unsigned tex; static int tw, th; static bool failed; static float a, b; static ULONGLONG lt; ULONGLONG n = GetTickCount64(); float dt = lt ? (n - lt) * 0.001f : 0; lt = n; if (dt > 0.1f) dt = 0.1f;
    int q = f && W > 0 && H > 0 ? f() : 0; a += q ? dt / 0.5f : -dt / 0.2f; if (a > 1) a = 1; if (a <= 0) { a = 0; return; } b += (q == 2 ? dt : -dt) / 0.12f; b = b < 0 ? 0 : b > 1 ? 1 : b; if (failed) return; HudBarInit(); if (!TutShader()) return; GlKeep keep(W, H);
    if (!tex) { const CapPic* p = CapPicture(mm.pt ? L"sair_pt" : L"sair_en"); if (!p) { failed = true; return; } GLint ub = 0, al = 4, rl = 0; glGetIntegerv(0x88EF, &ub); glGetIntegerv(GL_UNPACK_ALIGNMENT, &al); glGetIntegerv(0x0CF2, &rl); if (ub) pglBindBuffer(0x88EC, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(0x0CF2, 0);
        glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p->w, p->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, p->px); static void (APIENTRY *mip)(GLenum) = (void (APIENTRY *)(GLenum))wglGetProcAddress("glGenerateMipmap"); if (mip) mip(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F); glPixelStorei(GL_UNPACK_ALIGNMENT, al); glPixelStorei(0x0CF2, rl); if (ub) pglBindBuffer(0x88EC, (unsigned)ub); tw = p->w; th = p->h; }
    glBindTexture(GL_TEXTURE_2D, tex); pglUseProgram(s_tutProg); pglUniform4f(s_tutLoc, 0.36f + 0.34f * b, 0, 0, a * a * (3 - 2 * a)); float h = H * 0.050f, w = h * tw / th * (W * 0.75f / H), x = W * 0.497f - w / 2, y = H * (1 - 0.865f) - h / 2; OvQuad(W, H, x, y, x + w, y + h, 0, 1, 1, 0);
}
