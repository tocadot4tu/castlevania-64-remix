/* Castlevania 64 launcher: every option here is one the game really reads, and it is written to
 * its ini file the moment it changes. Built by build.bat with the C# compiler Windows ships. */
using System; using System.Collections.Generic; using System.Diagnostics; using System.Drawing; using System.Globalization;
using System.IO; using System.Runtime.InteropServices; using System.Text; using System.Windows.Forms; using Microsoft.Win32;

static class Ini {
    [DllImport("kernel32", CharSet = CharSet.Ansi)] static extern int GetPrivateProfileStringA(string s, string k, string d, StringBuilder b, int n, string f);
    [DllImport("kernel32", CharSet = CharSet.Ansi, SetLastError = true)] static extern bool WritePrivateProfileStringA(string s, string k, string v, string f);
    public static string Dir = AppDomain.CurrentDomain.BaseDirectory;
    public static string PathOf(string f) { return Path.Combine(Dir, f); }
    public static string Get(string f, string s, string k, string d) { var b = new StringBuilder(512); GetPrivateProfileStringA(s, k, d, b, 512, PathOf(f)); return b.ToString().Trim(); }
    public static bool Set(string f, string s, string k, string v) { return WritePrivateProfileStringA(s, k, v, PathOf(f)) && Get(f, s, k, "\u0001") == v; }
}
class Place { public string F, S, K; public Place(string f, string s, string k) { F = f; S = s; K = k; } }
class Gpu { public string Name = "?"; public string Vendor = "outra"; public long Mb; }

/* o controle ligado agora, lido pela mesma SDL2 do jogo */
static class Pad {
    const string D = "SDL2"; const CallingConvention C = CallingConvention.Cdecl;
    [DllImport(D, CallingConvention = C)] static extern int SDL_InitSubSystem(uint f); [DllImport(D, CallingConvention = C)] static extern void SDL_QuitSubSystem(uint f);
    [DllImport(D, CallingConvention = C, CharSet = CharSet.Ansi)] static extern int SDL_SetHint(string n, string v); [DllImport(D, CallingConvention = C)] static extern int SDL_NumJoysticks();
    [DllImport(D, CallingConvention = C)] static extern int SDL_IsGameController(int i); [DllImport(D, CallingConvention = C)] static extern IntPtr SDL_GameControllerOpen(int i); [DllImport(D, CallingConvention = C)] static extern void SDL_GameControllerClose(IntPtr p);
    [DllImport(D, CallingConvention = C)] static extern int SDL_GameControllerGetAttached(IntPtr p); [DllImport(D, CallingConvention = C)] static extern IntPtr SDL_GameControllerName(IntPtr p); [DllImport(D, CallingConvention = C)] static extern int SDL_GameControllerGetType(IntPtr p);
    [DllImport(D, CallingConvention = C)] static extern ushort SDL_GameControllerGetVendor(IntPtr p); [DllImport(D, CallingConvention = C)] static extern byte SDL_GameControllerGetButton(IntPtr p, int b); [DllImport(D, CallingConvention = C)] static extern short SDL_GameControllerGetAxis(IntPtr p, int a); [DllImport(D, CallingConvention = C)] static extern void SDL_GameControllerUpdate();
    static readonly string[] Bot = { "a", "b", "x", "y", "back", null, null, "l3", "r3", "lb", "rb", "up", "down", "left", "right" };
    static IntPtr pad; static bool on, bad; public static int Kind; public static bool Start; public static string Name = ""; public static readonly HashSet<string> Down = new HashSet<string>(); public static readonly short[] Ax = new short[4];   /* Kind: 0 nenhum, 1 PlayStation, 2 Xbox, 3 Switch */
    public static void Stop() { Down.Clear(); Kind = 0; Name = ""; if (!on) return; if (pad != IntPtr.Zero) SDL_GameControllerClose(pad); pad = IntPtr.Zero; SDL_QuitSubSystem(0x2000); on = false; }
    public static void Read() {
        if (bad) return;
        try {
            if (!on) { SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "0"); SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0"); SDL_SetHint("SDL_JOYSTICK_THREAD", "1"); SDL_SetHint("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0"); if (SDL_InitSubSystem(0x2000) != 0) { bad = true; return; } on = true; }
            SDL_GameControllerUpdate(); Down.Clear(); if (pad != IntPtr.Zero && SDL_GameControllerGetAttached(pad) == 0) { SDL_GameControllerClose(pad); pad = IntPtr.Zero; Kind = 0; Name = ""; }
            if (pad == IntPtr.Zero) for (int i = 0; i < SDL_NumJoysticks() && pad == IntPtr.Zero; ++i) if (SDL_IsGameController(i) != 0 && (pad = SDL_GameControllerOpen(i)) != IntPtr.Zero) {
                int t = SDL_GameControllerGetType(pad), v = SDL_GameControllerGetVendor(pad); Kind = v == 0x054C || t == 3 || t == 4 || t == 7 ? 1 : v == 0x057E || t == 5 || t >= 11 && t <= 13 ? 3 : 2; Name = Marshal.PtrToStringAnsi(SDL_GameControllerName(pad)) ?? ""; }
            if (pad == IntPtr.Zero) return; for (int i = 0; i < Bot.Length; ++i) if (Bot[i] != null && SDL_GameControllerGetButton(pad, i) != 0) Down.Add(Bot[i]); Start = SDL_GameControllerGetButton(pad, 6) != 0; if (SDL_GameControllerGetButton(pad, 20) != 0) Down.Add("back");
            for (int i = 0; i < 4; ++i) Ax[i] = SDL_GameControllerGetAxis(pad, i); if (SDL_GameControllerGetAxis(pad, 4) > 12000) Down.Add("lt"); if (SDL_GameControllerGetAxis(pad, 5) > 12000) Down.Add("rt");
        } catch (DllNotFoundException) { bad = true; } catch (BadImageFormatException) { bad = true; } catch (EntryPointNotFoundException) { bad = true; }
    }
}
/* ---- controle do Nintendo 64: qualquer adaptador USB, lido direto (sem tabela de modelos). Cada controle vira uma linha em mods\host.ini [N64],
 * com o mesmo formato que o jogo le: b3 = botao 3, h0:1 = direcional 0 lado 1, a2:0:32767 = eixo 2, em repouso 0, no fim 32767 ---- */
