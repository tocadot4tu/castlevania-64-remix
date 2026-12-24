/* Carrie's special: right hand to her heart, she rises off the ground; an aura is born there and wraps her whole body,
 * gathers back into her heart and explodes. (The earlier laser version is in restore_points/2026-12-22_carrie-laser.)
 * Poses solved offline from her skeleton. The light is drawn over the picture with OpenGL. */
/* the standing pose the scene is built on: the idle animation may be anywhere when it starts */
struct CarrieBase { int node, a[3]; };
static const CarrieBase CBASE[] = { { 1, { 0, 0, -32643 } }, { 2, { 0, 0, 16480 } }, { 3, { -7296, -944, -31920 } }, { 4, { 0, 0, -1948 } }, { 5, { 0, -1280, 0 } }, { 8, { 7296, 944, -31920 } }, { 9, { 0, 0, -1948 } },
    { 10, { 0, 1280, 0 } }, { 13, { 1811, -857, -220 } }, { 14, { 0, 0, 1366 } }, { 15, { -1414, -2748, -17510 } }, { 16, { -1811, 857, -220 } }, { 17, { 0, 0, 1366 } }, { 18, { 1414, 2748, -17510 } } };
static int CarrieBaseAng(int node, int ax, int cur) { for (const CarrieBase& b : CBASE) if (b.node == node) return cur + (int16_t)(b.a[ax] - cur); return cur; }
struct CarrieKey { float t; float body[6]; int r, l; float legs; };  /* body: spine lean, spine turn, head nod, head turn */
enum { CA_REST, CA_HEART }; enum { CL_REST, CL_HOLD, CL_OPEN, CL_WIDE, CL_HEART };
static const float C_PULL_T = 7.6f, C_FIRE_T = 9.6f;   /* everything is drawn into her; she holds it; it explodes */
static const float CARM_R[2][6] = {   /* 8:0 8:1 8:2 9:2 10:1 10:2 */
    { 0, 0, 0, 0, 0, 0 }, { -88.2f, 7.7f, -13.5f, -115.0f, -14.4f, -12.6f } };
static const float CARM_L[5][6] = {   /* holding on to her dress; floating open at her side; held out, gracefully, level with her shoulder */
    { 0, 0, 0, 0, 0, 0 }, { 47.9f, -11.5f, 13.1f, -71.3f, 33.3f, 15.7f }, { 9.5f, -31.6f, 25.8f, -40.0f, 5.2f, 0.9f }, { -31.3f, -51.7f, 27.1f, -56.3f, 39.4f, 14.2f }, { 84.9f, -7.1f, -16.1f, -99.0f, 12.7f, -21.8f } };   /* last: over the right hand, on her heart */
static const CarrieKey CKEYS[] = {    /* legs: 0 standing, 1 floating */
    { 0.6f,  {  0,   0,   0,   0 }, CA_REST,  CL_REST, 0 },
    { 2.0f,  {  5,   0,  18,   4 }, CA_HEART, CL_HEART, 0 },       /* both hands find her heart, head bowed */
    { 3.4f,  {  8,   0,  28,   5 }, CA_HEART, CL_HEART, 0 },
    { 4.9f,  { -2,   0,  14,   0 }, CA_HEART, CL_HEART, 1 },       /* she rises, both hands on it */
    { 6.4f,  { -8,   0, -22,   0 }, CA_HEART, CL_HEART, 1 },       /* face up into the light */
    { 7.5f,  { -8,   0, -22,   0 }, CA_HEART, CL_HEART, 1 },
    { 8.9f,  { 15,   0,  26,   0 }, CA_HEART, CL_HEART, 1.5f },    /* she closes over it as it pours into her */
    { 9.56f, { 19,   0,  32,   0 }, CA_HEART, CL_HEART, 1.7f },
    { 9.72f, { -14,  0, -30,   0 }, CA_HEART, CL_WIDE, 0.7f },    /* and it bursts out of her */
    { 11.6f, { -6,   6,  -6,  24 }, CA_HEART, CL_WIDE, 0.9f },
    { 13.2f, {  2,   0,   8,   0 }, CA_HEART, CL_OPEN, 0.9f },    /* coming down softly */
    { 14.2f, {  6,   0,  20,   4 }, CA_HEART, CL_HOLD, 0 },
};
struct CarrieCam { float t, yaw, dist, h, look, shift, fov; };   /* yaw from her face; negative = her right side */
static const CarrieCam CCAMS[] = {    /* heights are relative to her, wherever she floats */
    { 2.1f,   26, 15.0f, 8.6f,  9.0f, 0, 50 },
    { 3.39f,   2,  9.5f, 9.2f, 10.0f, 0, 50 },     /* close: the hand, the bowed head */
    { 3.395f,-40, 11.0f, 1.7f,  1.2f, 0, 50 },     /* cut: her feet leave the ground */
    { 4.75f, -30, 13.0f, 1.5f,  1.6f, 0, 50 },
    { 4.755f,-38, 27.0f, 1.8f,  4.5f, 0, 56 },     /* cut: far and low, she goes up in the aura */
    { 6.4f,  -20, 24.0f, 2.5f,  6.5f, 0, 54 },
    { 7.6f,    0, 18.0f, 3.5f,  8.0f, 0, 54 },
    { 9.0f,    8, 17.0f, 5.0f,  8.4f, 0, 54 },     /* it all pours into her */
    { 9.58f,   9, 11.5f, 7.0f,  8.6f, 0, 50 },     /* closer, holding her breath */
    { 10.3f,   3, 35.0f, 3.0f,  6.5f, 0, 60 },     /* thrown back by the blast */
    { 12.1f,  14, 38.0f, 4.0f,  6.0f, 0, 60 },
    { 13.4f,  22, 22.0f, 7.0f,  7.5f, 0, 54 },
    { 14.5f,  25, 13.5f, 9.0f,  9.2f, 0, 50 },
};
static float CSm(float x);
/* how high she floats (world units; she is about 12 tall), with a slow drift */
static float CarrieLift(float t) {
    float u = CSm((t - 3.6f) / 3.2f), d = CSm((t - 11.8f) / 2.4f), k = u * (1 - d);
    float kick = t > C_FIRE_T ? 1.5f * (1 - expf(-(t - C_FIRE_T) * 5.0f)) : 0;
    return k * (11.0f + kick + 1.0f * sinf(t * 1.75f) + 0.3f * sinf(t * 2.9f)); }
