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
    static IntPtr pad; static bool on, bad; public static int Kind; public static string Name = ""; public static readonly HashSet<string> Down = new HashSet<string>();   /* Kind: 0 nenhum, 1 PlayStation, 2 Xbox, 3 Switch */
    public static void Stop() { Down.Clear(); Kind = 0; Name = ""; if (!on) return; if (pad != IntPtr.Zero) SDL_GameControllerClose(pad); pad = IntPtr.Zero; SDL_QuitSubSystem(0x2000); on = false; }
    public static void Read() {
        if (bad) return;
        try {
            if (!on) { SDL_SetHint("SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS", "0"); SDL_SetHint("SDL_JOYSTICK_RAWINPUT", "0"); SDL_SetHint("SDL_JOYSTICK_THREAD", "1"); SDL_SetHint("SDL_GAMECONTROLLER_USE_BUTTON_LABELS", "0"); if (SDL_InitSubSystem(0x2000) != 0) { bad = true; return; } on = true; }
            SDL_GameControllerUpdate(); Down.Clear(); if (pad != IntPtr.Zero && SDL_GameControllerGetAttached(pad) == 0) { SDL_GameControllerClose(pad); pad = IntPtr.Zero; Kind = 0; Name = ""; }
            if (pad == IntPtr.Zero) for (int i = 0; i < SDL_NumJoysticks() && pad == IntPtr.Zero; ++i) if (SDL_IsGameController(i) != 0 && (pad = SDL_GameControllerOpen(i)) != IntPtr.Zero) {
                int t = SDL_GameControllerGetType(pad), v = SDL_GameControllerGetVendor(pad); Kind = v == 0x054C || t == 3 || t == 4 || t == 7 ? 1 : v == 0x057E || t == 5 || t >= 11 && t <= 13 ? 3 : 2; Name = Marshal.PtrToStringAnsi(SDL_GameControllerName(pad)) ?? ""; }
            if (pad == IntPtr.Zero) return; for (int i = 0; i < Bot.Length; ++i) if (Bot[i] != null && SDL_GameControllerGetButton(pad, i) != 0) Down.Add(Bot[i]); if (SDL_GameControllerGetButton(pad, 20) != 0) Down.Add("back");
            if (SDL_GameControllerGetAxis(pad, 4) > 12000) Down.Add("lt"); if (SDL_GameControllerGetAxis(pad, 5) > 12000) Down.Add("rt");
        } catch (DllNotFoundException) { bad = true; } catch (BadImageFormatException) { bad = true; } catch (EntryPointNotFoundException) { bad = true; }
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
    const string GFX = @"patches\cv64_graphics.ini", THR = @"patches\cv64_threading.ini", AUD = @"patches\cv64_audio.ini", HOST = @"mods\host.ini", CAM = @"mods\free_camera\mod.ini", MAP = CAM;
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
        Pick("Armas secundárias", "Quais você pode escolher com Tab ou 5 a 8. Nas encontradas, ficar com 0 cristais faz perder a que está em uso.", new[] { "Só as já encontradas=0", "Todas desde o início=1", "Uma por vez, como no original=2" }, "0", P(CAM, "Aim", "subweapon_choice"));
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
        "subweapon|rb|Arma secundária|Arremessa a arma em uso.", "weapon_prev|none|Arma anterior|Troca a arma secundária.", "weapon_next|up|Próxima arma|Troca a arma secundária.", "walk|lb|Andar devagar|Segure. Não cai de beiradas.", "run|l3|Correr|Um clique andando; para ao soltar o analógico.", "use|x|Pegar e usar|Itens, portas e alavancas. Vem antes do ataque curto.",
        "lock|r3|Travar no inimigo|Trava e solta. O analógico direito também troca de alvo.", "target_prev|left|Adversário anterior|Com um inimigo travado.", "target_next|right|Próximo adversário|Com um inimigo travado.", "special|y|Especial|Com a barra cheia e o personagem parado.", "camera_style|down|Trocar a câmera|3D livre, Normal, Ação e Batalha.", "map|l3|Minimapa|Mostra e esconde. No botão de correr, só com o personagem parado.", "shoulder|none|Trocar de ombro|Durante a mira." };
    static bool Share(string a, string b) { return a == "use" && b == "short_attack" || a == "run" && b == "map"; }   /* pairs that may live on one button */
    readonly Dictionary<string, Panel> padRows = new Dictionary<string, Panel>(); readonly Label padSide = new Label(); readonly System.Windows.Forms.Timer padTimer = new System.Windows.Forms.Timer { Interval = 40 }; int padKind, padTick; bool padBusy; string padWas = "";
    static readonly string[] Marca3 = { "", "PlayStation", "Xbox", "Switch" };
    /* so o nome do controle ligado; sem controle, os tres */
    static string PadName(string t) { var q = t.Split(new[] { " / " }, StringSplitOptions.None); return Pad.Kind > 0 && q.Length == 3 ? q[Pad.Kind - 1].Trim() : t; }
    void PadStep() {
        if (padTick++ % 25 == 0) padBusy = Running(); if (padBusy) Pad.Stop(); else Pad.Read();   /* com o jogo aberto, o controle e so dele */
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
        foreach (var s in new[] { "A, S, D, W=Andar", "Shift=Correr", "Ctrl esquerdo=Andar devagar, sem cair de beiradas", "Espaço=Pulo; na mira, com uma direção, esquiva", "C=Abaixar e deslizar", "Botão esquerdo do mouse=Atacar", "Botão direito do mouse=Mira precisa (sobre o ombro)", "Q=Travar no inimigo e soltar", "Roda do mouse=Troca o inimigo travado", "1=Câmera 3D livre", "2, 3, 4=Câmeras originais: Normal, Ação, Batalha", "V=Passar para o próximo estilo de câmera", "E=Pegar itens e usar", "F=Arma secundária", "R=Ataque curto", "Tab=Alternar entre as armas secundárias", "5, 6, 7, 8=Faca, machado, cruz, água benta", "Print Screen=Salva a imagem do jogo na pasta capturas", "Botão do meio=Troca o ombro", "Enter=Inventário e pausa; nos menus, selecionar", "Enter, na cutscene=Pular a cena", "Espaço=Nos menus, também seleciona", "Esc=Nos menus, voltar", "G=Especial, com o personagem parado", "M=Minimapa", "Alt + Enter=Tela cheia" }) {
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
        new Action[] { General, Video, Sound, CameraPage, Keys, PadPage, Cheats, Credits }[i](); cur.ResumeLayout(); body.Controls.Add(cur); body.ResumeLayout();
        for (int k = 0; k < tabs.Count; ++k) { tabs[k].ForeColor = k == i ? Gold : Dim; tabs[k].BackColor = k == i ? Panel1 : Back; }
    }
    Launcher(int page) {
        Text = "Castlevania 64 REMIX"; BackColor = Back; ForeColor = Txt; Font = new Font("Segoe UI", 9f); ClientSize = new Size(830, 600); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen;
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
        gpu = FindGpu(); var side = new Panel { Bounds = new Rectangle(0, 0, 190, 600) };
        side.Controls.Add(new Label { Text = "Castlevania", ForeColor = Gold, Font = new Font("Georgia", 18f, FontStyle.Bold), Bounds = new Rectangle(14, 18, 176, 34) });
        string[] names = { "Jogo", "Vídeo", "Som", "Câmera e mira", "Teclas", "Controle", "Cheats", "Créditos" };
        for (int i = 0; i < names.Length; ++i) { int k = i; var b = new Button { Text = names[i], TextAlign = ContentAlignment.MiddleLeft, Padding = new Padding(12, 0, 0, 0), FlatStyle = FlatStyle.Flat, Bounds = new Rectangle(0, 76 + i * 44, 190, 42), Font = new Font("Segoe UI", 11f) }; b.FlatAppearance.BorderSize = 0; b.Click += delegate { Show(k); }; tabs.Add(b); side.Controls.Add(b); }
        play.Text = "Jogar"; play.FlatStyle = FlatStyle.Flat; play.BackColor = Red; play.ForeColor = Color.White; play.FlatAppearance.BorderColor = Gold; play.Font = new Font("Georgia", 15f, FontStyle.Bold); play.Bounds = new Rectangle(16, 530, 158, 52); play.Click += delegate { Play(); };
        padSide.Bounds = new Rectangle(18, 502, 168, 20); padSide.Font = new Font("Segoe UI", 9f); PadSide(); side.Controls.Add(padSide); padTimer.Tick += delegate { PadStep(); }; padTimer.Start(); FormClosed += delegate { padTimer.Dispose(); Pad.Stop(); };
        side.Controls.Add(play); Controls.Add(side); body.Bounds = new Rectangle(190, 0, 640, 566); Controls.Add(body); status.Bounds = new Rectangle(206, 570, 600, 22); status.ForeColor = Dim; status.Text = "Tudo é salvo na hora."; Controls.Add(status);
        AcceptButton = play; Show(page);
    }
    [DllImport("user32")] static extern bool SetProcessDPIAware();
    [STAThread] static void Main(string[] a) {
        SetProcessDPIAware(); Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        if (!File.Exists(Ini.PathOf("CV64_Recomp.exe"))) { MessageBox.Show("Coloque este programa na pasta do jogo, junto do CV64_Recomp.exe.", "Castlevania 64"); return; }
        if (a.Length == 2 && a[0] == "-capture") { for (int i = 0; i < 8; ++i) using (var f = new Launcher(i)) { f.StartPosition = FormStartPosition.Manual; f.Location = new Point(-3000, 0); f.ShowInTaskbar = false; f.Show(); Application.DoEvents(); using (var m = new Bitmap(f.Width, f.Height)) { f.DrawToBitmap(m, new Rectangle(0, 0, f.Width, f.Height)); m.Save(Path.Combine(a[1], "launcher" + i + ".png")); } f.Close(); } return; }
        Application.Run(new Launcher(0));
    }
}