static class Joy {
    const string D = "SDL2"; const CallingConvention C = CallingConvention.Cdecl; [StructLayout(LayoutKind.Sequential)] struct G { public ulong A, B; }
    [DllImport(D, CallingConvention = C)] static extern int SDL_InitSubSystem(uint f); [DllImport(D, CallingConvention = C)] static extern void SDL_QuitSubSystem(uint f); [DllImport(D, CallingConvention = C, CharSet = CharSet.Ansi)] static extern int SDL_SetHint(string n, string v);
    [DllImport(D, CallingConvention = C)] static extern int SDL_NumJoysticks(); [DllImport(D, CallingConvention = C)] static extern IntPtr SDL_JoystickOpen(int i); [DllImport(D, CallingConvention = C)] static extern void SDL_JoystickClose(IntPtr j); [DllImport(D, CallingConvention = C)] static extern int SDL_JoystickGetAttached(IntPtr j);
    [DllImport(D, CallingConvention = C)] static extern IntPtr SDL_JoystickName(IntPtr j); [DllImport(D, CallingConvention = C)] static extern int SDL_JoystickNumButtons(IntPtr j); [DllImport(D, CallingConvention = C)] static extern int SDL_JoystickNumAxes(IntPtr j); [DllImport(D, CallingConvention = C)] static extern int SDL_JoystickNumHats(IntPtr j);
    [DllImport(D, CallingConvention = C)] static extern byte SDL_JoystickGetButton(IntPtr j, int b); [DllImport(D, CallingConvention = C)] static extern short SDL_JoystickGetAxis(IntPtr j, int a); [DllImport(D, CallingConvention = C)] static extern byte SDL_JoystickGetHat(IntPtr j, int h); [DllImport(D, CallingConvention = C)] static extern void SDL_JoystickUpdate();
    [DllImport(D, CallingConvention = C)] static extern G SDL_JoystickGetGUID(IntPtr j); [DllImport(D, CallingConvention = C)] static extern void SDL_JoystickGetGUIDString(G g, byte[] b, int n);
    public class Dev { public IntPtr H; public string Name, Guid; public int NB, NA, NH; public bool[] B; public short[] A; public byte[] T; }
    public static readonly List<Dev> All = new List<Dev>(); static bool on, bad; static int look;
    public static void Stop() { foreach (var d in All) SDL_JoystickClose(d.H); All.Clear(); if (on) SDL_QuitSubSystem(0x200); on = false; look = 0; }
    public static void Read() {
        if (bad) return;
        try {
            if (!on) { SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "0"); SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0"); SDL_SetHint("SDL_JOYSTICK_THREAD", "1"); if (SDL_InitSubSystem(0x200) != 0) { bad = true; return; } on = true; }
            SDL_JoystickUpdate(); for (int i = All.Count - 1; i >= 0; --i) if (SDL_JoystickGetAttached(All[i].H) == 0) { SDL_JoystickClose(All[i].H); All.RemoveAt(i); look = 0; }
            if (look++ % 15 == 0) for (int i = 0; i < SDL_NumJoysticks(); ++i) { var h = SDL_JoystickOpen(i); if (h == IntPtr.Zero) continue; if (All.Exists(q => q.H == h)) { SDL_JoystickClose(h); continue; }
                var s = new byte[40]; SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(h), s, 40); var d = new Dev { H = h, Name = Marshal.PtrToStringAnsi(SDL_JoystickName(h)) ?? "Controle", Guid = Encoding.ASCII.GetString(s).TrimEnd('\0'), NB = Math.Max(0, SDL_JoystickNumButtons(h)), NA = Math.Max(0, SDL_JoystickNumAxes(h)), NH = Math.Max(0, SDL_JoystickNumHats(h)) };
                d.B = new bool[d.NB]; d.A = new short[d.NA]; d.T = new byte[d.NH]; All.Add(d); }
            foreach (var d in All) { for (int i = 0; i < d.NB; ++i) d.B[i] = SDL_JoystickGetButton(d.H, i) != 0; for (int i = 0; i < d.NA; ++i) d.A[i] = SDL_JoystickGetAxis(d.H, i); for (int i = 0; i < d.NH; ++i) d.T[i] = SDL_JoystickGetHat(d.H, i); }
        } catch (DllNotFoundException) { bad = true; } catch (BadImageFormatException) { bad = true; } catch (EntryPointNotFoundException) { bad = true; }
    }
    /* quanto um controle gravado esta apertado agora: 0 a 1 (o analogico, tambem negativo) */
    public static float Val(Dev d, string b) {
        if (string.IsNullOrEmpty(b)) return 0; var p = b.Substring(1).Split(':'); int i, x = 0, y = 0; if (!int.TryParse(p[0], out i) || i < 0) return 0; if (p.Length > 1) int.TryParse(p[1], out x); if (p.Length > 2) int.TryParse(p[2], out y);
        return b[0] == 'b' ? i < d.NB && d.B[i] ? 1 : 0 : b[0] == 'h' ? i < d.NH && (d.T[i] & x) != 0 ? 1 : 0 : b[0] == 'a' && i < d.NA && x != y ? (d.A[i] - x) / (float)(y - x) : 0;
    }
}
static class N64 {
    /* chave | nome | o que faz em Castlevania */
    public static readonly string[] Btn = { "a|A|Pular", "b|B|Atacar", "z|Z|Agachar", "start|START|Pausa e itens", "l|L|Sem uso no jogo", "r|R|Travar a mira", "c_up|C para cima|Mudar a câmera", "c_down|C para baixo|Usar a arma secundária", "c_left|C para a esquerda|Ataque curto", "c_right|C para a direita|Pegar itens, abrir portas",
        "d_up|Direcional para cima|Andar pelos menus", "d_down|Direcional para baixo|Andar pelos menus", "d_left|Direcional para a esquerda|Andar pelos menus", "d_right|Direcional para a direita|Andar pelos menus" };
    public static void Stick(ref float x, ref float y, double dead, double sens) { double m = Math.Sqrt(x * x + y * y); if (m <= dead || m <= 0) { x = y = 0; return; } double k = (m - dead) / (1 - dead) * sens / m; x = (float)Math.Max(-1, Math.Min(1, x * k)); y = (float)Math.Max(-1, Math.Min(1, y * k)); }
}
/* o desenho do controle: acende o que esta apertado e o que o guia esta pedindo */
class N64View : Control {
    public readonly HashSet<string> Down = new HashSet<string>(); public string Ask = ""; public float SX, SY; public bool Table; public bool Blink;
    public N64View() { SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true); }
    static System.Drawing.Drawing2D.GraphicsPath Rr(float x, float y, float w, float h, float r) { var p = new System.Drawing.Drawing2D.GraphicsPath(); p.AddArc(x, y, r * 2, r * 2, 180, 90); p.AddArc(x + w - r * 2, y, r * 2, r * 2, 270, 90); p.AddArc(x + w - r * 2, y + h - r * 2, r * 2, r * 2, 0, 90); p.AddArc(x, y + h - r * 2, r * 2, r * 2, 90, 90); p.CloseFigure(); return p; }
    Color Mix(Color c, string k) { bool d = Down.Contains(k), a = Ask == k && Blink; return d ? Color.White : a ? Color.FromArgb(255, 214, 90) : c; }
    void Dot(Graphics g, string k, float x, float y, float r, Color c, string t, Font f) { using (var b = new SolidBrush(Mix(c, k))) g.FillEllipse(b, x - r, y - r, r * 2, r * 2); using (var p = new Pen(Ask == k ? Color.FromArgb(255, 214, 90) : Color.FromArgb(40, 34, 36), Ask == k ? 3f : 1.5f)) g.DrawEllipse(p, x - r, y - r, r * 2, r * 2); if (t != "") using (var b = new SolidBrush(Down.Contains(k) || Ask == k && Blink ? Color.Black : Color.White)) { var s = g.MeasureString(t, f); g.DrawString(t, f, b, x - s.Width / 2 + .5f, y - s.Height / 2 + .5f); } }
    void Slab(Graphics g, string k, float x, float y, float w, float h, string t, Font f) { using (var p = Rr(x, y, w, h, 4)) { using (var b = new SolidBrush(Mix(Color.FromArgb(92, 92, 98), k))) g.FillPath(b, p); using (var q = new Pen(Ask == k ? Color.FromArgb(255, 214, 90) : Color.FromArgb(40, 34, 36), Ask == k ? 3f : 1.5f)) g.DrawPath(q, p); } if (t != "") using (var b = new SolidBrush(Down.Contains(k) || Ask == k && Blink ? Color.Black : Color.White)) { var s = g.MeasureString(t, f); g.DrawString(t, f, b, x + (w - s.Width) / 2 + .5f, y + (h - s.Height) / 2 + .5f); } }
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics; g.Clear(BackColor); g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
        using (var f = new Font("Segoe UI", 8f, FontStyle.Bold)) using (var body = new SolidBrush(Color.FromArgb(138, 138, 144))) using (var dark = new SolidBrush(Color.FromArgb(112, 112, 118))) {
            Slab(g, "l", 38, 10, 66, 24, "L", f); Slab(g, "r", 196, 10, 66, 24, "R", f);
            using (var p = Rr(26, 72, 56, 128, 27)) g.FillPath(body, p); using (var p = Rr(218, 72, 56, 128, 27)) g.FillPath(body, p); using (var p = Rr(120, 80, 60, 138, 29)) g.FillPath(dark, p); using (var p = Rr(22, 26, 256, 96, 46)) g.FillPath(body, p);
            /* direcional */
            Slab(g, "d_up", 59, 46, 16, 19, "", f); Slab(g, "d_down", 59, 79, 16, 19, "", f); Slab(g, "d_left", 41, 64, 19, 16, "", f); Slab(g, "d_right", 74, 64, 19, 16, "", f);
            Dot(g, "start", 150, 56, 11, Color.FromArgb(178, 30, 34), "", f); using (var b = new SolidBrush(Color.White)) g.DrawString("START", f, b, 130, 30);
            /* analogico */
            bool st = Ask == "stick_right" || Ask == "stick_up"; using (var b = new SolidBrush(Color.FromArgb(70, 70, 76))) g.FillEllipse(b, 126, 88, 48, 48); using (var p = new Pen(st ? Color.FromArgb(255, 214, 90) : Color.FromArgb(40, 34, 36), st ? 3f : 1.5f)) g.DrawEllipse(p, 126, 88, 48, 48);
            float ax = SX, ay = SY; if (st && Blink && Math.Abs(SX) + Math.Abs(SY) < .1f) { ax = Ask == "stick_right" ? 1 : 0; ay = Ask == "stick_up" ? 1 : 0; } using (var b = new SolidBrush(Math.Abs(SX) + Math.Abs(SY) > .05f ? Color.White : Color.FromArgb(196, 196, 200))) g.FillEllipse(b, 150 + ax * 14 - 11, 112 - ay * 14 - 11, 22, 22);
            Slab(g, "z", 134, 172, 32, 26, "Z", f); using (var b = new SolidBrush(Color.FromArgb(158, 146, 138))) g.DrawString("(atrás)", f, b, 129, 219);
            Dot(g, "b", 196, 82, 12, Color.FromArgb(28, 128, 70), "B", f); Dot(g, "a", 214, 105, 12, Color.FromArgb(40, 70, 180), "A", f);
            var y = Color.FromArgb(206, 160, 20); Dot(g, "c_up", 240, 47, 9, y, "▲", f); Dot(g, "c_down", 240, 83, 9, y, "▼", f); Dot(g, "c_left", 222, 65, 9, y, "◄", f); Dot(g, "c_right", 258, 65, 9, y, "►", f);
        }
        if (Table) { int q = 0; using (var f = new Font("Segoe UI", 9f)) foreach (var s in new[] { "stick|Analógico|Andar e correr" }) { Line(g, f, q++, s); } using (var f = new Font("Segoe UI", 9f)) foreach (var s in N64.Btn) { if (s.StartsWith("d_") || s.StartsWith("l|")) continue; Line(g, f, q++, s); } }
    }
    void Line(Graphics g, Font f, int i, string s) { var p = s.Split('|'); bool d = p[0] == "stick" ? Math.Abs(SX) + Math.Abs(SY) > .05f : Down.Contains(p[0]); int y = 6 + i * 23; if (d) using (var b = new SolidBrush(Color.FromArgb(92, 30, 30))) g.FillRectangle(b, 296, y, Width - 302, 22);
        TextRenderer.DrawText(g, p[1], f, new Rectangle(302, y, 118, 22), Color.FromArgb(214, 176, 92), TextFormatFlags.VerticalCenter | TextFormatFlags.Left); TextRenderer.DrawText(g, p[2], f, new Rectangle(420, y, Width - 424, 22), Color.FromArgb(232, 224, 212), TextFormatFlags.VerticalCenter | TextFormatFlags.Left); }
}
/* o guia: pede um controle de cada vez e grava no fim */
class Guia : Form {
    static readonly Color Back = Color.FromArgb(18, 14, 16), Gold = Color.FromArgb(214, 176, 92), Txt = Color.FromArgb(232, 224, 212), Dim = Color.FromArgb(158, 146, 138), Red = Color.FromArgb(140, 24, 28);
    static readonly string[] Passo = Passos(); static string[] Passos() { var l = new List<string> { "stick_right|Analógico para a DIREITA|Empurre até o fim e solte.", "stick_up|Analógico para CIMA|Empurre até o fim e solte." }; foreach (var b in N64.Btn) { var p = b.Split('|'); l.Add(p[0] + "|" + p[1] + "|No jogo: " + p[2].ToLower() + "."); } return l.ToArray(); }
    readonly N64View view = new N64View { Bounds = new Rectangle(24, 108, 300, 240), BackColor = Color.FromArgb(18, 14, 16) }; readonly Label top = new Label(), big = new Label(), sub = new Label(), note = new Label(); readonly Button back = new Button(), skip = new Button(), stop = new Button();
    readonly System.Windows.Forms.Timer tm = new System.Windows.Forms.Timer { Interval = 20 }; Joy.Dev dev; int step = -1, tick, still; short[] rest; bool wait = true; int peakAx = -1, peak; public readonly Dictionary<string, string> Map = new Dictionary<string, string>(); public string DevGuid = "", DevName = "";
    public int Step { get { return step; } }
    void Btn(Button b, string t, int x, EventHandler h) { b.Text = t; b.FlatStyle = FlatStyle.Flat; b.Bounds = new Rectangle(x, 366, 130, 34); b.BackColor = Back; b.ForeColor = Gold; b.TabStop = false; b.Click += h; Controls.Add(b); }
    public Guia() {
        Text = "Controle do Nintendo 64"; BackColor = Back; ForeColor = Txt; ClientSize = new Size(640, 420); FormBorderStyle = FormBorderStyle.FixedDialog; MaximizeBox = MinimizeBox = false; ShowInTaskbar = false; StartPosition = FormStartPosition.CenterParent; Font = new Font("Segoe UI", 9f);
        top.Bounds = new Rectangle(24, 16, 592, 22); top.ForeColor = Dim; big.Bounds = new Rectangle(24, 40, 592, 40); big.ForeColor = Gold; big.Font = new Font("Georgia", 18f, FontStyle.Bold); sub.Bounds = new Rectangle(344, 108, 280, 170); sub.Font = new Font("Segoe UI", 11f); note.Bounds = new Rectangle(344, 286, 280, 60); note.ForeColor = Color.FromArgb(240, 150, 110);
        Controls.Add(top); Controls.Add(big); Controls.Add(sub); Controls.Add(note); Controls.Add(view);
        Btn(back, "Voltar um passo", 24, delegate { Go(step > 0 ? step - 1 : -1); }); Btn(skip, "Pular este", 164, delegate { if (step >= 0) { Map.Remove(Key()); Go(step + 1); } }); Btn(stop, "Cancelar", 486, delegate { Close(); });
        tm.Tick += delegate { Tick(); }; tm.Start(); FormClosed += delegate { tm.Dispose(); }; Go(-1);
    }
    string Key() { return Passo[step].Split('|')[0]; }
    void Go(int s) {
        if (s >= Passo.Length) { DialogResult = DialogResult.OK; Close(); return; }
        step = s; note.Text = ""; wait = true; still = 0; peakAx = -1; peak = 0; back.Visible = skip.Visible = s >= 0;
        if (s < 0) { dev = null; Map.Clear(); rest = null; view.Ask = ""; view.Down.Clear(); top.Text = "Antes de começar"; big.Text = "Aperte qualquer botão do controle"; sub.Text = "Ligue o controle do N64 por um adaptador USB, ou use um controle no mesmo formato.\n\nDeixe o analógico solto."; }
        else { var p = Passo[s].Split('|'); view.Ask = p[0]; top.Text = DevName + "   ·   passo " + (s + 1) + " de " + Passo.Length; big.Text = p[1]; sub.Text = (s < 2 ? "" : "Aperte e solte o botão que está piscando.\n\n") + p[2] + (s < 2 ? "" : "\n\nSe o seu controle não tem esse botão, use \"Pular este\"."); }
        view.Invalidate();
    }
    string Used(string b) { foreach (var q in Map) if (q.Value == b || b[0] == 'a' && q.Value[0] == 'a' && q.Value.Split(':')[0] == b.Split(':')[0] && (q.Key.StartsWith("stick") || Math.Sign(Full(q.Value) - Rest(q.Value)) == Math.Sign(Full(b) - Rest(b)))) return q.Key; return null; }
    static int Rest(string b) { return int.Parse(b.Split(':')[1]); } static int Full(string b) { return int.Parse(b.Split(':')[2]); }
    void Set(string b) { string k = Key(), u = Used(b); if (u != null && u != k) { string n = u; foreach (var p in Passo) if (p.StartsWith(u + "|")) n = p.Split('|')[1]; note.Text = "Esse já foi usado em \"" + n + "\". Aperte outro, ou volte um passo."; wait = true; still = 0; return; } Map[k] = b; Go(step + 1); }
    public void Tick() {
        Joy.Read(); ++tick; view.Blink = tick / 18 % 2 == 0;
        if (dev == null) { if (tick % 18 == 0) view.Invalidate(); if (Joy.All.Count == 0) { note.Text = "Nenhum controle ligado ao PC ainda."; return; } if (note.Text.StartsWith("Nenhum")) note.Text = "";
            foreach (var d in Joy.All) { bool any = false; foreach (var b in d.B) any |= b; foreach (var h in d.T) any |= h != 0; if (!any) continue; dev = d; DevGuid = d.Guid; DevName = d.Name; rest = null; Go(0); return; } return; }
        if (!Joy.All.Contains(dev)) { Go(-1); note.Text = "O controle foi desligado. Ligue de novo e recomece."; return; }
        bool held = false; foreach (var b in dev.B) held |= b; foreach (var h in dev.T) held |= h != 0;
        if (rest == null) { if (held) { still = 0; return; } if (++still > 12) { rest = (short[])dev.A.Clone(); still = 0; wait = false; } return; }
        int far = -1, by = 0; for (int i = 0; i < dev.NA; ++i) { int v = Math.Abs(dev.A[i] - rest[i]); if (v > by) { by = v; far = i; } }
        float sx = Map.ContainsKey("stick_right") ? Joy.Val(dev, Map["stick_right"]) : 0, sy = Map.ContainsKey("stick_up") ? Joy.Val(dev, Map["stick_up"]) : 0; if (step == 0 && far >= 0 && by > 2500) sx = Math.Min(1, by / 26000f); if (step == 1 && far >= 0 && by > 2500) sy = Math.Min(1, by / 26000f); view.SX = sx; view.SY = sy;
        view.Down.Clear(); foreach (var q in Map) if (!q.Key.StartsWith("stick") && Joy.Val(dev, q.Value) > .5f) view.Down.Add(q.Key); view.Invalidate();
        if (wait) { if (held || by > 9000) still = 0; else if (++still > 5) wait = false; return; }
        if (step < 2) {   /* guarda o ponto mais longe e fecha quando o analogico volta */
            if (far >= 0 && by > 9000 && (peakAx < 0 || far == peakAx)) { peakAx = far; if (Math.Abs(dev.A[far] - rest[far]) > Math.Abs(peak)) peak = dev.A[far] - rest[far]; }
            if (peakAx >= 0 && by < 5000) { string b = "a" + peakAx + ":" + rest[peakAx] + ":" + (rest[peakAx] + peak); peakAx = -1; peak = 0; Set(b); } return; }
        for (int i = 0; i < dev.NB; ++i) if (dev.B[i]) { Set("b" + i); return; }
        for (int i = 0; i < dev.NH; ++i) foreach (int m in new[] { 1, 2, 4, 8 }) if (dev.T[i] == m) { Set("h" + i + ":" + m); return; }
        for (int i = 0; i < dev.NA; ++i) { int v = dev.A[i] - rest[i]; if (Math.Abs(v) < 16000) continue; string s = "a" + i + ":"; bool stick = false; foreach (var q in Map) if (q.Key.StartsWith("stick") && q.Value.StartsWith(s)) stick = true; if (!stick) { Set(s + rest[i] + ":" + (v > 0 ? 32767 : -32768)); return; } }
    }
}
/* caixa de escolha desenhada por inteiro: a do Windows deixava a borda branca quebrada. A roda do mouse rola a pagina, sem trocar a escolha */
class Lista : ComboBox {
    static readonly Color Fundo = Color.FromArgb(18, 14, 16), Borda = Color.FromArgb(96, 78, 50), Ouro = Color.FromArgb(214, 176, 92), Texto = Color.FromArgb(232, 224, 212), Marca = Color.FromArgb(70, 40, 34); bool sobre;
    [DllImport("user32")] static extern IntPtr SendMessage(IntPtr h, int m, IntPtr w, IntPtr l);
    public Lista() { DrawMode = DrawMode.OwnerDrawFixed; ItemHeight = 20; SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true); }
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics; g.Clear(Fundo); using (var p = new Pen(sobre || Focused || DroppedDown ? Ouro : Borda)) g.DrawRectangle(p, 0, 0, Width - 1, Height - 1);
        TextRenderer.DrawText(g, SelectedItem == null ? "" : GetItemText(SelectedItem), Font, new Rectangle(8, 0, Width - 34, Height), Enabled ? Texto : Borda, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; float x = Width - 17, y = Height / 2f; using (var p = new Pen(Ouro, 1.8f)) g.DrawLines(p, new[] { new PointF(x - 4.5f, y - 2.2f), new PointF(x, y + 2.3f), new PointF(x + 4.5f, y - 2.2f) });
    }
    protected override void OnDrawItem(DrawItemEventArgs e) { if (e.Index < 0) return; bool m = (e.State & DrawItemState.Selected) != 0; using (var f = new SolidBrush(m ? Marca : Fundo)) e.Graphics.FillRectangle(f, e.Bounds); TextRenderer.DrawText(e.Graphics, GetItemText(Items[e.Index]), Font, new Rectangle(e.Bounds.X + 6, e.Bounds.Y, e.Bounds.Width - 6, e.Bounds.Height), m ? Ouro : Texto, TextFormatFlags.VerticalCenter | TextFormatFlags.Left | TextFormatFlags.NoPrefix); }
    protected override void OnMouseEnter(EventArgs e) { sobre = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { sobre = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
    protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }
    protected override void OnSelectedIndexChanged(EventArgs e) { base.OnSelectedIndexChanged(e); Invalidate(); }
    protected override void OnDropDownClosed(EventArgs e) { base.OnDropDownClosed(e); Invalidate(); }
    protected override void WndProc(ref Message m) { if (m.Msg == 0x20A && !DroppedDown) { for (Control c = Parent; c != null; c = c.Parent) if (c is ScrollableControl && ((ScrollableControl)c).VerticalScroll.Visible) { SendMessage(c.Handle, m.Msg, m.WParam, m.LParam); return; } return; } base.WndProc(ref m); }
}
class Launcher : Form {
    const int ORIG = 8; const string GFX = @"patches\cv64_graphics.ini", THR = @"patches\cv64_threading.ini", AUD = @"patches\cv64_audio.ini", HOST = @"mods\host.ini", CAM = @"mods\free_camera\mod.ini", MAP = CAM;
    static readonly Color Back = Color.FromArgb(18, 14, 16), Panel1 = Color.FromArgb(30, 23, 26), Gold = Color.FromArgb(214, 176, 92), Txt = Color.FromArgb(232, 224, 212), Dim = Color.FromArgb(158, 146, 138), Red = Color.FromArgb(140, 24, 28);
    readonly Panel body = new Panel(); readonly Label status = new Label(); readonly Button play = new Button();
    readonly List<Button> tabs = new List<Button>(); readonly ToolTip tip = new ToolTip(); FlowLayoutPanel cur; Gpu gpu; int current;
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