/* same thing in her model's units, downwards */
static float CarrieDrop(float t) { return -10.0f * CarrieLift(t); }
static float C01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float CSm(float x) { x = C01(x); return x * x * (3 - 2 * x); }
static const float CBEATS[] = { 2.1f, 3.0f, 3.8f, 4.5f, 5.2f, 5.8f, 6.35f, 6.85f, 7.25f, 7.6f, 7.9f, 8.15f, 8.4f, 9.2f };
static float CarrieBeat(float t) { float b = 0; for (float q : CBEATS) for (int k = 0; k < 2; ++k) { float d = t - q - k * 0.16f; if (d >= 0) b += (k ? 0.6f : 1.0f) * expf(-d * 7.0f) * C01(d / 0.03f); } return b > 1.3f ? 1.3f : b; }
/* degrees added to the standing pose */
static float CarrieDeg(int node, int ax, float t) {
    const int n = sizeof(CKEYS) / sizeof(CKEYS[0]);
    auto val = [&](const CarrieKey& k) -> float {
        if (node == 1) return ax == 2 ? k.body[0] : ax == 0 ? k.body[1] : 0;
        if (node == 2) return ax == 2 ? k.body[2] : ax == 1 ? k.body[3] : 0;
        const float* a = node >= 8 && node <= 10 ? CARM_R[k.r] : node >= 3 && node <= 5 ? CARM_L[k.l] : nullptr;
        if (a) { int j = node >= 8 ? node - 8 : node - 3; if (j == 0) return a[ax]; if (j == 1) return ax == 2 ? a[3] : 0; return ax == 1 ? a[4] : ax == 2 ? a[5] : 0; }
        if (ax != 2) return 0;
        switch (node) { case 13: return -26 * k.legs; case 14: return 52 * k.legs; case 15: return 38 * k.legs;
                        case 16: return 4 * k.legs; case 17: return 14 * k.legs; case 18: return 42 * k.legs; }
        return 0; };
    float v;
    if (t <= CKEYS[0].t) v = val(CKEYS[0]); else if (t >= CKEYS[n - 1].t) v = val(CKEYS[n - 1]);
    else { int i = 0; while (t > CKEYS[i + 1].t) ++i; float a = val(CKEYS[i]), b = val(CKEYS[i + 1]); v = a + (b - a) * CSm((t - CKEYS[i].t) / (CKEYS[i + 1].t - CKEYS[i].t)); }
    /* life: breathing, a drift in the air, a shiver while the light builds, the shock as it goes */
    float air = C01(CarrieLift(t) / 7.0f), hold = CSm((t - 7.6f) / 1.6f) * C01((C_FIRE_T - t) / 0.1f), fire = t > C_FIRE_T ? expf(-(t - C_FIRE_T) * 1.8f) : 0;
    if (ax == 2) {
        if (node == 1) v += 1.3f * sinf(t * 2.9f) + air * 3.0f * sinf(t * 1.75f - 0.7f) + 0.8f * hold * sinf(t * 57.0f) + 1.4f * fire * sinf(t * 71.0f);
        if (node == 2) v += 1.0f * sinf(t * 2.9f + 0.6f) + 0.8f * hold * sinf(t * 49.0f);
        if (node == 3 || node == 4) v += air * 2.5f * sinf(t * 1.7f + node) + 1.2f * hold * sinf(t * 53.0f) + 2.0f * fire * sinf(t * 63.0f);
        if (node == 13 || node == 16) v += air * 3.0f * sinf(t * 1.9f + node); if (node == 14 || node == 17) v += air * 4.0f * sinf(t * 1.6f + node); }
    return v;
}
static CarrieCam CarrieCamAt(float t) {
    const int n = sizeof(CCAMS) / sizeof(CCAMS[0]);
    if (t <= CCAMS[0].t) return CCAMS[0]; if (t >= CCAMS[n - 1].t) return CCAMS[n - 1];
    int i = 0; while (t > CCAMS[i + 1].t) ++i;
    /* a curve through the keys that keeps moving at each one (no stop and go); keys closer than 10 ms are a cut */
    float h = CCAMS[i + 1].t - CCAMS[i].t, k = (t - CCAMS[i].t) / h, k2 = k * k, k3 = k2 * k; CarrieCam o = CCAMS[i]; o.t = t;
    auto fld = [](const CarrieCam& c, int f) { return (&c.yaw)[f]; };
    auto slope = [&](int j, int f) { return (fld(CCAMS[j + 1], f) - fld(CCAMS[j], f)) / (CCAMS[j + 1].t - CCAMS[j].t); };
    auto cut = [&](int j) { return j < 0 || j + 1 >= n || CCAMS[j + 1].t - CCAMS[j].t < 0.01f; };
    for (int f = 0; f < 6; ++f) {
        auto tang = [&](int j) -> float { if (j == 0 || j == n - 1) return 0; bool l = cut(j - 1), r = cut(j); if (l || r) return slope(l ? j : j - 1, f) * 0.6f;
            float a = slope(j - 1, f), b = slope(j, f); return a * b <= 0 ? 0 : 2 * a * b / (a + b); };
        (&o.yaw)[f] = (2 * k3 - 3 * k2 + 1) * fld(CCAMS[i], f) + (k3 - 2 * k2 + k) * h * tang(i) + (3 * k2 - 2 * k3) * fld(CCAMS[i + 1], f) + (k3 - k2) * h * tang(i + 1); }
    return o;
}
/* ---- light, drawn by the frame callback ---- */
struct CarrieFx { bool on; float t, out, sc; float feet[3], heart[3], hand[3], dir[3]; float fov; bool rein; float lift, tb, cross, back; };
static CarrieFx s_cfx;
static unsigned s_cfProg, s_cfVao, s_cfVbo; static int s_cfOk;
static float s_cfV[9 * 6 * 6500]; static int s_cfN;
static bool CfInit() {
    if (s_cfOk) return s_cfOk > 0;
    if (!pglCreateShader) HudBarInit();
    s_cfOk = -1; if (!pglCreateShader || !pglGetProgramiv || !pglBlendEquation) { api->Log("free_camera", "carrie light: no OpenGL shaders"); return false; }
    const char* g = (const char*)glGetString(0x8B8C); int a = 1, b = 10; if (g) sscanf(g, "%d.%d", &a, &b); bool m = a * 100 + b >= 140;
    const char* vs[2] = { m ? "#version 140\n#define A in\n#define V out\n" : "#version 110\n#define A attribute\n#define V varying\n",
        "A vec2 aPos; A vec2 aUV; A vec4 aCol; A float aType; V vec2 uv; V vec4 col; V float ty;\n"
        "void main(){ uv=aUV; col=aCol; ty=aType; gl_Position=vec4(aPos,0.0,1.0); }\n" };
    const char* fs[2] = { m ? "#version 140\n#define V in\n#define TX texture\nout vec4 oC;\n" : "#version 110\n#define V varying\n#define TX texture2D\n#define oC gl_FragColor\n",
        "V vec2 uv; V vec4 col; V float ty; uniform sampler2D uTex; uniform vec2 uSize;\n"
        "float sg(float y,float y0,float y1,float a,float b){ return mix(a,b,smoothstep(0.0,1.0,clamp((y-y0)/(y1-y0),0.0,1.0))); }\n"
        "float cap(vec2 p,vec2 a,vec2 b,float r0,float r1){ vec2 d=b-a; float h=clamp(dot(p-a,d)/dot(d,d),0.0,1.0); return mix(r0,r1,h)-length(p-a-d*h); }\n"
        "float hh(vec2 p){ p=mod(p,289.0); return fract(sin(p.x*12.9898+p.y*78.233)*43758.5453); }\n"
        "float ns(vec2 p){ vec2 i=floor(p), f=fract(p); f=f*f*(3.0-2.0*f); return mix(mix(hh(i),hh(i+vec2(1.0,0.0)),f.x),mix(hh(i+vec2(0.0,1.0)),hh(i+vec2(1.0,1.0)),f.x),f.y); }\n"
        "vec3 fire(float h){ h=clamp(h,0.0,1.5); return vec3(1.15*smoothstep(-0.05,0.50,h),0.88*pow(smoothstep(0.08,1.20,h),1.25),0.75*smoothstep(0.65,1.50,h)); }\n"
        "float bk(){ vec2 q=gl_FragCoord.xy/uSize, d=2.0/uSize; vec3 b=max(max(TX(uTex,q+vec2(d.x,0.0)).rgb,TX(uTex,q-vec2(d.x,0.0)).rgb),max(TX(uTex,q+vec2(0.0,d.y)).rgb,TX(uTex,q-vec2(0.0,d.y)).rgb)); return 1.0-smoothstep(0.03,0.12,max(b.r,max(b.g,b.b))); }\n"   /* 1 where nothing stands in front */
        "float crs(vec2 p,vec2 g){ vec2 q=p-vec2(0.0,64.0), a=abs(q); float L=max((q.y>0.0?86.0:126.0)*g.x,1.0), A=max(72.0*g.y,1.0);\n"   /* gothic cross: >0 inside, flared pointed ends */
        "  float nv=min(a.y/L,1.0), nh=min(a.x/A,1.0); float hv=12.0+6.0*nv*nv*nv*nv, hh2=8.5+7.5*nh*nh*nh*nh;\n"
        "  return max(max(min(hv-a.x,L-a.y-a.x*0.45),min(hh2-a.y,A-a.x-a.y*0.45)),(24.0*g.y-a.x-a.y)*0.7); }\n"
        "void main(){ vec3 c; float oa=1.0; float y=abs(uv.y);\n"
        " if(ty<-100.0){ float T=-ty-110.0; float e=(uv.y+1.0)*0.5;\n"                                    /* fire aura: tongues licking up from behind him */
        "  float n=ns(vec2(uv.x*4.0+3.0,uv.y*1.3-T*2.2))*0.5+ns(vec2(uv.x*9.0,uv.y*2.6-T*4.4+9.0))*0.32+ns(vec2(uv.x*21.0,uv.y*6.0-T*7.5))*0.18;\n"
        "  float w=uv.y<-0.45?0.50*sqrt(max(0.0,1.0-pow((uv.y+0.45)/0.50,2.0))):0.50*pow(max(0.0,1.0-(uv.y+0.45)/1.42),0.62);\n"
        "  float sway=(ns(vec2(uv.y*2.0-T*2.0,T*0.5))-0.5)*0.30*e; float d=abs(uv.x+sway)/max(w,0.001); float f=1.0-d+(n-0.5)*(0.5+2.6*e);\n"
        "  float h=f*0.80+(n-0.5)*1.5*(0.5+0.6*e); float in1=smoothstep(-0.02,0.22,f); float halo=exp(-max(0.0,d-0.8)*2.2)*(1.0-smoothstep(0.5,1.0,abs(uv.x)))*(1.0-smoothstep(0.4,1.0,y))*0.22;\n"
        "  float b=bk(); c=(fire(h*(1.15-0.45*e)+0.06)*in1+vec3(1.0,0.35,0.06)*halo)*col.a*(b+(1.0-b)*0.05)*smoothstep(-1.0,-0.85,uv.y)*(1.0-smoothstep(0.75,1.0,uv.y)); }\n"
        " else if(ty<-5.0){ float T=-ty-10.0; vec2 p=uv*vec2(100.0,150.0)+vec2(0.0,45.0);\n"               /* the cross of fire: one body, flames rising from every edge */
        "  float n1=ns(vec2(p.x*0.11+3.0,p.y*0.035-T*1.7)), n2=ns(vec2(p.x*0.26,p.y*0.09-T*3.6+9.0)), n3=ns(vec2(p.x*0.60,p.y*0.22-T*6.0)); float n=n1*0.48+n2*0.34+n3*0.18;\n"
        "  float s0=crs(p,col.rg), v=s0; float A=72.0*col.g, L=86.0*col.r;\n"
        "  float h=p.y-66.0; float px=p.x+((n1-0.5)*0.55+(n2-0.5)*0.45)*max(h,0.0);\n"                       /* flames standing on the arms */
        "  float H=9.0+50.0*smoothstep(0.30,0.80,ns(vec2(px*0.105+20.0,h*0.030-T*1.9))*0.6+ns(vec2(px*0.23,h*0.05-T*3.1+7.0))*0.4);\n"
        "  if(col.g>0.05) v=max(v,min(min((1.0-h/H)*11.0,A-abs(px)+3.0),(p.y-55.0)*1.5));\n"
        "  h=p.y-(52.0+L); px=p.x+((n1-0.5)*0.8+(n2-0.5)*0.5)*max(h,0.0); H=16.0+42.0*smoothstep(0.25,0.75,ns(vec2(px*0.09+50.0,h*0.03-T*2.1)));\n"   /* and on the top */
        "  v=max(v,min(min((1.0-h/H)*11.0,17.0*(1.0-0.55*clamp(h/H,0.0,1.0))-abs(px)),(p.y-(44.0+L))*0.7));\n"
        "  v+=(n-0.5)*9.0; float ht=v/12.0*(0.45+1.15*n)*col.b; float body=smoothstep(-0.6,1.6,v);\n"
        "  float core=smoothstep(4.0,11.0,s0+(n-0.5)*9.0); c=fire(ht)*body+vec3(0.28,0.30,0.22)*core;\n"
        "  float eg=(1.0-smoothstep(0.80,1.0,abs(uv.x)))*(1.0-smoothstep(0.85,1.0,y)); c+=vec3(1.0,0.32,0.05)*exp(min(s0,0.0)/15.0)*0.30*eg*(1.0-body*0.7); c*=col.a*bk(); }\n"
        " else"
        " if(ty>9.5&&ty<50.0){ float T=ty-10.0; float e=(uv.y+1.0)*0.5;\n"                                                         /* aura: flame-like light around a body, rim bright, inside clear */
        "  float n=ns(vec2(uv.x*5.0+3.0,uv.y*1.5-T*2.4))*0.55+ns(vec2(uv.x*11.0,uv.y*2.8-T*4.6+9.0))*0.45;\n"
        "  float m=ns(vec2(uv.x*15.0+uv.y,uv.y*1.7-T*5.0+40.0));\n"
        "  float w=uv.y<-0.30?0.46*sqrt(max(0.0,1.0-pow((uv.y+0.30)/0.62,2.0))):0.46*pow(max(0.0,1.0-(uv.y+0.30)/1.30),0.50);\n"
        "  float d=abs(uv.x)/max(w,0.001); float f=1.0-d+(n-0.52)*(0.55+2.1*e*e);\n"
        "  float in1=smoothstep(-0.05,0.30,f); float rim=in1*exp(-max(0.0,f)*2.6); float tong=smoothstep(0.42,0.86,m)*in1*exp(-max(0.0,f)*1.3);\n"
        "  float hot=in1*exp(-abs(f-0.14)*7.0)*smoothstep(0.40,0.80,m*0.6+n*0.5);\n"
        "  float halo=exp(-max(0.0,d-0.9)*2.4)*(1.0-smoothstep(0.55,1.0,abs(uv.x)))*(1.0-smoothstep(0.35,0.95,abs(uv.y)))*0.30;\n"
        "  float top=1.0-smoothstep(0.55,1.0,uv.y); c=(col.rgb*(rim*0.95+tong*0.85+in1*0.07+halo)+vec3(0.75,0.88,1.0)*hot*0.65)*col.a*smoothstep(-1.0,-0.80,uv.y)*top; }\n"
        " else if(ty>8.5&&ty<9.5){ float e=0.42*(1.0-uv.x*uv.x)*(1.0+0.35*uv.x); float a=1.0-smoothstep(e*0.75,e+0.02,y); c=(col.rgb*(0.55+0.45*uv.x)+vec3(0.35)*exp(-y*30.0)*0.6)*a*col.a; }\n"   /* petal */
        " else if(ty>7.5&&ty<8.5){ float x=abs(uv.x), r=length(uv); float q=exp(-x*34.0)*pow(max(0.0,1.0-y),3.0)+exp(-y*34.0)*pow(max(0.0,1.0-x),3.0); c=(col.rgb*(q*0.8+exp(-r*r*18.0)*0.5)+vec3(1.0)*(q*q*0.5+exp(-r*r*160.0)))*col.a; }\n"   /* four-pointed star */
        " else if(ty>6.5&&ty<7.5){ float g=(uv.y+1.0)*0.5; float k=max(0.0,1.0-uv.x*uv.x); float n=ns(vec2(uv.x*7.0+col.a*9.0,g*2.5))*0.6+0.55; float l=smoothstep(0.0,0.05,g);\n"  /* veil: a crisp edge, light fading away from it */
        "  c=(col.rgb*l*pow(1.0-g,2.4)*n+vec3(1.0,0.97,1.0)*l*exp(-g*26.0)*0.55)*pow(k,1.5)*floor(col.a)*0.01; }\n"
        " else if(ty>110.0){ vec2 q=gl_FragCoord.xy/uSize; vec3 b=TX(uTex,q).rgb; float m=smoothstep(0.02,0.08,max(b.r,max(b.g,b.b))); float e=0.0, g=0.0; float px=uSize.y/1080.0;\n"   /* the magic held inside her: light in her body and round its outline */
        "  for(int i=0;i<12;i++){ float a=float(i)*0.5236; vec2 d=vec2(cos(a),sin(a))*px/uSize; vec3 u=TX(uTex,q+d*7.0).rgb; vec3 v=TX(uTex,q+d*20.0).rgb; e+=smoothstep(0.02,0.08,max(u.r,max(u.g,u.b))); g+=smoothstep(0.02,0.08,max(v.r,max(v.g,v.b))); } e/=12.0; g/=12.0;\n"
        "  float T=ty-120.0; float n=ns(q*vec2(26.0,18.0)+vec2(0.0,-T*3.0))*0.6+ns(q*vec2(60.0,40.0)-vec2(T*2.0,T*5.0))*0.4; float vein=1.0-smoothstep(0.0,0.10,abs(n-0.5));\n"
        "  float edge=m*(1.0-e)*2.2; c=(col.rgb*(m*(0.22+0.95*n*n)+(1.0-m)*(e*0.9+g*0.45))+vec3(1.0,0.96,1.0)*(m*vein*0.10+m*smoothstep(0.62,0.90,n)*0.45+edge*0.8+(1.0-m)*e*0.35))*col.a; }\n"
        " else if(ty>50.0){ float T=ty-60.0; float r=length(uv); float n=ns(uv*4.5+vec2(T*1.5,-T))*0.6+ns(uv*11.0-vec2(T*2.0,T*3.0))*0.4;\n"  /* the exploding sphere */
        "  float R=0.90+0.07*(n-0.5); float in1=1.0-smoothstep(R-0.02,R,r); float fr=pow(min(1.0,r/R),5.0);\n"
        "  c=(col.rgb*(fr*(0.7+0.8*n)+0.10+0.75*smoothstep(0.48,0.82,n)*r*r)+vec3(0.9,0.95,1.0)*pow(fr,3.0)*0.8)*in1*col.a+col.rgb*col.a*0.35*(1.0-in1)*(1.0-smoothstep(R,1.0,r)); }\n"
        " else if(ty<0.5){ float r=length(uv); float k=max(0.0,1.0-r); c=col.rgb*k*k*k+vec3(1.0)*col.a*smoothstep(0.30,0.0,r); }\n"             /* soft light */
        " else if(ty<1.5){ float vy=uv.y/col.a; y=abs(vy); float sd=vy>0.0?7.0:23.0;\n"                                                    /* laser: a boiling edge, a blazing body, streaks racing along it */
        "  float R=0.50+0.055*(ns(vec2(uv.x*0.45,sd))-0.5)+0.05*(ns(vec2(uv.x*1.3,sd+5.0))-0.5);\n"
        "  float r=y/R; float in1=1.0-smoothstep(0.94,1.02,r); float st=ns(vec2(uv.x*0.10,vy*17.0))*0.6+ns(vec2(uv.x*0.22,vy*41.0+3.0))*0.4;\n"
        "  float hot=1.0-smoothstep(0.24,0.80,r+0.55*(st-0.5)); float rim=smoothstep(0.80,0.95,r)*in1;\n"
        "  vec3 body=mix(col.rgb*(0.75+0.7*st),vec3(1.0),hot); body+=vec3(0.25,0.55,0.8)*rim*0.6;\n"
        "  float halo=exp(-max(0.0,y-R)*9.0)*(1.0-y)*0.75; c=body*in1+col.rgb*halo*(1.0-in1); }\n"
        " else if(ty<2.5) c=col.rgb*col.a;\n"
        " else if(ty<3.5){ float r=length(uv); c=col.rgb*col.a*(1.0-smoothstep(0.0,0.10,abs(r-0.86)))+col.rgb*col.a*0.25*smoothstep(0.3,0.86,r)*(1.0-step(0.86,r)); }\n" /* ring */
        " else if(ty>4.5){ float k=max(0.0,1.0-abs(uv.x)); c=(col.rgb*(1.0-y)*(1.0-y)+vec3(col.a)*(1.0-smoothstep(0.1,0.35,y)))*sqrt(k); }\n"   /* line */
        " else { float k=max(0.0,1.0-abs(uv.x)); c=(col.rgb*exp(-y*7.0)+vec3(1.0)*exp(-y*26.0))*k*k*k*col.a; }\n"                           /* streak */
        " oC=vec4(c,oa); }\n" };
    unsigned v = pglCreateShader(0x8B31), f = pglCreateShader(0x8B30); int ok = 0;
    pglShaderSource(v, 2, vs, nullptr); pglCompileShader(v); pglGetShaderiv(v, 0x8B81, &ok); if (!ok) { api->Log("free_camera", "carrie light: vertex shader failed"); return false; }
    pglShaderSource(f, 2, fs, nullptr); pglCompileShader(f); pglGetShaderiv(f, 0x8B81, &ok); if (!ok) { api->Log("free_camera", "carrie light: fragment shader failed"); return false; }
    s_cfProg = pglCreateProgram(); pglAttachShader(s_cfProg, v); pglAttachShader(s_cfProg, f);
    pglBindAttribLocation(s_cfProg, 0, "aPos"); pglBindAttribLocation(s_cfProg, 1, "aUV"); pglBindAttribLocation(s_cfProg, 2, "aCol"); pglBindAttribLocation(s_cfProg, 3, "aType");
    pglLinkProgram(s_cfProg); pglGetProgramiv(s_cfProg, 0x8B82, &ok); if (!ok) { api->Log("free_camera", "carrie light: link failed"); return false; }
    GLint pv = 0, pb = 0; glGetIntegerv(0x85B5, &pv); glGetIntegerv(0x8894, &pb);
    pglGenVertexArrays(1, &s_cfVao); pglGenBuffers(1, &s_cfVbo); pglBindVertexArray(s_cfVao); pglBindBuffer(0x8892, s_cfVbo);
    const int sz[4] = { 2, 2, 4, 1 }; int o = 0;
    for (int i = 0; i < 4; ++i) { pglEnableVertexAttribArray(i); pglVertexAttribPointer(i, sz[i], GL_FLOAT, 0, 36, (void*)(size_t)(o * 4)); o += sz[i]; }
    pglBindVertexArray((unsigned)pv); pglBindBuffer(0x8892, (unsigned)pb);
    api->Log("free_camera", "carrie light: shaders ready"); s_cfOk = 1; return true;
}
static float s_cE[3], s_cF[3], s_cR[3], s_cU[3], s_cK, s_cAsp;   /* the game camera of this frame */
static void CfVert(float x, float y, float u, float v, const float* c, float type) {
    if (s_cfN + 1 > (int)(sizeof(s_cfV) / 36)) return;
    float* q = s_cfV + 9 * s_cfN++; q[0] = x; q[1] = y; q[2] = u; q[3] = v; q[4] = c[0]; q[5] = c[1]; q[6] = c[2]; q[7] = c[3]; q[8] = type; }
