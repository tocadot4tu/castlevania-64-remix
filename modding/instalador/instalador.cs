/* Instalador do Castlevania 64 REMIX. O pacote nao leva a ROM: o CV64_Recomp.exe vai com o lugar dela
 * zerado, e aqui ele e completado com a ROM do jogador e conferido por SHA-1. Compilado por montar.py.
 * Com /define:REMOVER o mesmo arquivo vira o Desinstalar.exe. */
using System; using System.Collections.Generic; using System.ComponentModel; using System.Diagnostics; using System.Drawing; using System.IO; using System.IO.Compression;
using System.Reflection; using System.Runtime.InteropServices; using System.Security.Cryptography; using System.Text; using System.Windows.Forms;
[assembly: AssemblyTitle("Castlevania 64 REMIX")] [assembly: AssemblyProduct("Castlevania 64 REMIX")] [assembly: AssemblyVersion("1.0.0.0")]

class Erro : Exception { public Erro(string m) : base(m) { } }
static class Nucleo {
    public const string LISTA = "instalado.txt", EXE = "CV64_Recomp.exe", HD = @"assets\cache\CASTLEVANIA_HIRESTEXTURES.hts", ATALHO = "Castlevania 64 REMIX.lnk";
    public static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", "").ToLowerInvariant(); }
    public static string Sha(byte[] b) { using (var s = SHA1.Create()) return Hex(s.ComputeHash(b)); }
    public static string Area { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), ATALHO); } }
    public static bool Aberto(string dir) {
        foreach (var n in new[] { "CV64_Recomp", "Castlevania64_Launcher" }) foreach (var p in Process.GetProcessesByName(n)) { try { if (string.Equals(Path.GetDirectoryName(p.MainModule.FileName), Path.GetFullPath(dir).TrimEnd('\\'), StringComparison.OrdinalIgnoreCase)) return true; } catch (Exception) { } }
        return false;
    }
#if REMOVER
    /* apaga so o que o instalador criou; o progresso fica em %APPDATA%\Mupen64Plus\save */
    public static int Remover(string dir) {
        string l = Path.Combine(dir, LISTA), raiz = Path.GetFullPath(dir).TrimEnd('\\') + "\\"; if (!File.Exists(l)) throw new Erro("Não encontrei a lista da instalação (" + LISTA + ") nesta pasta. Nada foi apagado.");
        if (Aberto(dir)) throw new Erro("Feche o jogo e o launcher antes de remover."); int n = 0; var pastas = new List<string>(); string eu = Path.GetFullPath(Application.ExecutablePath);
        foreach (var f in File.ReadAllLines(l, Encoding.UTF8)) {
            if (f.Trim() == "") continue; string c = Path.GetFullPath(Path.Combine(raiz, f)); if (!c.StartsWith(raiz, StringComparison.OrdinalIgnoreCase)) continue;
            for (string p = Path.GetDirectoryName(c); p.Length >= raiz.Length; p = Path.GetDirectoryName(p)) if (!pastas.Contains(p)) pastas.Add(p);
            if (string.Equals(c, eu, StringComparison.OrdinalIgnoreCase)) continue; if (File.Exists(c)) { File.SetAttributes(c, FileAttributes.Normal); File.Delete(c); ++n; }
        }
        foreach (var p in new[] { "assets", @"assets\cache", @"assets\hires_texture", "save", @"save\states" }) { string c = raiz + p; if (!pastas.Contains(c)) pastas.Add(c); }
        foreach (var p in new[] { @"mods\modhost.log", @"mods\perf_history.log", @"assets\cache\CASTLEVANIA_MEMORYCACHE.htc", @"assets\cache\CASTLEVANIA_MEMORYCACHE.hts", @"mods\free_camera\tutorial_visto.ini", @"mods\free_camera\segredo.ini" }) if (File.Exists(raiz + p)) File.Delete(raiz + p);   /* criados pelo jogo ao rodar */
        File.Delete(l); pastas.Sort((a, b) => b.Length - a.Length); foreach (var p in pastas) try { if (Directory.Exists(p) && Directory.GetFileSystemEntries(p).Length == 0) Directory.Delete(p); } catch (IOException) { }
        if (File.Exists(Area) && Alvo(Area).StartsWith(raiz, StringComparison.OrdinalIgnoreCase)) File.Delete(Area); return n;
    }