    static Place P(string f, string s, string k) { return new Place(f, s, k); }
    void Save(string v, params Place[] ps) {
        foreach (var p in ps) if (!Ini.Set(p.F, p.S, p.K, v)) { Say("Não consegui gravar " + p.F, true); return; }
        Say(Running() ? "Salvo. Vale na próxima vez que o jogo abrir." : "Salvo.", false);
    }
    void Say(string t, bool bad) { status.ForeColor = bad ? Color.FromArgb(240, 110, 100) : Dim; status.Text = t; }

    Panel Row(string name, string help, Control c) {
        var r = new Panel { Width = 590, Height = 50, BackColor = Panel1, Margin = new Padding(0, 0, 0, 6) };
        r.Controls.Add(new Label { Text = name, ForeColor = Txt, Font = new Font("Segoe UI", 10f), AutoSize = false, Bounds = new Rectangle(12, 6, 350, 20) });
        r.Controls.Add(new Label { Text = help, ForeColor = Dim, Font = new Font("Segoe UI", 8f), AutoSize = false, Bounds = new Rectangle(12, 27, 370, 17) });
        c.Location = new Point(590 - c.Width - 14, (50 - c.Height) / 2); r.Controls.Add(c); cur.Controls.Add(r); return r;
    }
    void Check(string name, string help, string on, string off, bool def, params Place[] ps) {
        string v = Ini.Get(ps[0].F, ps[0].S, ps[0].K, def ? on : off).ToLowerInvariant();
        var c = new CheckBox { Appearance = Appearance.Button, FlatStyle = FlatStyle.Flat, Size = new Size(110, 28), TextAlign = ContentAlignment.MiddleCenter, Checked = v == "1" || v == "true" || v == "yes" };
        Action paint = delegate { c.Text = c.Checked ? "Ligado" : "Desligado"; c.BackColor = c.Checked ? Red : Back; c.ForeColor = c.Checked ? Color.White : Dim; c.FlatAppearance.CheckedBackColor = Red; c.FlatAppearance.BorderColor = c.Checked ? Gold : Dim; };
        paint(); c.CheckedChanged += delegate { paint(); Save(c.Checked ? on : off, ps); }; Row(name, help, c);
    }
    /* values: "text=stored", stored may hold several values split by '|', one per place */
    void Pick(string name, string help, string[] items, string def, params Place[] ps) {
        var c = new Lista { DropDownStyle = ComboBoxStyle.DropDownList, Width = 190, FlatStyle = FlatStyle.Flat, BackColor = Back, ForeColor = Txt, Font = new Font("Segoe UI", 9.5f) };
        string v = Ini.Get(ps[0].F, ps[0].S, ps[0].K, def); var st = new List<string>();
        foreach (var i in items) { int e = i.LastIndexOf('='); c.Items.Add(i.Substring(0, e)); st.Add(i.Substring(e + 1)); if (string.Equals(st[st.Count - 1].Split('|')[0], v, StringComparison.OrdinalIgnoreCase)) c.SelectedIndex = c.Items.Count - 1; }
        if (c.SelectedIndex < 0) { c.Items.Add(v + " (atual)"); st.Add(v); c.SelectedIndex = c.Items.Count - 1; }
        c.SelectedIndexChanged += delegate { var a = st[c.SelectedIndex].Split('|'); for (int i = 0; i < ps.Length; ++i) Save(a[Math.Min(i, a.Length - 1)], ps[i]); };
        c.MouseWheel += delegate(object o, MouseEventArgs e) { if (!c.DroppedDown) ((HandledMouseEventArgs)e).Handled = true; }; Row(name, help, c);
    }
    void Slide(string name, string help, double min, double max, double step, string fmt, double def, Place p, string unit, double shown) {
        var box = new Panel { Size = new Size(200, 34) }; int n = (int)Math.Round((max - min) / step); double v;
        if (!double.TryParse(Ini.Get(p.F, p.S, p.K, def.ToString(Inv)), NumberStyles.Float, Inv, out v)) v = def;
        var t = new TrackBar { Minimum = 0, Maximum = n, TickStyle = TickStyle.None, AutoSize = false, Bounds = new Rectangle(0, 4, 146, 28), BackColor = Panel1, Value = Math.Max(0, Math.Min(n, (int)Math.Round((v - min) / step))) };
        var l = new Label { ForeColor = Gold, Bounds = new Rectangle(146, 8, 54, 20), TextAlign = ContentAlignment.MiddleRight };
        Action show = delegate { l.Text = ((min + t.Value * step) * shown).ToString("0.##", Inv) + unit; }; show();
        var wait = new Timer { Interval = 250 }; wait.Tick += delegate { wait.Stop(); Save((min + t.Value * step).ToString(fmt, Inv), p); };
        t.ValueChanged += delegate { show(); wait.Stop(); wait.Start(); }; t.Disposed += delegate { if (wait.Enabled) { wait.Stop(); Save((min + t.Value * step).ToString(fmt, Inv), p); } };
        t.MouseWheel += delegate(object o, MouseEventArgs e) { ((HandledMouseEventArgs)e).Handled = true; };
        box.Controls.Add(t); box.Controls.Add(l); Row(name, help, box);
    }
    void Head(string t) { cur.Controls.Add(new Label { Text = t, ForeColor = Gold, Font = new Font("Georgia", 12f, FontStyle.Bold), AutoSize = false, Size = new Size(590, 30), TextAlign = ContentAlignment.BottomLeft, Margin = new Padding(0, 2, 0, 6) }); }