static void CfQuad(const float p[4][2], const float uv[4][2], const float* c, float type) {
    static const int id[6] = { 0, 1, 2, 2, 1, 3 }; for (int i : id) CfVert(p[i][0], p[i][1], uv[i][0], uv[i][1], c, type); }
static bool CfProj(const float* w, float* o) {   /* o: ndc x, y, depth */
    float d[3] = { w[0] - s_cE[0], w[1] - s_cE[1], w[2] - s_cE[2] };
    float z = d[0] * s_cF[0] + d[1] * s_cF[1] + d[2] * s_cF[2]; o[2] = z; if (z < 0.3f) return false;
    o[0] = (d[0] * s_cR[0] + d[1] * s_cR[1] + d[2] * s_cR[2]) / z * s_cK / cfg.carrie_aspect; o[1] = (d[0] * s_cU[0] + d[1] * s_cU[1] + d[2] * s_cU[2]) / z * s_cK; return true; }
static const float CUV[4][2] = { {-1,-1}, {1,-1}, {-1,1}, {1,1} };
static void CfGlow(const float* w, float rad, float r, float g, float b, float core, float stretch = 1.0f, float type = 0.0f) {
    float s[3]; if (rad <= 0 || !CfProj(w, s)) return; float ry = rad / s[2] * s_cK, rx = ry * stretch / s_cAsp;
    float p[4][2]; for (int i = 0; i < 4; ++i) { p[i][0] = s[0] + CUV[i][0] * rx; p[i][1] = s[1] + CUV[i][1] * ry; }
    float c[4] = { r, g, b, core }; CfQuad(p, CUV, c, type); }