#else
    static Stream Pacote() { return Assembly.GetExecutingAssembly().GetManifestResourceStream("pacote"); }
    static byte[] Ler(ZipArchiveEntry e) { using (var s = e.Open()) using (var m = new MemoryStream()) { s.CopyTo(m); return m.ToArray(); } }
    /* aceita as tres ordens de bytes (.z64, .v64 e .n64) */
    public static byte[] LerRom(string f, string shaCerto) {
        if (!File.Exists(f)) throw new Erro("Escolha o arquivo da sua ROM."); long t = new FileInfo(f).Length;
        if (t != 12582912) throw new Erro("Este arquivo não é a ROM certa: ela tem 12 MB (12.582.912 bytes). Se estiver em .zip, extraia antes.");
        var r = File.ReadAllBytes(f);
        if (r[0] == 0x37 && r[1] == 0x80) for (int i = 0; i < r.Length; i += 2) { byte a = r[i]; r[i] = r[i + 1]; r[i + 1] = a; }
        else if (r[0] == 0x40 && r[1] == 0x12) for (int i = 0; i < r.Length; i += 4) Array.Reverse(r, i, 4);
        if (r[0] != 0x80 || r[1] != 0x37) throw new Erro("Este arquivo não é uma ROM de Nintendo 64.");
        if (Sha(r) != shaCerto) { string nome = Encoding.ASCII.GetString(r, 0x20, 20).Trim(); throw new Erro(nome == "CASTLEVANIA" ? "É Castlevania, mas de outra versão ou com alteração. Precisa ser a americana, versão 1.0, sem modificações." : "Esta ROM é de outro jogo (" + nome + ")."); }
        return r;
    }
    public static string PastaCerta(string dir) {
        dir = Path.GetFullPath(dir.Trim()).TrimEnd('\\'); if (dir.EndsWith(":")) dir += "\\";
        if (Directory.Exists(dir) && Directory.GetFileSystemEntries(dir).Length > 0 && !File.Exists(Path.Combine(dir, EXE)) && !File.Exists(Path.Combine(dir, LISTA))) dir = Path.Combine(dir, "Castlevania 64 REMIX");
        var ansi = Encoding.GetEncoding(Encoding.Default.CodePage, new EncoderExceptionFallback(), new DecoderExceptionFallback()); try { ansi.GetBytes(dir); } catch (EncoderFallbackException) { throw new Erro("Escolha uma pasta sem caracteres especiais no nome."); }
        foreach (var v in new[] { "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "windir" }) { string p = Environment.GetEnvironmentVariable(v); if (p != null && (dir + "\\").StartsWith(p + "\\", StringComparison.OrdinalIgnoreCase)) throw new Erro("O jogo grava as configurações na própria pasta, e o Windows bloqueia isso em " + p + ". Escolha outra, como C:\\Jogos."); }
        return dir;
    }
    static void Gravar(string f, byte[] b) { Directory.CreateDirectory(Path.GetDirectoryName(f)); string t = f + ".novo"; File.WriteAllBytes(t, b); if (File.Exists(f)) { File.SetAttributes(f, FileAttributes.Normal); File.Delete(f); } File.Move(t, f); }
    public static string Instalar(string rom, string dir, string hd, bool atalho, Action<int, string> passo) {
        passo(0, "Conferindo a ROM..."); dir = PastaCerta(dir); if (Aberto(dir)) throw new Erro("Feche o jogo e o launcher que estão abertos nessa pasta.");
        using (var z = new ZipArchive(Pacote(), ZipArchiveMode.Read)) {
            var info = Encoding.ASCII.GetString(Ler(z.GetEntry("pacote.txt"))).Split((char[])null, StringSplitOptions.RemoveEmptyEntries); int onde = int.Parse(info[0]); string shaRom = info[1], shaExe = info[2];
            var r = LerRom(rom, shaRom); if (hd != "" && !File.Exists(hd)) throw new Erro("Não achei o arquivo das texturas HD."); if (hd != "") using (var s = AbrirHd(hd)) { }
            Directory.CreateDirectory(dir); long falta = 150L << 20; if (hd != "") falta += 600L << 20; if (new DriveInfo(Path.GetPathRoot(dir)).AvailableFreeSpace < falta) throw new Erro("Falta espaço nesse disco: são necessários " + (falta >> 20) + " MB livres.");
            var lista = new List<string>(); string l = Path.Combine(dir, LISTA); if (File.Exists(l)) foreach (var x in File.ReadAllLines(l, Encoding.UTF8)) if (x.Trim() != "") lista.Add(x);
            int n = 0; foreach (var e in z.Entries) {
                passo(5 + 75 * n++ / z.Entries.Count, "Copiando " + e.Name); if (e.FullName == "pacote.txt" || e.Name == "") continue; string rel = e.FullName.Replace('/', '\\'), f = Path.Combine(dir, rel); var b = Ler(e);
                if (rel == EXE) { Buffer.BlockCopy(r, 0, b, onde, r.Length); if (Sha(b) != shaExe) throw new Erro("O jogo montado não conferiu. Baixe o instalador de novo."); }
                if (!lista.Contains(rel)) lista.Add(rel); if (rel.EndsWith(".ini") && File.Exists(f)) continue;   /* atualizacao: guarda as configuracoes do jogador */
                Gravar(f, b);
            }
            foreach (var p in new[] { @"assets\cache", @"assets\hires_texture", @"save\states" }) Directory.CreateDirectory(Path.Combine(dir, p));
            if (hd != "") {
                string f = Path.Combine(dir, HD); if (!string.Equals(Path.GetFullPath(hd), f, StringComparison.OrdinalIgnoreCase)) using (var s = AbrirHd(hd)) using (var o = File.Create(f + ".novo")) { var b = new byte[1 << 20]; int k; long t = 0; while ((k = s.Read(b, 0, b.Length)) > 0) { o.Write(b, 0, k); t += k; passo(80 + (int)Math.Min(18, t * 18 / 530000000), "Copiando as texturas HD..."); } }
                if (File.Exists(f + ".novo")) { if (File.Exists(f)) File.Delete(f); File.Move(f + ".novo", f); } if (!lista.Contains(HD)) lista.Add(HD);
            }
            File.WriteAllLines(l, lista.ToArray(), Encoding.UTF8);
        }
        string la = Path.Combine(dir, "Castlevania64_Launcher.exe"); if (atalho) Atalho(Area, la, dir); passo(100, "Pronto!"); return la;
    }
    class Fechar : Stream { readonly Stream s; readonly IDisposable d; public Fechar(Stream s, IDisposable d) { this.s = s; this.d = d; } protected override void Dispose(bool b) { s.Dispose(); d.Dispose(); base.Dispose(b); } public override int Read(byte[] b, int o, int n) { return s.Read(b, o, n); } public override bool CanRead { get { return true; } } public override bool CanSeek { get { return false; } } public override bool CanWrite { get { return false; } } public override long Length { get { throw new NotSupportedException(); } } public override long Position { get { throw new NotSupportedException(); } set { throw new NotSupportedException(); } } public override void Flush() { } public override long Seek(long a, SeekOrigin b) { throw new NotSupportedException(); } public override void SetLength(long a) { throw new NotSupportedException(); } public override void Write(byte[] b, int o, int n) { throw new NotSupportedException(); } }
    static Stream AbrirHd(string f) {
        if (f.EndsWith(".hts", StringComparison.OrdinalIgnoreCase)) return File.OpenRead(f);
        try { var z = ZipFile.OpenRead(f); foreach (var e in z.Entries) if (e.Name.Equals("CASTLEVANIA_HIRESTEXTURES.hts", StringComparison.OrdinalIgnoreCase)) return new Fechar(e.Open(), z); z.Dispose(); } catch (InvalidDataException) { }
        throw new Erro("Não encontrei CASTLEVANIA_HIRESTEXTURES.hts nesse arquivo. O campo das texturas HD é opcional: pode deixar vazio.");
    }
    static object Shell() { return Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell")); }
    static void Atalho(string lnk, string alvo, string dir) {
        try { object s = Shell(), a = s.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, s, new object[] { lnk }); foreach (var kv in new[] { new[] { "TargetPath", alvo }, new[] { "WorkingDirectory", dir }, new[] { "IconLocation", alvo + ",0" } }) a.GetType().InvokeMember(kv[0], BindingFlags.SetProperty, null, a, new object[] { kv[1] }); a.GetType().InvokeMember("Save", BindingFlags.InvokeMethod, null, a, null); } catch (Exception) { }
    }
#endif
#if REMOVER
    static string Alvo(string lnk) { try { object s = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell")), a = s.GetType().InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, s, new object[] { lnk }); return (string)a.GetType().InvokeMember("TargetPath", BindingFlags.GetProperty, null, a, null); } catch (Exception) { return ""; } }
#endif
}
#if REMOVER
static class Programa {
    [STAThread] static int Main(string[] a) {
        string dir = AppDomain.CurrentDomain.BaseDirectory; bool q = a.Length > 0 && a[0] == "/silencioso"; const string T = "Castlevania 64 REMIX";
        if (!q && MessageBox.Show("Remover o Castlevania 64 REMIX desta pasta?\n\n" + dir + "\n\nSeu progresso salvo não é apagado.", T, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 2;
        try { Nucleo.Remover(dir); } catch (Exception e) { if (q) Console.Error.WriteLine(e.Message); else MessageBox.Show(e.Message, T); return 1; }
        if (!q) MessageBox.Show("Removido.", T);
        /* apaga este programa depois que ele fechar, e a pasta se tiver ficado vazia */
        Process.Start(new ProcessStartInfo("cmd.exe", "/c ping -n 3 127.0.0.1 >nul & del \"" + Application.ExecutablePath + "\" & rd \"" + dir.TrimEnd('\\') + "\"") { CreateNoWindow = true, UseShellExecute = false, WorkingDirectory = Path.GetTempPath() }); return 0;
    }
}
#else
class Janela : Form {
    static readonly Color Fundo = Color.FromArgb(18, 14, 16), Painel = Color.FromArgb(30, 23, 26), Ouro = Color.FromArgb(214, 176, 92), Claro = Color.FromArgb(232, 224, 212), Fraco = Color.FromArgb(158, 146, 138), Sangue = Color.FromArgb(140, 24, 28);
    readonly TextBox rom, pasta, hd; readonly CheckBox atalho; readonly Button ir; readonly ProgressBar barra; readonly Label diz; readonly BackgroundWorker faz = new BackgroundWorker { WorkerReportsProgress = true }; string pronto;
    Label L(string t, int y, float s, Color c, FontStyle f) { var l = new Label { Text = t, Bounds = new Rectangle(28, y, 584, (int)(s * 2.1f)), ForeColor = c, Font = new Font("Segoe UI", s, f) }; Controls.Add(l); return l; }
    TextBox Campo(int y, string titulo, string ajuda, Action<TextBox> acha) {
        L(titulo, y, 10.5f, Claro, FontStyle.Bold); L(ajuda, y + 22, 8.5f, Fraco, FontStyle.Regular); var t = new TextBox { Bounds = new Rectangle(30, y + 44, 470, 24), BackColor = Painel, ForeColor = Claro, BorderStyle = BorderStyle.FixedSingle, Font = new Font("Segoe UI", 9.5f), AccessibleName = titulo };
        var b = Botao("Procurar", new Rectangle(510, y + 43, 100, 26), 9f, Painel); b.Click += delegate { acha(t); }; Controls.Add(t); Controls.Add(b); return t;
    }
    static Button Botao(string t, Rectangle r, float s, Color c) { var b = new Button { Text = t, Bounds = r, FlatStyle = FlatStyle.Flat, BackColor = c, ForeColor = Claro, Font = new Font("Segoe UI", s, FontStyle.Bold) }; b.FlatAppearance.BorderColor = Ouro; return b; }
    static void Arquivo(TextBox t, string filtro) { using (var d = new OpenFileDialog { Filter = filtro }) if (d.ShowDialog() == DialogResult.OK) t.Text = d.FileName; }
    public Janela() {
        Text = "Instalar Castlevania 64 REMIX"; BackColor = Fundo; ClientSize = new Size(640, 520); FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false; StartPosition = FormStartPosition.CenterScreen; try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
        Controls.Add(new Label { Text = "Castlevania 64 REMIX", ForeColor = Ouro, Font = new Font("Georgia", 22f, FontStyle.Bold), Bounds = new Rectangle(24, 16, 590, 44) });
        L("O jogo não vem com a ROM. Use a sua, tirada do seu próprio cartucho.", 62, 9.5f, Fraco, FontStyle.Regular);
        rom = Campo(98, "1. Sua ROM", "Castlevania americano, versão 1.0 (.z64, .n64 ou .v64)", t => Arquivo(t, "ROM de Nintendo 64|*.z64;*.n64;*.v64|Todos os arquivos|*.*"));
        pasta = Campo(182, "2. Onde instalar", "Precisa de 150 MB (750 MB com as texturas HD)", t => { using (var d = new FolderBrowserDialog { Description = "Pasta do jogo" }) if (d.ShowDialog() == DialogResult.OK) t.Text = Path.Combine(d.SelectedPath, Path.GetFileName(d.SelectedPath) == "Castlevania 64 REMIX" ? "" : "Castlevania 64 REMIX"); }); pasta.Text = @"C:\Jogos\Castlevania 64 REMIX";
        hd = Campo(266, "3. Texturas HD (opcional)", "Se você tem o CV64 Recomp 1.1 da Spacefarer: o .zip dele ou o CASTLEVANIA_HIRESTEXTURES.hts", t => Arquivo(t, "Texturas HD|*.zip;*.hts|Todos os arquivos|*.*"));
        atalho = new CheckBox { Text = "Criar atalho na área de trabalho", Checked = true, ForeColor = Claro, Font = new Font("Segoe UI", 9.5f), Bounds = new Rectangle(30, 350, 400, 26) }; Controls.Add(atalho);
        barra = new ProgressBar { Bounds = new Rectangle(30, 390, 580, 14) }; Controls.Add(barra); diz = L("", 410, 9.5f, Fraco, FontStyle.Regular); diz.Height = 42; ir = Botao("Instalar", new Rectangle(460, 460, 150, 42), 12f, Sangue); Controls.Add(ir); AcceptButton = ir;
        ir.Click += delegate { if (pronto != null) { Process.Start(new ProcessStartInfo(pronto) { WorkingDirectory = Path.GetDirectoryName(pronto) }); Close(); return; } Ligado(false); diz.ForeColor = Fraco; faz.RunWorkerAsync(new[] { rom.Text.Trim(), pasta.Text, hd.Text.Trim(), atalho.Checked ? "1" : "" }); };
        faz.DoWork += (s, e) => { var a = (string[])e.Argument; e.Result = Nucleo.Instalar(a[0], a[1], a[2], a[3] != "", (p, t) => faz.ReportProgress(p, t)); };
        faz.ProgressChanged += (s, e) => { barra.Value = e.ProgressPercentage; diz.Text = (string)e.UserState; };
        faz.RunWorkerCompleted += (s, e) => { if (e.Error != null) { Ligado(true); barra.Value = 0; diz.ForeColor = Color.FromArgb(240, 110, 100); diz.Text = e.Error.Message; return; } pronto = (string)e.Result; diz.ForeColor = Ouro; diz.Text = "Instalado em " + Path.GetDirectoryName(pronto); ir.Text = "Abrir"; ir.Enabled = true; };
        FormClosing += (s, e) => { if (faz.IsBusy) e.Cancel = true; };
    }
    void Ligado(bool b) { foreach (Control c in Controls) if (c is TextBox || c is Button || c is CheckBox) c.Enabled = b; }
    [DllImport("user32")] static extern bool SetProcessDPIAware();
    [STAThread] static int Main(string[] a) {
        SetProcessDPIAware(); Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        /* sem janela: /rom=... /pasta=... [/hd=...] [/atalho] [/log=...] */
        string r = null, d = null, h = "", log = null; bool at = false; foreach (var x in a) { if (x.StartsWith("/rom=")) r = x.Substring(5); else if (x.StartsWith("/pasta=")) d = x.Substring(7); else if (x.StartsWith("/hd=")) h = x.Substring(4); else if (x.StartsWith("/log=")) log = x.Substring(5); else if (x == "/atalho") at = true; }
        if (a.Length == 2 && a[0] == "/foto") { using (var f = new Janela()) { f.StartPosition = FormStartPosition.Manual; f.Location = new Point(-3000, 0); f.ShowInTaskbar = false; f.Show(); Application.DoEvents(); using (var m = new Bitmap(f.Width, f.Height)) { f.DrawToBitmap(m, new Rectangle(0, 0, f.Width, f.Height)); m.Save(a[1]); } } return 0; }
        if (r != null && d != null) { string res; int cod = 0; try { res = "OK " + Nucleo.Instalar(r, d, h, at, (p, t) => { }); } catch (Exception e) { res = "ERRO " + e.Message; cod = 1; } if (log != null) File.WriteAllText(log, res, Encoding.UTF8); return cod; }
        Application.Run(new Janela()); return 0;
    }
}
#endif