    void General() {
        Head("Jogo");
        Pick("Idioma dos textos", "Falas, placas, itens e menus.", new[] { "Português (Brasil)=1", "Original (inglês)=0" }, "1", P(@"mods\translation_ptbr\mod.ini", "Mod", "Enabled"));
        Check("Pular cenas sozinho", "Desligado: aperte Enter (Start no controle) para pular quando quiser.", "1", "0", false, P(@"mods\skip_cutscenes\mod.ini", "Skip", "auto_skip"));
        Check("Remover as lentidões do N64", "Mantém o jogo no ritmo certo em cenas pesadas.", "1", "0", true, P(@"mods\overclock\mod.ini", "Mod", "Enabled"));
        Pick("Armas secundárias", "Troca com Tab ou 5 a 8. Sem cristais, perde a que está em uso.", new[] { "Só as já encontradas=0", "Todas desde o início=1", "Uma por vez, como no original=2" }, "0", P(CAM, "Aim", "subweapon_choice"));
        Head("Tela do jogo");
        Pick("Tutorial", "Avisos curtos, cada um na hora em que é útil.", new[] { "Desligado=0", "Só em jogo novo=1", "Sempre que abrir o jogo=2" }, "1", P(MAP, "Tutorial", "enabled"));
        Check("Minimapa", "Mapa redondo no canto. Tecla M liga e desliga na hora.", "1", "0", true, P(MAP, "MiniMap", "enabled"));
        Check("Guia no minimapa", "Marca dourada mostra para onde ir.", "1", "0", true, P(MAP, "MiniMap", "guide"));
        Check("Texto do objetivo", "Escreve em cima do minimapa o que fazer agora.", "1", "0", true, P(MAP, "MiniMap", "guide_text"));
        Check("Inimigos no minimapa", "Pontos vermelhos.", "1", "0", true, P(MAP, "MiniMap", "enemies"));
        Check("Minimapa gira com a câmera", "Desligado: o norte fica sempre para cima.", "1", "0", true, P(MAP, "MiniMap", "rotate"));
        Check("Barra de vida nova", "Desligado: a barra original do jogo.", "1", "0", true, P(CAM, "HudBar", "enabled"));
    }
    void Cheats() {
        Head("Cheats");
        Check("Especial infinito", "Desligado: a barra enche matando inimigos.", "1", "0", false, P(CAM, "SpecialBar", "infinite"));
        Check("Armas e munição infinitas", "Já começa com uma arma na mão, e as joias se repõem.", "1", "0", true, P(@"mods\test_items\mod.ini", "Mod", "Enabled"));
        Pick("Arma inicial", "Vale com a opção acima ligada. Troque no jogo com Tab ou 5 a 8.", new[] { "Faca=1", "Água benta=2", "Cruz=3", "Machado=4" }, "2", P(@"mods\test_items\mod.ini", "Items", "subweapon"));
        Pick("Joias vermelhas", "Munição das armas secundárias.", new[] { "10=10", "50=50", "99=99" }, "50", P(@"mods\test_items\mod.ini", "Items", "red_jewels"));
    }
    void Video() {
        Head("Placa de vídeo");
        var b = new Button { Text = "Usar recomendado", FlatStyle = FlatStyle.Flat, Size = new Size(150, 30), ForeColor = Gold, BackColor = Back }; b.Click += delegate { Recommend(); };
        Row(gpu.Name, gpu.Vendor + (gpu.Mb > 0 ? ", " + Math.Round(gpu.Mb / 1024.0, 1) + " GB de vídeo" : "") + ", tela de " + Screen.PrimaryScreen.Bounds.Width + "x" + Screen.PrimaryScreen.Bounds.Height, b);
        Head("Janela");
        Check("Tela cheia", "Alt+Enter também alterna durante o jogo.", "1", "0", true, P(HOST, "Window", "fullscreen"));
        Check("Widescreen verdadeiro", "Mostra mais cenário dos lados. Desligado: estica o 4:3.", "1", "0", true, P(HOST, "Window", "wide"));
        Pick("Tamanho da janela", "Quando não está em tela cheia.", new[] { "Padrão do jogo=0|0", "1280 x 720=1280|720", "1600 x 900=1600|900", "1920 x 1080=1920|1080", "2560 x 1440=2560|1440" }, "0", P(HOST, "Window", "width"), P(HOST, "Window", "height"));
        Head("Informações na tela");
        Slide("Tamanho", "Vida, itens, minimapa e avisos.", 50, 130, 10, "0", 100, P(HOST, "Hud", "size"), "%", 1);
        Check("Vida do chefe no centro", "Desligado: no canto, como no original.", "1", "0", true, P(HOST, "Hud", "boss_center"));
        Head("Imagem");
        Pick("Resolução interna", "Nitidez dos modelos. É o que mais pesa na placa.", new[] { "2x (480p)=2", "3x (720p)=3", "4x (960p)=4", "5x (1200p)=5", "6x (1440p)=6", "8x (1920p)=8" }, "4", P(GFX, "Quality", "native_res_factor"), P(GFX, "Quality", "internal_scale"));
        Pick("Suavizar serrilhado", "FXAA é leve. MSAA é mais limpo e pesa mais.", new[] { "Desligado=0|0|false|NONE", "FXAA=0|0|true|FXAA", "MSAA 2x=2|2|false|NONE", "MSAA 4x=4|4|false|NONE", "MSAA 8x=8|8|false|NONE" }, "0", P(HOST, "Keep", "Quality.multisampling"), P(GFX, "Quality", "multisampling"), P(GFX, "Quality", "fxaa"), P(GFX, "Quality", "anti_aliasing"));
        Pick("Texturas ao longe", "Filtro anisotrópico: chão e paredes nítidos na distância.", new[] { "Desligado=0", "4x=4", "8x=8", "16x=16" }, "0", P(HOST, "Keep", "Quality.anisotropy"), P(GFX, "Quality", "anisotropy"));
        Pick("Filtro de textura", "3 pontos é o visual do N64.", new[] { "3 pontos (N64)=0|TRILINEAR", "Suave (bilinear)=1|LINEAR" }, "0", P(GFX, "Quality", "bilinear_mode"), P(GFX, "Quality", "texture_filter"));
        Check("Texturas em HD", "Usa o pacote da pasta assets.", "true", "false", true, P(GFX, "Enhancements", "tx_hires_enable"), P(GFX, "Enhancements", "enable_hd_textures"));
        Pick("Texturas sem versão HD", "Como tratar as que o pacote não cobre.", new[] { "Originais=0", "Suavizadas (xBRZ)=3" }, "0", P(HOST, "Graphics", "tx_enhancement_mode"));
        Check("Letras em alta definição", "Redesenha os textos do jogo com a fonte gótica.", "1", "0", true, P(HOST, "Graphics", "hd_text"));
        Check("Modelos mais redondos", "Arredonda personagens, inimigos e itens.", "1", "0", true, P(HOST, "Graphics", "round_models"));
        Check("Cabelos detalhados", "Fios finos e brilho no Reinhardt e na Carrie. Pede o pacote HD.", "1", "0", true, P(HOST, "Graphics", "hair"));
        Check("Luz estilo capa do jogo", "Volume e contorno nos personagens. Usa os modelos redondos.", "1", "0", true, P(HOST, "Graphics", "art_light"));
        Pick("Memória para texturas", "Mais memória, menos carregamento no meio do jogo.", new[] { "256 MB=256", "512 MB=512", "1 GB=1024", "2 GB=2048" }, "512", P(HOST, "Graphics", "texture_cache_mb"));
        Head("Fluidez");
        Check("Imagem a 60 quadros", "Cria a imagem do meio entre dois quadros do jogo. Desligado: 30, como no N64.", "1", "0", true, P(HOST, "Pacing", "smooth_60"));
        Check("Sincronizar com o monitor", "Movimento mais liso em telas de 60 Hz.", "true", "false", true, P(GFX, "Quality", "vsync"));
        Check("Vídeo em outra thread", "Só ligue se faltar desempenho: pode travar ao fechar.", "true", "false", false, P(THR, "Threading", "enable_async_graphics"), P(GFX, "Performance", "threaded_video"));
    }
    /* ---- ORIGINAL MODE ---- */
    static bool Orig { get { return Ini.Get(HOST, "Original", "enabled", "0") == "1"; } }
    void SetOrig(bool on) { Save(on ? "1" : "0", P(HOST, "Original", "enabled")); OrigLook(); int y = -cur.AutoScrollPosition.Y; BeginInvoke(new Action(delegate { Show(current); cur.AutoScrollPosition = new Point(0, y); Say((on ? "ORIGINAL MODE ligado: o jogo abre como no Nintendo 64." : "ORIGINAL MODE desligado: as melhorias voltam como você deixou.") + (Running() ? " Feche e abra o jogo." : ""), false); })); }
    void OrigLook() { bool o = Orig; play.Text = o ? "Jogar original" : "Jogar"; play.Font = new Font("Georgia", o ? 12.5f : 15f, FontStyle.Bold); if (tabs.Count > ORIG) tabs[ORIG].Text = o ? "ORIGINAL MODE  ●" : "ORIGINAL MODE"; }
    /* nas outras paginas, com o modo ligado */
    void OrigNote() {
        if (!Orig) return; var r = new Panel { Width = 590, Height = 44, BackColor = Color.FromArgb(70, 40, 34), Margin = new Padding(0, 4, 0, 4) };
        r.Controls.Add(new Label { Text = "ORIGINAL MODE ligado: o que está aqui fica guardado e só vale quando você desligar.", ForeColor = Txt, Font = new Font("Segoe UI", 9f), Bounds = new Rectangle(12, 4, 430, 36), TextAlign = ContentAlignment.MiddleLeft });
        var b = new Button { Text = "Desligar", FlatStyle = FlatStyle.Flat, Bounds = new Rectangle(464, 8, 112, 28), ForeColor = Gold, BackColor = Back }; b.Click += delegate { SetOrig(false); }; r.Controls.Add(b); cur.Controls.Add(r); }
    N64View n64; Label n64Stat; string n64Was = "";
    void OriginalPage() {
        Head("ORIGINAL MODE"); bool on = Orig;
        var b = new Button { Text = on ? "Ligado" : "Desligado", FlatStyle = FlatStyle.Flat, Size = new Size(130, 32), BackColor = on ? Red : Back, ForeColor = on ? Color.White : Dim, Font = new Font("Segoe UI", 10f, FontStyle.Bold) }; b.FlatAppearance.BorderColor = on ? Gold : Dim; b.Click += delegate { SetOrig(!Orig); };
        Row("Jogar como no Nintendo 64", "Desliga as melhorias. Ao desmarcar, elas voltam como você salvou.", b);
        Head("Opcionais");
        Check("Tradução para português", "Desligado: textos originais em inglês.", "1", "0", true, P(HOST, "Original", "translation"));
        Check("Texturas em HD", "Aparecem melhor com a resolução em 3x ou mais.", "1", "0", false, P(HOST, "Original", "hd_textures"));
        Pick("Resolução", "Nitidez da imagem do jogo.", new[] { "Original (240p)=1", "2x (480p)=2", "3x (720p)=3", "4x (960p)=4", "5x (1200p)=5", "6x (1440p)=6", "8x (1920p)=8" }, "1", P(HOST, "Original", "resolution"));
        Pick("Tirar o serrilhado", "Para sumir de vez, use também a resolução em 3x ou mais.", new[] { "Desligado=0", "FXAA=1", "MSAA 2x=2", "MSAA 4x=4", "MSAA 8x=8" }, "0", P(HOST, "Original", "antialias"));
        Pick("Formato da tela", "4:3 deixa faixas pretas nos lados, como era a imagem da TV.", new[] { "4:3, como na TV=0", "Esticar na tela toda=1", "Widescreen verdadeiro=2" }, "0", P(HOST, "Original", "shape"));
        Head("Controle do Nintendo 64"); string guid = Ini.Get(HOST, "N64", "guid", ""), nm = Ini.Get(HOST, "N64", "name", "");
        var go = new Button { Text = guid == "" ? "Configurar" : "Refazer", FlatStyle = FlatStyle.Flat, Size = new Size(130, 30), ForeColor = Gold, BackColor = Back }; go.Click += delegate { Guide(); };
        var rw = Row(guid == "" ? "Configurar passo a passo" : nm, guid == "" ? "Com adaptador USB ou controle compatível. Um botão por vez." : "", go); n64Stat = (Label)rw.Controls[1];
        n64 = new N64View { Size = new Size(590, 246), BackColor = Panel1, Table = true, Margin = new Padding(0, 0, 0, 6) }; cur.Controls.Add(n64); n64Was = "";
        Slide("Zona morta", "Aumente se o personagem anda sozinho com o analógico solto.", 0, 40, 1, "0", 8, P(HOST, "N64", "deadzone"), "%", 1);
        Slide("Sensibilidade do analógico", "Aumente se um analógico gasto não chega a correr.", 50, 150, 5, "0", 100, P(HOST, "N64", "sensitivity"), "%", 1);
        if (guid != "") { var x = new Button { Text = "Apagar", FlatStyle = FlatStyle.Flat, Size = new Size(130, 30), ForeColor = Gold, BackColor = Back }; x.Click += delegate { foreach (var q in new[] { "guid", "name", "stick_right", "stick_up" }) Ini.Set(HOST, "N64", q, ""); foreach (var q in N64.Btn) Ini.Set(HOST, "N64", q.Split('|')[0], ""); Later("Configuração do controle apagada."); }; Row("Apagar a configuração", "O jogo volta a usar o controle comum.", x); }
        N64Step();
    }
    void Guide() {
        if (Running()) { Say("Feche o jogo antes de configurar o controle.", true); return; }
        Pad.Stop(); using (var g = new Guia()) if (g.ShowDialog(this) == DialogResult.OK) SaveGuide(g); else Say("Configuração cancelada. Nada mudou.", false);
    }
    void SaveGuide(Guia g) { bool ok = Ini.Set(HOST, "N64", "guid", g.DevGuid) & Ini.Set(HOST, "N64", "name", g.DevName); var ks = new List<string> { "stick_right", "stick_up" }; foreach (var q in N64.Btn) ks.Add(q.Split('|')[0]); foreach (var k in ks) ok &= Ini.Set(HOST, "N64", k, g.Map.ContainsKey(k) ? g.Map[k] : ""); if (ok) Later("Controle configurado. Teste no desenho."); else Say("Não consegui gravar " + HOST, true); }
    /* o desenho ao vivo: o controle do guia ou, sem ele, um controle comum nos lugares mais parecidos */
    static readonly string[] Comum = { "a=a", "x=b", "b=c_down", "y=c_left", "lt=z", "rt=r", "rb=r", "lb=l", "up=d_up", "down=d_down", "left=d_left", "right=d_right" };
    void N64Step() {
        if (n64 == null || n64.IsDisposed) return; string guid = Ini.Get(HOST, "N64", "guid", ""), st; n64.Down.Clear(); n64.SX = n64.SY = 0; if (padBusy) { st = "Com o jogo aberto, o controle é só dele."; Joy.Stop(); }
        else { Joy.Read(); var d = guid == "" ? null : Joy.All.Find(q => q.Guid == guid);
            if (d != null) { st = "Conectado. Aperte os botões para testar."; foreach (var q in N64.Btn) { var k = q.Split('|')[0]; if (Joy.Val(d, Ini.Get(HOST, "N64", k, "")) > .5f) n64.Down.Add(k); } n64.SX = Joy.Val(d, Ini.Get(HOST, "N64", "stick_right", "")); n64.SY = Joy.Val(d, Ini.Get(HOST, "N64", "stick_up", "")); }
            else { st = guid != "" ? "Desconectado. Ligue o controle para testar." : Pad.Kind > 0 ? "Sem guia, o controle de " + Marca3[Pad.Kind] + " funciona nos lugares mais parecidos." : "Com adaptador USB ou controle compatível. Um botão por vez.";
                if (Pad.Kind > 0) { foreach (var q in Comum) { var p = q.Split('='); if (Pad.Down.Contains(p[0])) n64.Down.Add(p[1]); } if (Pad.Start) n64.Down.Add("start"); if (Pad.Ax[2] > 16000) n64.Down.Add("c_right"); if (Pad.Ax[2] < -16000) n64.Down.Add("c_left"); if (Pad.Ax[3] > 16000) n64.Down.Add("c_down"); if (Pad.Ax[3] < -16000) n64.Down.Add("c_up"); n64.SX = Pad.Ax[0] / 32767f; n64.SY = -Pad.Ax[1] / 32767f; } } }
        int dz, sn; if (!int.TryParse(Ini.Get(HOST, "N64", "deadzone", "8"), out dz)) dz = 8; if (!int.TryParse(Ini.Get(HOST, "N64", "sensitivity", "100"), out sn)) sn = 100; float vx = n64.SX, vy = n64.SY; N64.Stick(ref vx, ref vy, dz / 100.0, sn / 100.0); n64.SX = vx; n64.SY = vy;
        if (n64Stat.Text != st) n64Stat.Text = st; string now = string.Join(" ", n64.Down) + (int)(n64.SX * 40) + "," + (int)(n64.SY * 40); if (now != n64Was) { n64Was = now; n64.Invalidate(); }
    }
    void Sound() { Head("Som"); Slide("Volume", "Muda na hora, até com o jogo aberto.", 0, 1, 0.05, "0.00", 1, P(AUD, "Volume", "master"), "%", 100); }
    void Seal(string file, string title, string text, string link) {
        var r = new Panel { Size = new Size(590, 190), BackColor = Panel1, Margin = new Padding(0, 0, 0, 10) };
        try { r.Controls.Add(new PictureBox { Image = Image.FromFile(Ini.PathOf("assets\\" + file)), SizeMode = PictureBoxSizeMode.Zoom, Bounds = new Rectangle(14, 10, 170, 170) }); } catch (Exception) { }
        r.Controls.Add(new Label { Text = title, ForeColor = Gold, Font = new Font("Georgia", 14f, FontStyle.Bold), Bounds = new Rectangle(204, 30, 370, 30) });
        r.Controls.Add(new Label { Text = text, ForeColor = Txt, Font = new Font("Segoe UI", 10f), Bounds = new Rectangle(204, 64, 370, 66) });
        if (link != null) { var l = new LinkLabel { Text = link, LinkColor = Gold, ActiveLinkColor = Color.White, Font = new Font("Segoe UI", 11f), Bounds = new Rectangle(246, 136, 328, 26) }; var yt = new PictureBox { Bounds = new Rectangle(204, 134, 36, 26), Cursor = Cursors.Hand }; yt.Paint += (o, a) => { var g = a.Graphics; g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; using (var gp = new System.Drawing.Drawing2D.GraphicsPath()) { gp.AddArc(0, 0, 12, 12, 180, 90); gp.AddArc(23, 0, 12, 12, 270, 90); gp.AddArc(23, 13, 12, 12, 0, 90); gp.AddArc(0, 13, 12, 12, 90, 90); gp.CloseFigure(); g.FillPath(Brushes.Red, gp); } g.FillPolygon(Brushes.White, new[] { new PointF(14, 7), new PointF(23.5f, 12.5f), new PointF(14, 18) }); }; yt.Click += delegate { try { Process.Start("https://www.youtube.com/" + link); } catch (Exception e) { Say(e.Message, true); } }; r.Controls.Add(yt); l.LinkClicked += delegate { try { Process.Start("https://www.youtube.com/" + link); } catch (Exception e) { Say(e.Message, true); } }; r.Controls.Add(l); }
        cur.Controls.Add(r);
    }
    void Credits() {
        Head("Créditos");
        Seal("spacefarer_selo.png", "Spacefarer Retro Remasters", "Base do projeto: o primeiro remaster para PC e o código-fonte dele.", null);
        Seal("toca_do_tatu.png", "Toca do Tatu", "Melhorias: câmera e mira modernas, esquiva, especiais, minimapa, tradução para PT-BR, letras em alta definição, som, fluidez e este launcher.", "@Toca_Tatu");
    }
    void CameraPage() {
        Head("Câmera");
        Check("Câmera, mira e especiais", "Desligado: retira todo esse conjunto. Para só mudar a câmera, use o estilo.", "1", "0", true, P(CAM, "Mod", "Enabled"));
        Pick("Estilo da câmera", "No jogo, V, ou o botão do controle, troca na hora.", new[] { "3D livre=0", "Original: Normal=1", "Original: Ação=2", "Original: Batalha=3" }, "0", P(CAM, "Camera", "style"));
        Check("Respeitar câmeras fixas", "No estilo 3D livre, o jogo assume em certas plataformas e salas.", "1", "0", true, P(CAM, "Camera", "keep_fixed_cameras"));
        Slide("Velocidade do mouse", "", 0.1, 2, 0.05, "0.00", 0.6, P(CAM, "Camera", "mouse_speed"), "", 1);
        Slide("Velocidade do analógico", "", 60, 360, 10, "0", 180, P(CAM, "Camera", "stick_speed"), "", 1);
        Slide("Distância da câmera", "", 40, 110, 5, "0", 65, P(CAM, "Camera", "distance"), "", 1);
        Check("Inverter mouse na vertical", "", "1", "0", false, P(CAM, "Camera", "mouse_invert_y"));
        Check("Inverter analógico na vertical", "", "1", "0", false, P(CAM, "Camera", "invert_y"));
        Check("Colisão com paredes", "A câmera se aproxima só em paredes altas.", "1", "0", true, P(CAM, "Collision", "enabled"));
        Check("Personagem transparente de perto", "", "1", "0", true, P(CAM, "Collision", "fade_player"));
        Head("Trava no inimigo");
        Check("Travar com Q fora da mira", "A câmera acompanha o inimigo. Q ou olhar para longe solta. A roda troca de alvo.", "1", "0", true, P(CAM, "LockOn", "enabled"));
        Check("Passar para o próximo inimigo", "Ao derrotar o alvo, trava no mais próximo. Desligado: a câmera fica livre.", "1", "0", false, P(CAM, "LockOn", "next_target"));
        Check("Câmera livre nas lutas", "Com inimigos por perto, a câmera fixa do lugar não assume.", "1", "0", true, P(CAM, "LockOn", "free_in_fights"));
        Slide("Velocidade da câmera na trava", "", 2, 12, 1, "0", 6, P(CAM, "LockOn", "camera_speed"), "", 1);
        Slide("Tamanho do alvo", "", 0.6, 1.8, 0.1, "0.0", 1, P(CAM, "LockOn", "mark_size"), "%", 100);
        Head("Mira sobre o ombro");
        Slide("Distância do ombro", "Botão do meio do mouse troca de lado.", 2, 10, 0.5, "0.0", 5, P(CAM, "Aim", "shoulder_offset"), "", 1);
        Slide("Tamanho do retículo", "", 3, 16, 1, "0", 7, P(CAM, "Aim", "reticle_size"), "", 1);
        Check("Travar no inimigo com a roda", "Role a roda do mouse para travar e trocar de alvo.", "1", "0", true, P(CAM, "Aim", "lock_wheel"));
    }
    /* controller: one button per action, mods\\host.ini [Pad]. Same places on every controller, only the names change */
    static readonly string[] PadBtn = { "a=X  /  A  /  B", "b=Círculo  /  B  /  A", "x=Quadrado  /  X  /  Y", "y=Triângulo  /  Y  /  X", "lb=L1  /  LB  /  L", "rb=R1  /  RB  /  R", "lt=L2  /  LT  /  ZL", "rt=R2  /  RT  /  ZR", "l3=L3 (apertar analógico)", "r3=R3 (apertar analógico)", "up=Direcional para cima", "down=Direcional para baixo", "left=Direcional esquerda", "right=Direcional direita", "back=Touchpad  /  View  /  −", "none=Nenhum" };
    static readonly string[] PadAct = { "jump|a|Pular|Na mira, com uma direção, esquiva.", "crouch|b|Abaixar|Andando, desliza.", "attack|rt|Atacar|Chicote do Reinhardt, magia da Carrie. Com a mira, atira.", "short_attack|x|Ataque curto|Golpe de perto. Pode dividir o botão com Pegar e usar.", "aim|lt|Mira precisa|Segure. Câmera sobre o ombro.",
        "subweapon|rb|Arma secundária|Arremessa a arma em uso.", "weapon_prev|none|Arma anterior|Troca a arma secundária.", "weapon_next|up|Próxima arma|Troca a arma secundária.", "walk|lb|Andar devagar|Segure. Não cai; na beira, o botão de usar desce.", "run|l3|Correr|Um clique andando; para ao soltar o analógico.", "use|x|Pegar e usar|Itens, portas e alavancas. Vem antes do ataque curto.",
        "lock|r3|Travar no inimigo|Trava e solta. O analógico direito também troca de alvo.", "target_prev|left|Adversário anterior|Com um inimigo travado.", "target_next|right|Próximo adversário|Com um inimigo travado.", "special|y|Especial|Com a barra cheia e o personagem parado.", "camera_style|down|Trocar a câmera|3D livre, Normal, Ação e Batalha.", "map|l3|Minimapa|Mostra e esconde. No botão de correr, só com o personagem parado.", "shoulder|none|Trocar de ombro|Durante a mira." };
    static bool Share(string a, string b) { return a == "use" && b == "short_attack" || a == "run" && b == "map"; }   /* pairs that may live on one button */
    readonly Dictionary<string, Panel> padRows = new Dictionary<string, Panel>(); readonly Label padSide = new Label(); readonly System.Windows.Forms.Timer padTimer = new System.Windows.Forms.Timer { Interval = 40 }; int padKind, padTick; bool padBusy; string padWas = "";
    static readonly string[] Marca3 = { "", "PlayStation", "Xbox", "Switch" };
    /* so o nome do controle ligado; sem controle, os tres */
    static string PadName(string t) { var q = t.Split(new[] { " / " }, StringSplitOptions.None); return Pad.Kind > 0 && q.Length == 3 ? q[Pad.Kind - 1].Trim() : t; }
    void PadStep() {
        if (!Enabled) return; if (padTick++ % 25 == 0) padBusy = Running(); if (padBusy) Pad.Stop(); else Pad.Read(); if (current == ORIG) N64Step(); else Joy.Stop();   /* com o jogo aberto, o controle e so dele */
        if (Pad.Kind != padKind) { padKind = Pad.Kind; padWas = ""; if (current == 5 && !IsDropped(cur)) { int y = -cur.AutoScrollPosition.Y; Show(5); cur.AutoScrollPosition = new Point(0, y); } PadSide(); }
        if (current != 5) return; string now = string.Join(" ", Pad.Down); if (now == padWas) return; padWas = now; Panel first = null;
        foreach (var a in PadAct) { var f = a.Split('|'); Panel r; if (!padRows.TryGetValue(f[0], out r) || r.IsDisposed) continue; bool d = Pad.Down.Contains(Ini.Get(HOST, "Pad", f[0], f[1]).ToLowerInvariant()); r.BackColor = d ? Color.FromArgb(92, 30, 30) : Panel1; r.Controls[0].ForeColor = d ? Gold : Txt; if (d && first == null) first = r; }
        if (first != null && !IsDropped(cur)) cur.ScrollControlIntoView(first);
    }
    static bool IsDropped(Control c) { foreach (Control x in c.Controls) if (x is ComboBox && ((ComboBox)x).DroppedDown || IsDropped(x)) return true; return false; }
    void PadSide() { padSide.Text = Pad.Kind > 0 ? "● Controle: " + Marca3[Pad.Kind] : "○ Sem controle"; padSide.ForeColor = Pad.Kind > 0 ? Gold : Dim; }
    void PadPage() {
        Head("Controle"); padRows.Clear();
        var b = new Button { Text = "Voltar ao padrão", FlatStyle = FlatStyle.Flat, Size = new Size(150, 30), ForeColor = Gold, BackColor = Back }; b.Click += delegate { foreach (var a in PadAct) { var f = a.Split('|'); Save(f[1], P(HOST, "Pad", f[0])); } Later("Controle no padrão."); };
        Row(Pad.Kind > 0 ? (Pad.Name == "" ? "Controle de " + Marca3[Pad.Kind] : Pad.Name) + " conectado" : "Nenhum controle conectado", Pad.Kind > 0 ? "Aperte um botão: a ação dele acende na lista." : "Conecte por cabo ou Bluetooth. Nomes: PlayStation / Xbox / Switch.", b);
        foreach (var a in PadAct) { var f = a.Split('|'); string key = f[0], had = Ini.Get(HOST, "Pad", key, f[1]).ToLowerInvariant();
            var c = new Lista { DropDownStyle = ComboBoxStyle.DropDownList, Width = 200, MaxDropDownItems = 16, FlatStyle = FlatStyle.Flat, BackColor = Back, ForeColor = Txt, Font = new Font("Segoe UI", 9.5f) };
            foreach (var q in PadBtn) { int e = q.IndexOf('='); c.Items.Add(PadName(q.Substring(e + 1))); if (q.Substring(0, e) == had) c.SelectedIndex = c.Items.Count - 1; }
            if (c.SelectedIndex < 0) for (int i = 0; i < PadBtn.Length; ++i) if (PadBtn[i].StartsWith(f[1] + "=")) { c.SelectedIndex = i; had = f[1]; }
            c.SelectedIndexChanged += delegate { string now = PadBtn[c.SelectedIndex]; now = now.Substring(0, now.IndexOf('=')); string other = null;
                /* the button was doing something else: the two actions trade places */
                if (now != "none") foreach (var o in PadAct) { var g = o.Split('|'); if (g[0] != key && !Share(key, g[0]) && !Share(g[0], key) && Ini.Get(HOST, "Pad", g[0], g[1]).ToLowerInvariant() == now) { Save(had, P(HOST, "Pad", g[0])); other = g[2]; } }
                Save(now, P(HOST, "Pad", key)); had = now; if (other != null) Later("Trocado de lugar com: " + other + "."); };
            c.MouseWheel += delegate(object o, MouseEventArgs e) { if (!c.DroppedDown) ((HandledMouseEventArgs)e).Handled = true; }; padRows[key] = Row(f[2], f[3], c); }
        Head("Sempre iguais");
        foreach (var s in new[] { "Analógico esquerdo=Andar", "Analógico direito=Câmera", "Options / Menu / +=Abrir o menu do jogo", "X / A / B=Nos menus, selecionar", "Círculo / B / A=Nos menus, voltar" }) {
            int e = s.IndexOf('='); Row(s.Substring(e + 1), "", new Label { Text = PadName(s.Substring(0, e)), ForeColor = Gold, Size = new Size(190, 22), TextAlign = ContentAlignment.MiddleRight });
        }
    }
    /* draws the page again, after the control that asked for it is done, at the same place */
    void Later(string say) { BeginInvoke(new Action(delegate { int y = -cur.AutoScrollPosition.Y; Show(current); cur.AutoScrollPosition = new Point(0, y); Say(say + (Running() ? " Vale na próxima vez que o jogo abrir." : " Salvo."), false); })); }
    void Keys() {
        Head("Movimento");
        Slide("Velocidade da corrida (Shift)", "Em relação à corrida normal. 100% desliga.", 1, 1.8, 0.05, "0.00", 1.4, P(CAM, "Movement", "run_speed"), "%", 100);
        Head("Menus");
        Check("Mouse nos menus", "Aponte para escolher, clique para confirmar, botão direito volta.", "1", "0", true, P(HOST, "Input", "menu_mouse"));
        Check("Mostrar os botões nos menus", "Nos cantos de baixo: mover, selecionar e voltar.", "1", "0", true, P(HOST, "Input", "menu_keys"));
        Pick("Desenho dos botões", "Automático segue o que você usou por último: teclado ou controle.", new[] { "Automático=0", "PlayStation=1", "Xbox=2", "Switch=3", "Teclado e mouse=4" }, "0", P(HOST, "Input", "button_icons"));
        Head("Teclas");
        foreach (var s in new[] { "A, S, D, W=Andar", "Shift=Correr", "Ctrl esquerdo=Andar devagar, sem cair; na beira, E desce", "Espaço=Pulo; na mira, com uma direção, esquiva", "C=Abaixar e deslizar", "Botão esquerdo do mouse=Atacar", "Botão direito do mouse=Mira precisa (sobre o ombro)", "Q=Travar no inimigo e soltar", "Roda do mouse=Troca o inimigo travado", "1=Câmera 3D livre", "2, 3, 4=Câmeras originais: Normal, Ação, Batalha", "V=Passar para o próximo estilo de câmera", "E=Pegar itens e usar", "F=Arma secundária", "R=Ataque curto", "Tab=Alternar entre as armas secundárias", "5, 6, 7, 8=Faca, machado, cruz, água benta", "Print Screen=Salva a imagem do jogo na pasta capturas", "Botão do meio=Troca o ombro", "Enter=Inventário e pausa; nos menus, selecionar", "Enter, na cutscene=Pular a cena", "Espaço=Nos menus, também seleciona", "Esc=Nos menus, voltar", "G=Especial, com o personagem parado", "M=Minimapa", "Alt + Enter=Tela cheia" }) {
            int e = s.IndexOf('='); Row(s.Substring(e + 1), "", new Label { Text = s.Substring(0, e), ForeColor = Gold, Size = new Size(190, 22), TextAlign = ContentAlignment.MiddleRight });
        }
    }
    void Recommend() {
        int h = Screen.PrimaryScreen.Bounds.Height; bool weak = gpu.Mb > 0 && gpu.Mb < 2000, mid = gpu.Mb >= 2000 && gpu.Mb < 5500 || gpu.Mb == 0;
        int f = weak ? 2 : mid ? 3 : h >= 1440 ? 6 : 5; string an = weak ? "0" : mid ? "8" : "16", cache = weak ? "256" : mid ? "512" : "1024";
        Save(f.ToString(), P(GFX, "Quality", "native_res_factor"), P(GFX, "Quality", "internal_scale")); Save(an, P(HOST, "Keep", "Quality.anisotropy"), P(GFX, "Quality", "anisotropy"));
        Save("0", P(HOST, "Keep", "Quality.multisampling"), P(GFX, "Quality", "multisampling")); Save(weak ? "false" : "true", P(GFX, "Quality", "fxaa")); Save(weak ? "NONE" : "FXAA", P(GFX, "Quality", "anti_aliasing"));
        Save(cache, P(HOST, "Graphics", "texture_cache_mb")); Save("true", P(GFX, "Quality", "vsync")); Save("false", P(THR, "Threading", "enable_async_graphics"), P(GFX, "Performance", "threaded_video"));
        Show(current); Say("Ajustes recomendados para " + gpu.Name + " salvos.", false);
    }
    static Gpu FindGpu() {
        var best = new Gpu();
        try { using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
            foreach (var n in k.GetSubKeyNames()) { try { using (var s = k.OpenSubKey(n)) {
                var name = s == null ? null : s.GetValue("DriverDesc") as string; if (name == null) continue; long mb = 0; object q = s.GetValue("HardwareInformation.qwMemorySize");
                if (q is long) mb = (long)q >> 20; else { q = s.GetValue("HardwareInformation.MemorySize"); if (q is int) mb = (uint)(int)q >> 20; else if (q is byte[] && ((byte[])q).Length >= 4) mb = BitConverter.ToUInt32((byte[])q, 0) >> 20; }
                if (best.Name == "?" || mb > best.Mb) { string u = name.ToUpperInvariant(); best = new Gpu { Name = name, Mb = mb, Vendor = u.Contains("NVIDIA") ? "NVIDIA" : u.Contains("AMD") || u.Contains("RADEON") ? "AMD" : u.Contains("INTEL") ? "Intel" : "Outra marca" }; }
            } } catch (Exception) { } } } catch (Exception) { }
        return best;
    }
    static bool Running() { return Process.GetProcessesByName("CV64_Recomp").Length > 0; }
    void Play() {
        string exe = Ini.PathOf("CV64_Recomp.exe"); if (Running()) { Say("O jogo já está aberto.", true); return; }
        var s = new ProcessStartInfo(exe) { WorkingDirectory = Ini.Dir, UseShellExecute = false }; s.EnvironmentVariables["CV64_AUTOSTART"] = "1";
        try { Process.Start(s); WindowState = FormWindowState.Minimized; } catch (Exception e) { Say("Não consegui abrir o jogo: " + e.Message, true); }
    }
    void Show(int i) {
        current = i; body.SuspendLayout(); foreach (Control c in body.Controls) c.Dispose(); body.Controls.Clear();
        cur = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoScroll = true, Padding = new Padding(16, 6, 0, 10) }; cur.SuspendLayout();
        if (i != ORIG && i != 2 && i != 7) OrigNote(); new Action[] { General, Video, Sound, CameraPage, Keys, PadPage, Cheats, Credits, OriginalPage }[i](); cur.ResumeLayout(); body.Controls.Add(cur); body.ResumeLayout();
        for (int k = 0; k < tabs.Count; ++k) { tabs[k].ForeColor = k == i || k == ORIG && Orig ? Gold : Dim; tabs[k].BackColor = k == i ? Panel1 : Back; }
    }
    Launcher(int page) {
        Text = "Castlevania 64 REMIX"; BackColor = Back; ForeColor = Txt; Font = new Font("Segoe UI", 9f); ClientSize = new Size(830, 600); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
        gpu = FindGpu(); var side = new Panel { Bounds = new Rectangle(0, 0, 190, 600) };
        side.Controls.Add(new Label { Text = "Castlevania", ForeColor = Gold, Font = new Font("Georgia", 18f, FontStyle.Bold), Bounds = new Rectangle(14, 18, 176, 34) });
        string[] names = { "Jogo", "Vídeo", "Som", "Câmera e mira", "Teclas", "Controle", "Cheats", "Créditos", "ORIGINAL MODE" };
        for (int i = 0; i < names.Length; ++i) { int k = i; var b = new Button { Text = names[i], TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(12, 0, 0, 0), FlatStyle = FlatStyle.Flat, Bounds = new Rectangle(0, 76 + (i == ORIG ? 7 : i == 7 ? 8 : i) * 44, 190, 42), Font = new Font("Segoe UI", i == ORIG ? 10f : 11f, i == ORIG ? FontStyle.Bold : FontStyle.Regular) }; b.FlatAppearance.BorderSize = 0; b.Click += delegate { Show(k); }; tabs.Add(b); side.Controls.Add(b); }
        play.Text = "Jogar"; play.FlatStyle = FlatStyle.Flat; play.BackColor = Red; play.ForeColor = Color.White; play.FlatAppearance.BorderColor = Gold; play.Font = new Font("Georgia", 15f, FontStyle.Bold); play.Bounds = new Rectangle(16, 530, 158, 52); play.Click += delegate { Play(); };
        padSide.Bounds = new Rectangle(18, 502, 168, 20); padSide.Font = new Font("Segoe UI", 9f); PadSide(); side.Controls.Add(padSide); padTimer.Tick += delegate { PadStep(); }; padTimer.Start(); FormClosed += delegate { padTimer.Dispose(); Joy.Stop(); Pad.Stop(); };
        side.Controls.Add(play); Controls.Add(side); body.Bounds = new Rectangle(190, 0, 640, 566); Controls.Add(body); status.Bounds = new Rectangle(206, 570, 600, 22); status.ForeColor = Dim; status.Text = "Tudo é salvo na hora."; Controls.Add(status);
        AcceptButton = play; OrigLook(); Show(page);
    }
    [DllImport("user32")] static extern bool SetProcessDPIAware();
    [STAThread] static void Main(string[] a) {
        SetProcessDPIAware(); Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        if (!File.Exists(Ini.PathOf("CV64_Recomp.exe"))) { MessageBox.Show("Coloque este programa na pasta do jogo, junto do CV64_Recomp.exe.", "Castlevania 64"); return; }
        if (a.Length == 2 && a[0] == "-capture") { for (int i = 0; i < 9; ++i) using (var f = new Launcher(i)) { f.StartPosition = FormStartPosition.Manual; f.Location = new Point(-3000, 0); f.ShowInTaskbar = false; f.Show(); Application.DoEvents(); using (var m = new Bitmap(f.Width, f.Height)) { f.DrawToBitmap(m, new Rectangle(0, 0, f.Width, f.Height)); m.Save(Path.Combine(a[1], "launcher" + i + ".png")); } f.Close(); } return; }
        /* o PC desligou enquanto o ORIGINAL MODE abria: os ajustes de video do jogador voltam do guardado */
        try { string k = Ini.PathOf(@"mods\video_remix.ini"); if (File.Exists(k) && !Running()) { File.Copy(k, Ini.PathOf(GFX), true); File.Delete(k); } } catch (Exception) { }
        Application.Run(new Launcher(0));
    }
}