static void CfPlane(const float* o, const float* a, const float* b, float rad, float r, float g, float bl, float al, float type) {
    float c[4] = { r, g, bl, al }; const int G = 6;   /* small cells: the perspective stays right */
    for (int j = 0; j < G * G; ++j) { float p[4][2], uv[4][2]; bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) { float w[3], s[3]; uv[i][0] = 2.0f * (j % G + (i & 1)) / G - 1; uv[i][1] = 2.0f * (j / G + (i >> 1)) / G - 1;
            for (int k = 0; k < 3; ++k) w[k] = o[k] + rad * (a[k] * uv[i][0] + b[k] * uv[i][1]); ok = CfProj(w, s); p[i][0] = s[0]; p[i][1] = s[1]; }
        if (ok) CfQuad(p, uv, c, type); } }
static void CfLine(const float* w0, const float* w1, float hw, float r, float g, float b, float core, bool taper) {
    float a[3], e[3]; if (!CfProj(w0, a) || !CfProj(w1, e)) return;
    float dx = (e[0] - a[0]) * s_cAsp, dy = e[1] - a[1], l = sqrtf(dx * dx + dy * dy); if (l < 1e-5f) return;
    float n[2] = { -dy / l / s_cAsp, dx / l }, wa = hw / a[2] * s_cK, wb = hw / e[2] * s_cK; if (wa > 0.010f) wa = 0.010f; if (wb > 0.010f) wb = 0.010f; float u = taper ? 1.0f : 0.0f;
    float p[4][2] = { { a[0] - n[0] * wa, a[1] - n[1] * wa }, { a[0] + n[0] * wa, a[1] + n[1] * wa }, { e[0] - n[0] * wb, e[1] - n[1] * wb }, { e[0] + n[0] * wb, e[1] + n[1] * wb } };
    float uv[4][2] = { { -u, -1 }, { -u, 1 }, { u, -1 }, { u, 1 } }, c[4] = { r, g, b, core }; CfQuad(p, uv, c, 5); }
/* a veil of light on an orbit round w: r radius, y height, a0..a0+span its arc, wide its breadth, up how much it stands */
static void CfVeil(const float* w, float r, float y, float tiltx, float tiltz, float a0, float span, float wide, float up, const float* rgb, float al, int seed) {
    int pa = (int)(al * 100); if (pa < 1) return; const int N = 34; float c[4] = { rgb[0], rgb[1], rgb[2], pa + (seed % 10) * 0.1f }; float pv[2][2]; bool have = false; float pu = 0;
    for (int i = 0; i <= N; ++i) { float q = (float)i / N, an = a0 + span * q, sw = wide * (0.35f + 0.65f * sinf(3.1416f * q)), cur[2][2]; bool ok = true;
        for (int e = 0; e < 2 && ok; ++e) { float rr = r * (1 + 0.12f * sinf(an * 2 + seed)) - e * sw * (1 - up), sx = sinf(an), cz = cosf(an), o[3], g[3] = { w[0] + rr * sx, w[1] + y + r * (tiltx * sx + tiltz * cz) + e * sw * up, w[2] + rr * cz }; ok = CfProj(g, o); cur[e][0] = o[0]; cur[e][1] = o[1]; }
        float u = 2 * q - 1; if (ok && have) { float p[4][2] = { { pv[0][0], pv[0][1] }, { pv[1][0], pv[1][1] }, { cur[0][0], cur[0][1] }, { cur[1][0], cur[1][1] } }, uv[4][2] = { { pu, -1 }, { pu, 1 }, { u, -1 }, { u, 1 } }; CfQuad(p, uv, c, 7); }
        have = ok; pu = u; memcpy(pv, cur, sizeof(cur)); } }
static void CfPetal(const float* w, float sz, float a, float b, float r, float g, float bl, float al) {
    float ax[3] = { cosf(a) * cosf(b), sinf(b), sinf(a) * cosf(b) }, bx[3] = { -sinf(a), 0.35f * cosf(a * 1.7f), cosf(a) }, p[4][2];
    for (int i = 0; i < 4; ++i) { float g3[3], o[3]; for (int k = 0; k < 3; ++k) g3[k] = w[k] + sz * (ax[k] * CUV[i][0] + bx[k] * CUV[i][1]); if (!CfProj(g3, o)) return; p[i][0] = o[0]; p[i][1] = o[1]; }
    float o2[3]; if (!CfProj(w, o2)) return; al *= C01((o2[2] - 7) / 4); if (al < 0.01f) return; float c[4] = { r, g, bl, al }; CfQuad(p, CUV, c, 9); }
static float CHash(int i, int k) { float x = sinf(i * 127.1f + k * 311.7f) * 43758.547f; return x - floorf(x); }
/* ---- Reinhardt: the holy fire. An aura of flame behind him, then a blazing gothic cross ---- */
static void ReinScene(const CarrieFx& f, int /*width*/) {
    const float t = f.t, o = f.out, a1 = t - f.tb, X[3] = { 1, 0, 0 }, Z[3] = { 0, 0, 1 };
    const float feet[3] = { f.feet[0], f.feet[1] + f.lift, f.feet[2] }, chest[3] = { feet[0], feet[1] + 11.0f, feet[2] };
    float bx = f.feet[0] - s_cE[0], bz = f.feet[2] - s_cE[2], away = sqrtf(bx * bx + bz * bz); if (away < 0.01f) { bz = 1; away = 1; } bx /= away; bz /= away;
    const float side[3] = { s_cR[0], 0, s_cR[2] };
    auto plate = [&](const float* c, float hx, float hy, const float* col, float type) { const int GX = 8, GY = 10;   /* an upright sheet facing the camera */
        for (int j = 0; j < GX * GY; ++j) { float p[4][2], uv[4][2]; bool ok = true;
            for (int i = 0; i < 4 && ok; ++i) { float w[3], s[3]; uv[i][0] = 2.0f * (j % GX + (i & 1)) / GX - 1; uv[i][1] = 2.0f * (j / GX + (i >> 1)) / GY - 1;
                for (int k = 0; k < 3; ++k) w[k] = c[k] + side[k] * hx * uv[i][0] + (k == 1 ? hy * uv[i][1] : 0); ok = CfProj(w, s); p[i][0] = s[0]; p[i][1] = s[1]; }
            if (ok) CfQuad(p, uv, col, type); } };
    float rise = CSm((t - 1.1f) / 1.6f), charge = CSm((t - 1.6f) / (f.tb - 1.6f)), pre = a1 < 0 ? 1.0f : 0.0f, blast = a1 > 0 ? expf(-a1 * 1.6f) : 0;
    float pulse = 0.88f + 0.12f * sinf(t * 13.0f) * sinf(t * 7.3f);
    /* the floor takes the light */
    float pool = (0.55f * rise * (0.5f + 0.5f * charge) + 1.6f * blast + (a1 > 0 ? 0.35f * (1 - CSm((a1 - 0.6f) / 0.9f)) : 0)) * pulse * o, pr = 12 + 8 * charge + (a1 > 0 ? 60 * (1 - expf(-a1 * 3)) : 0); if (pr > away * 0.66f) pr = away * 0.66f;
    CfPlane(f.feet, X, Z, pr, 1.0f * pool, 0.42f * pool, 0.10f * pool, 0, 0);
    /* rings of fire gathering on the floor under him */
    if (pre > 0) for (int i = 0; i < 3; ++i) { float ph = t * 0.9f + i / 3.0f; ph -= floorf(ph); float al = sinf(3.1416f * ph) * charge * 0.7f * o; if (al > 0.01f) CfPlane(f.feet, X, Z, 3 + 17 * (1 - ph), 1.0f, 0.45f, 0.10f, al, 3); }
    /* the aura rises from behind him and grows with the charge */
    float au = rise * (0.75f + 0.45f * charge) * (a1 > 0 ? 1 - 0.65f * CSm((a1 - 0.3f) / 1.2f) : 1) * o, sz = (0.55f + 0.45f * rise + 0.22f * charge) * (1 + 0.03f * sinf(t * 17.0f)) * (1 + 0.6f * blast);
    if (au > 0.01f) { float c[3] = { feet[0] + bx * 3, feet[1] + 13.0f * sz - 2.0f, feet[2] + bz * 3 }, col[4] = { 1, 1, 1, au };
        plate(c, 17.0f * sz, 19.0f * sz, col, -110.0f - fmodf(t, 30.0f)); CfGlow(chest, 26.0f * sz, 0.16f * au, 0.055f * au, 0.01f * au, 0); }
    /* THE CROSS: the upright shoots up, the arms open, and it burns */
    if (f.cross > 0.001f) { float gv = 1 - expf(-a1 * 7.0f), gh = CSm((a1 - 0.22f) / 0.55f), c[3] = { f.feet[0] + bx * f.back, f.feet[1] + 45.0f, f.feet[2] + bz * f.back };
        float col[4] = { gv, gh, 1.0f + 0.25f * blast, C01(a1 / 0.10f) * o }; plate(c, 100.0f, 150.0f, col, -10.0f - fmodf(t, 30.0f));
        float m[3] = { c[0], f.feet[1] + 64.0f, c[2] }; float k = gh * (0.9f + 0.1f * sinf(t * 9)) * o; CfGlow(m, 120.0f, 0.30f * k, 0.10f * k, 0.015f * k, 0);
        CfGlow(m, 26.0f * (1 + 0.8f * blast), 0.7f * k, 0.42f * k, 0.14f * k, 0.25f * k); CfGlow(m, 7.0f, 1.0f * k, 0.62f * k, 0.25f * k, 0.35f * k * (0.4f + blast), 14.0f, 4);
        for (int i = 0; i < 150; ++i) { float ph = t * (0.22f + 0.25f * CHash(i, 201)) + CHash(i, 202); int cy = (int)ph; ph -= cy; float a = sinf(3.1416f * ph) * gh * o * (0.5f + 0.5f * sinf(t * 11 + i)); if (a < 0.02f) continue;   /* embers leaving the cross */
            bool arm = i % 2; float u = 2 * CHash(i + cy * 57, 203) - 1, w[3], sx = arm ? 68 * u : 9 * u + 7 * ph * sinf(t * 1.3f + i), y = (arm ? 66.0f : -30 + 170 * CHash(i + cy * 31, 204)) + 55 * ph;
            for (int k2 = 0; k2 < 3; ++k2) w[k2] = c[k2] + side[k2] * (sx + 4 * sinf(t * 2 + i)) - (k2 == 0 ? bx : k2 == 2 ? bz : 0) * 12 * CHash(i, 205); w[1] = f.feet[1] + y;
            CfGlow(w, 0.5f + 0.9f * CHash(i, 206), 1.0f * a, 0.45f * a, 0.10f * a, 0.8f * a); } }
    /* embers: drawn up round him while he charges */
    if (pre > 0) for (int i = 0; i < 90; ++i) { float ph = t * (0.45f + 0.5f * CHash(i, 211)) + CHash(i, 212); int cy = (int)ph; ph -= cy; float an = 6.2832f * CHash(i + cy * 91, 213) + 2.2f * ph, r = (4 + 13 * CHash(i, 214)) * (1 - 0.75f * ph * charge), a = sinf(3.1416f * ph) * rise * o, pw[3], w[3];
        for (int j = 0; j < 2; ++j) { float q = ph - 0.05f * j, an2 = an - 0.11f * j; w[0] = feet[0] + r * sinf(an2); w[1] = f.feet[1] + (26 + f.lift) * q * (0.6f + 0.6f * CHash(i, 215)); w[2] = feet[2] + r * cosf(an2); if (j) CfLine(pw, w, 0.16f, 1.0f * a, 0.45f * a, 0.10f * a, 0.8f * a, true); memcpy(pw, w, 12); } }
    if (a1 >= 0) {   /* the burst */
        for (int i = 0; i < 2; ++i) { float a = a1 - i * 0.13f; if (a < 0 || a > 1.5f) continue; float R = 5 + (62 - 18 * i) * (1 - expf(-a * 2.4f)), c[3], al = powf(1 - a / 1.5f, 1.3f) * o; if (!CfProj(chest, c)) break;
            float ry = R / c[2] * s_cK, rx = ry / cfg.carrie_aspect, p[4][2], col[4] = { 1.0f, i ? 0.55f : 0.36f, 0.08f, al * 0.8f }; for (int k = 0; k < 4; ++k) { p[k][0] = c[0] + CUV[k][0] * rx; p[k][1] = c[1] + CUV[k][1] * ry; } CfQuad(p, CUV, col, 60.0f + fmodf(t + i * 3, 30.0f)); }
        for (int i = 0; i < 3; ++i) { float a = a1 - i * 0.12f; if (a < 0 || a > 1.3f) continue; CfPlane(f.feet, X, Z, 4 + 80 * (1 - expf(-a * 2.4f)), 1.0f, 0.5f, 0.14f, (1 - a / 1.3f) * (0.9f - 0.2f * i) * o, 3); }
        { float b2 = 0.45f * blast * o; CfGlow(chest, 16 + 18 * blast, 1.0f * b2, 0.45f * b2, 0.10f * b2, 0.25f * b2); } CfGlow(chest, 6 * blast, 1.2f, 0.75f, 0.35f, 0.55f * C01(blast * 1.3f) * o, 16, 4);
        for (int i = 0; i < 90; ++i) { float th = 6.2832f * CHash(i, 221), cz = 2 * CHash(i, 222) - 1, sq = sqrtf(1 - cz * cz), v = 26 + 75 * CHash(i, 223), life = 0.6f + 1.1f * CHash(i, 224); if (a1 > life) continue;
            float k1 = 1 - expf(-a1 * 2.8f), k0 = 1 - expf(-(a1 > 0.07f ? a1 - 0.07f : 0) * 2.8f), a = (1 - a1 / life) * o, w0[3], w1[3]; const float d[3] = { sq * cosf(th), cz, sq * sinf(th) };
            for (int k = 0; k < 3; ++k) { w0[k] = chest[k] + d[k] * v * k0; w1[k] = chest[k] + d[k] * (v * k1 + 0.5f); } w0[1] -= 9 * a1 * a1; w1[1] -= 9 * a1 * a1; if (w1[1] < f.feet[1]) continue;
            CfLine(w0, w1, 0.14f + 0.20f * CHash(i, 225), 1.0f * a, 0.5f * a, 0.12f * a, 0.9f * a, true); } }
    /* the fire lights his edges */
    float body = (0.05f + 0.13f * charge) * rise * pre * CSm((t - 2.4f) / 0.8f) * o + (a1 > 0 ? 0.28f * expf(-a1 * 2.2f) : 0) * o;
    if (body > 0.01f) { float c[4] = { 1.0f, 0.42f, 0.08f, body }; CfQuad(CUV, CUV, c, 120.0f + fmodf(t, 60.0f)); }
    float fl = a1 >= 0 ? 0.75f * expf(-a1 * 13.0f) : 0, wh[4] = { 1.0f, 0.86f, 0.62f, fl * o }; if (fl > 0.01f) CfQuad(CUV, CUV, wh, 2);
}
/* takes the game camera of this moment for CfProj; fov 0 = the camera's own */
static bool CfCamera(uint8_t* ram, float fov, int width, int height, bool shown = false) {
    uint32_t cam = cv64_rd32(ram, 0x8009B438u); if (!cv64_addr_ok(cam, 0xA8)) return false;
    float at[3]; for (int k = 0; k < 3; ++k) { s_cE[k] = cv64_rdf(ram, cam + 0x40 + k * 4); at[k] = cv64_rdf(ram, cam + 0x58 + k * 4); if (shown && cv64_rd32(ram, ADDR_HOOK_FLAG)) { s_cE[k] = cv64_rdf(ram, ADDR_HOOK_EYE + k * 4); at[k] = cv64_rdf(ram, ADDR_HOOK_AT + k * 4); } s_cF[k] = at[k] - s_cE[k]; }   /* shown: the mod's view when it replaces the game's */
    float l = sqrtf(s_cF[0] * s_cF[0] + s_cF[1] * s_cF[1] + s_cF[2] * s_cF[2]); if (l < 0.01f) return false; for (float& q : s_cF) q /= l;
    l = sqrtf(s_cF[0] * s_cF[0] + s_cF[2] * s_cF[2]); if (l < 0.01f) return false;
    s_cR[0] = -s_cF[2] / l; s_cR[1] = 0; s_cR[2] = s_cF[0] / l;
    s_cU[0] = s_cR[1] * s_cF[2] - s_cR[2] * s_cF[1]; s_cU[1] = s_cR[2] * s_cF[0] - s_cR[0] * s_cF[2]; s_cU[2] = s_cR[0] * s_cF[1] - s_cR[1] * s_cF[0];
    if (fov <= 0) { uint32_t pr = cv64_rd32(ram, cam + 0x34); float fv = cv64_addr_ok(pr, 0x10) ? cv64_rdf(ram, pr) : 0; fov = fv > 5 && fv < 150 ? fv : 50.0f; }
    s_cK = 1.0f / tanf((fov > 1 ? fov : 50.0f) * 0.5f * 0.0174533f); s_cAsp = (float)width / height;
    { uint32_t pr = cv64_rd32(ram, cam + 0x34); float a = cv64_addr_ok(pr, 0x10) ? cv64_rdf(ram, pr + 4) : 0; if (a > 1.0f && a < 4.0f) cfg.carrie_aspect = a; }   /* the lens in use: 4:3 stretched, or the window's own */
    return true;
}
static void DrawCarrieFx(int width, int height) {
    CarrieFx f = s_cfx; if (!f.on || width <= 0 || height <= 0 || !CfInit()) return;
    uint8_t* ram = api->GetRDRAM(); if (!ram || !CfCamera(ram, f.rein ? 0.0f : f.fov, width, height)) return;
    uint32_t cam = cv64_rd32(ram, 0x8009B438u);
    s_cfN = 0;
    if (f.rein) { uint32_t pr = cv64_rd32(ram, cam + 0x34); float fv = cv64_addr_ok(pr, 0x10) ? cv64_rdf(ram, pr) : 0; if (fv > 5 && fv < 150) s_cK = 1.0f / tanf(fv * 0.5f * 0.0174533f); ReinScene(f, width); }
    else {
    const float t = f.t, o = f.out, S = f.sc / 0.1f;
    const float X[3] = { 1, 0, 0 }, Z[3] = { 0, 0, 1 }, Y[3] = { 0, 1, 0 };
    float lift = CarrieLift(t) * o * S, grow = CSm((t - 2.0f) / 3.6f), beat = CarrieBeat(t), a1 = t - C_FIRE_T;
    float born = CSm((t - 4.5f) / 1.7f), in = CSm((t - C_PULL_T) / 1.35f), held = CSm((t - 8.55f) / 0.45f) * (t < C_FIRE_T ? 1.0f : 0.0f), stay = 1 - held, pre = t < C_FIRE_T ? 1.0f : 0.0f, calm = CSm((t - 10.9f) / 0.9f) * (1 - CSm((t - 13.0f) / 1.0f));
    float feet[3] = { f.feet[0], f.feet[1] + lift, f.feet[2] }, mid[3] = { feet[0], feet[1] + 6.5f * S, feet[2] };
    auto glow = [&](const float* w, float rad, float k, float core) { CfGlow(w, rad * S, 0.46f * k, 0.40f * k, 0.80f * k, core); };
    auto quad = [&](const float* w, float hx, float hy, float r, float g, float b, float al, float type) {
        float c0[3]; if (al <= 0.003f || !CfProj(w, c0)) return; float ry = hy / c0[2] * s_cK, rx = hx / c0[2] * s_cK / cfg.carrie_aspect, p[4][2];
        for (int i = 0; i < 4; ++i) { p[i][0] = c0[0] + CUV[i][0] * rx; p[i][1] = c0[1] + CUV[i][1] * ry; } float c[4] = { r, g, b, al }; CfQuad(p, CUV, c, type); };
    /* the implosion: shells of light and the very air fall into her */
    if (in > 0 && pre > 0) {
        for (int i = 0; i < 4; ++i) { float a = (t - C_PULL_T - i * 0.27f) / 0.75f; if (a <= 0 || a >= 1) continue; float R = (1.8f + 46 * powf(1 - a, 1.7f)) * S, al = C01(a * 4) * (0.45f + 0.55f * a) * o; quad(f.heart, R, R, i & 1 ? 0.75f : 0.45f, 0.46f, 1.0f, al * 0.8f, 60.0f + fmodf(t + i * 5, 30.0f)); CfPlane(f.feet, X, Z, (1 + 34 * (1 - a) * (1 - a)) * S, 0.55f, 0.46f, 1.0f, al * 0.5f, 3); }
        for (int i = 0; i < 130; ++i) { float ph = (t - C_PULL_T - 0.95f * CHash(i, 121)) / (0.35f + 0.35f * CHash(i, 122)); if (ph <= 0 || ph >= 1) continue; float th = 6.2832f * CHash(i, 123), cz = 2 * CHash(i, 124) - 1, sq = sqrtf(1 - cz * cz), pw[3], w[3], a = C01(ph * 5) * o;   /* spirals */
            for (int j = 0; j <= 5; ++j) { float u = C01(ph - 0.03f * j), r = 34 * (1 - powf(u, 1.8f)) + 0.5f, an = th + 2.4f * u * u; w[0] = f.heart[0] + r * sq * cosf(an) * S; w[1] = f.heart[1] + r * cz * S; w[2] = f.heart[2] + r * sq * sinf(an) * S; if (w[1] < f.feet[1] + 0.1f) w[1] = f.feet[1] + 0.1f; float k = a * (1 - j / 6.0f); if (j) CfLine(pw, w, 0.10f * S, 0.7f * k, 0.6f * k, 1.1f * k, 0.9f * k, false); memcpy(pw, w, 12); } } }
    /* her heart */
    float h = (grow * (0.5f + 0.8f * beat) * (1 - 0.35f * born) + 0.5f * in) * pre * o + 0.5f * CSm((t - 11.0f) / 0.8f) * (0.8f + 0.2f * sinf(t * 4.0f)) * o;
    glow(f.heart, 1.2f + 2.4f * h, h, 0.55f * h); glow(f.heart, 5.0f + 4.0f * h, 0.40f * h, 0);
    CfGlow(f.heart, 1.0f * S * h, 0.5f, 0.6f, 1.1f, 0.5f * C01(h), 7.0f + 8 * in * pre, 4);
    /* the ground under her takes the light */
    float pool = ((0.3f + 0.3f * beat) * grow + 0.6f * born) * pre * (1 + 0.8f * in) * o + (a1 > 0 ? 1.8f * expf(-a1 * 1.3f) : 0) * o + 0.35f * calm * o;
    float away = sqrtf((s_cE[0] - f.feet[0]) * (s_cE[0] - f.feet[0]) + (s_cE[2] - f.feet[2]) * (s_cE[2] - f.feet[2])), pr = (8 + 5 * born + (a1 > 0 ? 45 * (1 - expf(-a1 * 4)) : 0)) * S;
    if (pr > away * 0.66f) pr = away * 0.66f;   /* never under the camera: it would be cut there */
    CfPlane(f.feet, X, Z, pr, 0.42f * pool, 0.37f * pool, 0.70f * pool, 0, 0);
    /* the aura: born at her heart, it covers her from head to feet; then it is drawn back in; a quiet one stays after the blast */
    float au = (born * (0.85f + 0.25f * beat) * pre * (1 + 0.25f * in) * (0.10f + 0.90f * stay) + 0.45f * calm) * o, sz = (0.25f + 0.75f * born) * (1 + 0.05f * beat) * (1 - 0.42f * in * pre) * (1 + 0.03f * sinf(t * 9.0f));
    if (au > 0.01f) { float c[3]; for (int k = 0; k < 3; ++k) { float full = feet[k] + (k == 1 ? 7.6f * S : 0), kk = CSm(sz * 1.15f) ; c[k] = f.heart[k] + (full - f.heart[k]) * kk; }
        glow(mid, 19.0f * sz, 0.28f * au, 0);
        quad(c, 14.5f * sz * S, 15.5f * sz * S, 0.50f, 0.36f, 0.95f, 0.42f * au, 10.0f + fmodf(t * 0.8f + 7, 30.0f));    /* violet, outside */
        quad(c, 11.5f * sz * S, 13.2f * sz * S, 0.55f, 0.52f, 1.00f, 0.62f * au, 10.0f + fmodf(t, 30.0f)); }              /* blue, close to her */
    /* veils of light circling her, low and wide at first, closing round her, thrown open by the blast */
    static const float PEARL[3] = { 0.80f, 0.72f, 1.0f }, LILAC[3] = { 0.55f, 0.42f, 1.0f }, ROSE[3] = { 0.95f, 0.66f, 0.85f };
    float open = a1 > 0 ? 1 - expf(-a1 * 1.9f) : 0, veil = (CSm((t - 3.2f) / 1.8f) * pre * stay + (a1 > 0 ? 1.0f * (1 - CSm((t - 12.5f) / 1.5f)) : 0)) * o;
    for (int i = 0; i < 9; ++i) { float hi = CHash(i, 61), dirn = 1.0f, r = (7 + 9 * CHash(i, 62)) * (1 - 0.92f * in * pre) + open * (10 + 26 * CHash(i, 63)), y = (i < 5 ? 0.6f + 2.2f * hi : 2 + 11 * hi) + (i < 5 ? 0.25f : 1.0f) * lift / S;
        CfVeil(f.feet, r * S, y * S, 0.05f * sinf(i * 2.1f), (i < 5 ? 0.05f : 0.16f) * cosf(i * 1.3f), dirn * (t * (0.75f + 0.5f * CHash(i, 64)) + 2.2f * in * pre + i * 2.4f), 1.7f + 1.5f * CHash(i, 65), (1.6f + 2.6f * CHash(i, 66)) * (1 + 1.6f * open) * S, i < 5 ? 0.25f : 0.8f, i % 3 == 0 ? PEARL : i % 3 == 1 ? LILAC : ROSE, veil * (0.75f + 0.25f * sinf(t * 1.7f + i)), i); }
    for (int i = 0; i < 4; ++i) {   /* thin threads with beads of light on them */
        float r = (9 + 3.5f * i) * (1 - 0.9f * in * pre) + open * (8 + 9 * i), a0 = -t * (0.5f + 0.13f * i) + i * 1.7f, pw[3], w[3], tz2 = 0.10f + 0.05f * i;
        for (int j = 0; j <= 26; ++j) { float an = a0 + 2.6f * j / 26, e = sinf(3.1416f * j / 26) * veil; w[0] = f.feet[0] + r * sinf(an) * S; w[2] = f.feet[2] + r * cosf(an) * S; w[1] = f.feet[1] + (2.0f + 2.2f * i + r * tz2 * sinf(an + i * 2)) * S + lift * (0.4f + 0.55f * in * pre); if (w[1] < f.feet[1] + 0.2f) w[1] = f.feet[1] + 0.2f;
            if (j) CfLine(pw, w, 0.045f * S, 0.45f * e, 0.42f * e, 0.65f * e, 0.35f * e, false); if (j % 6 == 3) CfGlow(w, 0.32f * S, 0.6f * e, 0.55f * e, 0.8f * e, 0.8f * e); memcpy(pw, w, sizeof(w)); } }
    /* mist lying on the floor */
    for (int i = 0; i < 12; ++i) { float an = i * 0.5236f + 0.10f * t, r = (3 + 9 * CHash(i, 71) + 22 * open) * S, m = (0.10f + 0.05f * sinf(t * 0.9f + i * 2)) * (0.3f * grow + 0.7f * born) * (t < 12.5f ? stay : 1 - CSm((t - 12.5f) / 1.5f)) * o; float w[3] = { f.feet[0] + r * sinf(an), f.feet[1] + 1.0f * S, f.feet[2] + r * cosf(an) }; CfGlow(w, (5 + 3 * CHash(i, 72) + 5 * open) * S, 0.62f * m, 0.54f * m, 0.95f * m, 0, 2.2f); }
    /* petals and stars turning with it */
    float drift = (CSm((t - 1.8f) / 2.0f) * pre * stay + (a1 > 0 ? 1 - CSm((t - 13.0f) / 1.1f) : 0)) * o;
    for (int i = 0; i < 46; ++i) { float an = 6.2832f * CHash(i, 81) + t * (0.35f + 0.5f * CHash(i, 82)) + 2.5f * in * pre, r = (3.5f + 11 * CHash(i, 83)) * (1 - 0.92f * in * pre) + open * 26 * CHash(i, 84), y = 16 * CHash(i, 85) + (t < C_FIRE_T ? 0.9f : -0.9f) * (t - C_FIRE_T) * (0.4f + CHash(i, 86)) + (a1 > 0 ? 5 * open * CHash(i, 87) : 0), w[3];
        y = fmodf(y + 48, 16); float a = drift * C01(y * 0.8f) * C01((16 - y) * 0.5f); w[0] = f.feet[0] + r * sinf(an) * S; w[1] = f.feet[1] + y * S + lift * (0.4f + 0.55f * in * pre); w[2] = f.feet[2] + r * cosf(an) * S;
        CfPetal(w, (0.30f + 0.32f * CHash(i, 88)) * S, t * (0.8f + 1.4f * CHash(i, 89)) + i, sinf(t * 1.3f + i) * 1.1f, 0.62f, 0.60f, 0.92f, 0.85f * a); }
    for (int i = 0; i < 70; ++i) { float an = 6.2832f * CHash(i, 91) + t * 0.18f * (1 + CHash(i, 92)), r = (3 + 13 * CHash(i, 93)) * (1 - 0.92f * in * pre) + open * 30 * CHash(i, 94), tw = powf(0.5f + 0.5f * sinf(t * (2.2f + 2.5f * CHash(i, 95)) + i * 1.9f), 3.0f) * drift, w[3];
        if (tw < 0.03f) continue; w[0] = f.feet[0] + r * sinf(an) * S; w[1] = f.feet[1] + (0.5f + (17 + 10 * open) * CHash(i, 96)) * S + lift * (0.3f + 0.65f * in * pre); w[2] = f.feet[2] + r * cosf(an) * S; { float nd = sqrtf((w[0] - s_cE[0]) * (w[0] - s_cE[0]) + (w[1] - s_cE[1]) * (w[1] - s_cE[1]) + (w[2] - s_cE[2]) * (w[2] - s_cE[2])); tw *= CSm((nd - 5 * S) / (6 * S)); }   /* not in the camera's face */
        CfGlow(w, (0.7f + 1.1f * CHash(i, 97)) * (1 + 0.7f * open) * S, 0.7f * tw, 0.66f * tw, 1.0f * tw, tw, 1.0f, 8); }
    for (int i = 0; i < 16; ++i) { float an = 6.2832f * CHash(i, 101) - t * 0.25f, r = (4 + 9 * CHash(i, 102)) * (1 - 0.92f * in * pre) + open * 18 * CHash(i, 103); float w[3] = { f.feet[0] + r * sinf(an) * S, f.feet[1] + (1 + 12 * CHash(i, 104) + 0.7f * sinf(t + i)) * S, f.feet[2] + r * cosf(an) * S }; CfGlow(w, 0.55f * S, 0.5f * drift, 0.47f * drift, 0.75f * drift, 0.45f * drift); }
    /* motes: first drawn to her heart, after the blast falling slowly like embers of light */
    if (pre > 0) for (int i = 0; i < 60; ++i) {
        float ph = t * (0.22f + 0.25f * CHash(i, 1) + 0.12f * grow) + CHash(i, 2); int cyc = (int)ph; ph -= cyc; float e = ph * ph, an = 6.2832f * CHash(i + cyc * 91, 3) + 1.5f * ph, rr = (4 + 7 * CHash(i, 4)) * S, w[3];
        w[0] = f.feet[0] + rr * sinf(an); w[1] = f.feet[1] + 15 * CHash(i + cyc * 37, 5) * S + lift * 0.7f; w[2] = f.feet[2] + rr * cosf(an); for (int k = 0; k < 3; ++k) w[k] += (f.heart[k] - w[k]) * e;
        float a = sinf(3.1416f * ph) * CSm((t - 1.4f) / 1.5f) * (1 - in) * o; CfGlow(w, (0.10f + 0.16f * CHash(i, 6)) * S, 0.7f * a, 0.62f * a, 1.1f * a, 0.9f * a); }
    if (a1 >= 0) {   /* THE EXPLOSION */
        for (int i = 0; i < 3; ++i) { float a = a1 - i * 0.16f; if (a < 0 || a > 2.0f) continue; float R = (4 + (62 - 14 * i) * (1 - expf(-a * 2.0f))) * S, al = powf(1 - a / 2.0f, 1.2f) * (1.3f - 0.2f * i) * o;
            quad(f.heart, R, R, i == 1 ? 0.85f : 0.52f, i == 1 ? 0.58f : 0.44f, 1.0f, al * 0.85f, 60.0f + fmodf(t + i * 3, 30.0f)); }
        float core = expf(-a1 * 1.7f) * o; CfGlow(f.heart, (9 + 16 * core) * S, 0.9f * core, 0.82f * core, 1.2f * core, core); CfGlow(f.heart, 60.0f * S, 0.34f * core, 0.28f * core, 0.6f * core, 0); CfGlow(f.heart, 5.0f * S * core, 0.6f, 0.75f, 1.3f, C01(core * 1.5f), 16, 4);
        for (int i = 0; i < 4; ++i) { float a = a1 - i * 0.12f; if (a < 0 || a > 1.4f) continue; CfPlane(f.feet, X, Z, (4 + 75 * (1 - expf(-a * 2.4f))) * S, 0.60f, 0.52f, 1.0f, (1 - a / 1.4f) * (0.7f - 0.15f * i) * o, 3); }
        for (int i = 0; i < 70; ++i) { float th = 6.2832f * CHash(i, 31), cz = 2 * CHash(i, 32) - 1, sq = sqrtf(1 - cz * cz), v = 22 + 60 * CHash(i, 33), life = 0.6f + 1.0f * CHash(i, 34); if (a1 > life) continue;   /* rays and sparks, every way */
            float k1 = 1 - expf(-a1 * 2.8f), k0 = 1 - expf(-(a1 > 0.07f ? a1 - 0.07f : 0) * 2.8f), a = (1 - a1 / life) * o, w0[3], w1[3]; const float d[3] = { sq * cosf(th), cz, sq * sinf(th) };
            for (int k = 0; k < 3; ++k) { w0[k] = f.heart[k] + d[k] * v * k0 * S; w1[k] = f.heart[k] + d[k] * (v * k1 + 0.4f) * S; } if (w1[1] < f.feet[1]) continue;
            CfLine(w0, w1, (0.10f + 0.16f * CHash(i, 35)) * S, 0.65f * a, 0.58f * a, 1.0f * a, 0.8f * a, true); }
        for (int i = 0; i < 130; ++i) { float a = CSm((a1 - 0.5f) / 0.7f) * (1 - CSm((t - 13.3f) / 1.0f)) * (0.45f + 0.55f * sinf(t * (3 + 4 * CHash(i, 41)) + i)); if (a <= 0.02f) continue; float w[3];   /* the light comes down like snow */
            float an = 6.2832f * CHash(i, 42) + 0.12f * t, r = (3 + 30 * sqrtf(CHash(i, 43))) * S, hh = 30 * CHash(i, 44) - 2.6f * a1 * (0.6f + CHash(i, 45)); if (hh < 0) hh += 30;
            w[0] = f.feet[0] + r * sinf(an) + 0.6f * sinf(t + i); w[1] = f.feet[1] + hh * S; w[2] = f.feet[2] + r * cosf(an); CfGlow(w, (0.16f + 0.22f * CHash(i, 46)) * S, 0.75f * a, 0.68f * a, 1.0f * a, a); }
    }
    /* what she took in burns inside her until it goes */
    float body = (CSm((t - 7.9f) / 1.0f) * pre * (0.8f + 0.25f * sinf(t * 23.0f) * held + 0.35f * CSm((t - 9.25f) / 0.33f)) + (a1 > 0 ? 0.8f * expf(-a1 * 1.2f) : 0)) * o;
    if (body > 0.01f) { float c[4] = { 0.62f, 0.50f, 1.05f, body }; CfQuad(CUV, CUV, c, 120.0f + fmodf(t, 60.0f)); }
    float fl = a1 >= 0 ? 1.15f * expf(-a1 * 4.5f) : 0.0f; float wh[4] = { 0.95f, 0.88f, 1.0f, fl * o }; if (fl > 0.01f) CfQuad(CUV, CUV, wh, 2);
    }
    if (!s_cfN) return;
    static PFN_BindFB bindFB = (PFN_BindFB)wglGetProcAddress("glBindFramebuffer");
    GLint pFB = 0, pP = 0, pV = 0, pB = 0, vp[4], bs = 0, bd = 0, bsa = 0, bda = 0, be = 0; GLboolean mk[4];
    GLboolean e[5]; const GLenum cap[5] = { GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_SCISSOR_TEST }; for (int i = 0; i < 5; ++i) e[i] = glIsEnabled(cap[i]);
    if (bindFB) { glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &pFB); bindFB(GL_DRAW_FRAMEBUFFER, 0); }
    glGetIntegerv(0x8B8D, &pP); glGetIntegerv(0x85B5, &pV); glGetIntegerv(0x8894, &pB); glGetIntegerv(GL_VIEWPORT, vp); glGetBooleanv(GL_COLOR_WRITEMASK, mk);
    glGetIntegerv(0x80C9, &bs); glGetIntegerv(0x80C8, &bd); glGetIntegerv(0x80CB, &bsa); glGetIntegerv(0x80CA, &bda); glGetIntegerv(0x8009, &be);
    glViewport(0, 0, width, height); for (int i = 1; i < 5; ++i) glDisable(cap[i]); glEnable(GL_BLEND); glColorMask(1, 1, 1, 1);
    pglBlendEquation(0x8006); pglBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    static unsigned tex; GLint pAct = 0, pTex = 0, pSamp = 0, pRead = 0; glGetIntegerv(0x84E0, &pAct); pglActiveTexture(0x84C0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &pTex); if (pglBindSampler) { glGetIntegerv(0x8919, &pSamp); pglBindSampler(0, 0); }
    glGetIntegerv(0x8CAA, &pRead); if (bindFB) bindFB(0x8CA8, 0);
    if (!tex) glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex); static int tw, th; if (tw != width || th != height) { glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 0, 0, width, height, 0); tw = width; th = height;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); } else glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, width, height);
    if (bindFB) bindFB(0x8CA8, (unsigned)pRead);
    pglUseProgram(s_cfProg); { static int lt = pglGetUniformLocation(s_cfProg, "uTex"), ls = pglGetUniformLocation(s_cfProg, "uSize"); typedef void (APIENTRY* U2F)(GLint, GLfloat, GLfloat); static U2F u2 = (U2F)wglGetProcAddress("glUniform2f"); if (lt >= 0) pglUniform1i(lt, 0); if (ls >= 0 && u2) u2(ls, (float)width, (float)height); }
    pglBindVertexArray(s_cfVao); pglBindBuffer(0x8892, s_cfVbo); pglBufferData(0x8892, s_cfN * 36, s_cfV, 0x88E8);
    glDrawArrays(GL_TRIANGLES, 0, s_cfN);
    glBindTexture(GL_TEXTURE_2D, (unsigned)pTex); if (pglBindSampler) pglBindSampler(0, (unsigned)pSamp); pglActiveTexture((unsigned)pAct);
    pglBindBuffer(0x8892, (unsigned)pB); pglBindVertexArray((unsigned)pV); pglUseProgram((unsigned)pP);
    pglBlendFuncSeparate((unsigned)bs, (unsigned)bd, (unsigned)bsa, (unsigned)bda); pglBlendEquation((unsigned)be);
    for (int i = 0; i < 5; ++i) if (e[i]) glEnable(cap[i]); else glDisable(cap[i]);
    glViewport(vp[0], vp[1], vp[2], vp[3]); glColorMask(mk[0], mk[1], mk[2], mk[3]); if (bindFB) bindFB(GL_DRAW_FRAMEBUFFER, (unsigned)pFB);
}
