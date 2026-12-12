// "DivaF2nd Setup.exe": the setup window. It runs tools\Prepare.ps1 (the step
// RecompLauncher runs too: Setup.ps1, then build.cmd) and shows its
// "progress <0-1> <text>" and "wrong-input <field> <reason>" lines.
// Built by tools\Package-Release.ps1 with the C# compiler that ships with
// Windows (C# 5, .NET Framework 4), so it needs no build tools of its own:
//   csc /nologo /target:winexe /win32icon:port\app.ico /win32manifest:tools\setup\Setup.manifest
//       /r:System.IO.Compression.dll
//       /r:System.IO.Compression.FileSystem.dll "/out:DivaF2nd Setup.exe" tools\setup\Setup.cs
using System;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using System.Reflection;

// The version block Windows shows in the file's properties.
[assembly: AssemblyTitle("Project DIVA F 2nd Recomp - Setup")]
[assembly: AssemblyDescription("Builds the PC port of Project DIVA F 2nd from your own PS3 disc")]
[assembly: AssemblyProduct("DivaF2ndRecomp")]
[assembly: AssemblyCompany("DivaF2ndRecomp project")]
[assembly: AssemblyCopyright("DivaF2ndRecomp contributors, see LICENSE")]
[assembly: AssemblyVersion("0.2.1.0")]
[assembly: AssemblyFileVersion("0.2.1.0")]

static class SetupApp
{
    [STAThread]
    static void Main()
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        Application.Run(new SetupForm());
    }
}

class SetupForm : Form
{
    static readonly Color Teal = Color.FromArgb(0x13, 0x8a, 0x83);     // Miku's #39c5bb, darkened to read on white
    static readonly Color Ok = Color.FromArgb(0x1a, 0x7f, 0x37), Bad = Color.FromArgb(0xc6, 0x28, 0x28), Note = Color.FromArgb(0x66, 0x66, 0x66);
    const int Width_ = 600;

    // Setup.ps1's ten steps (Prepare.ps1 maps step n to 0.05 * (n - 1)), then build.cmd from 0.5.
    static readonly string[] StepNames = {
        "Build tools", "ps3recomp", "Python environment", "Game files", "RPCS3",
        "Decrypt the game", "Firmware library (libsre)", "Translate the game's code",
        "Translate the SPU programs", "libsre, FFmpeg and SDL2", "Compile the game" };

    readonly string root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
    readonly TableLayoutPanel page = new TableLayoutPanel();
    readonly TextBox game = new TextBox(), dkey = new TextBox(), log = new TextBox();
    readonly Label gameCheck = new Label(), keyCheck = new Label(), toolsCheck = new Label(), status = new Label();
    readonly CheckBox shortcut = new CheckBox();
    readonly ProgressBar bar = new ProgressBar();
    readonly TableLayoutPanel steps = new TableLayoutPanel();
    readonly Label[] stepMarks = new Label[StepNames.Length];
    readonly Button details = new Button(), report = new Button(), go = new Button(), close = new Button();
    Process proc;
    bool built, stopping;
    int current = -1;

    public SetupForm()
    {
        Text = "Project DIVA F 2nd - Setup";
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch { }
        Font = new Font("Segoe UI", 9f);
        AutoScaleMode = AutoScaleMode.Font;
        AutoSize = true; AutoSizeMode = AutoSizeMode.GrowAndShrink;
        FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        BackColor = SystemColors.Window;

        page.AutoSize = true; page.Padding = new Padding(18, 14, 18, 14); page.ColumnCount = 3;
        page.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, Width_ - 170));
        page.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        page.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        Controls.Add(page);

        // Title: the game icon beside the name, an accent line under it.
        var head = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        var pic = new PictureBox { Size = new Size(40, 40), SizeMode = PictureBoxSizeMode.Zoom, Margin = new Padding(0, 0, 10, 0) };
        try { pic.Image = Image.FromFile(Path.Combine(root, @"assets\icon.png")); } catch { pic.Image = Icon != null ? Icon.ToBitmap() : null; }
        head.Controls.Add(pic);
        var names = new FlowLayoutPanel { AutoSize = true, FlowDirection = FlowDirection.TopDown, WrapContents = false, Margin = new Padding(0) };
        names.Controls.Add(new Label { Text = "Hatsune Miku: Project DIVA F 2nd", AutoSize = true, Font = new Font("Segoe UI", 13f, FontStyle.Bold), Margin = new Padding(0) });
        names.Controls.Add(new Label { Text = "PC version: native recompilation", AutoSize = true, ForeColor = Teal, Margin = new Padding(1, 0, 0, 0) });
        head.Controls.Add(names);
        Add(head, 3, new Padding(0, 0, 0, 6));
        Add(new Label { AutoSize = false, Size = new Size(Width_, 3), BackColor = Color.FromArgb(0x39, 0xc5, 0xbb) }, 3, new Padding(0, 4, 0, 10));

        Add(Wrap("This setup builds the PC version of the game on this computer from your own copy: the US disc " +
                 "BLUS-31431, dumped from your PS3. Nothing of the game is downloaded. The first build takes about an " +
                 "hour and 8 GB; later builds reuse what is done.", SystemColors.ControlText), 3, new Padding(0, 0, 0, 12));

        // The disc.
        Add(Bold("Disc image (.iso) or extracted folder"), 3, new Padding(0, 0, 0, 2));
        game.Width = Width_ - 170; game.TextChanged += delegate { Refresh_(); };
        page.Controls.Add(game);
        page.Controls.Add(SmallButton("Browse...", delegate { Pick(game, "PS3 disc image (*.iso)|*.iso|All files (*.*)|*.*"); }));
        page.Controls.Add(SmallButton("Folder...", delegate { PickFolder(game); }));
        Add(gameCheck, 3, new Padding(2, 3, 0, 8));

        Add(Bold("Disc key (.dkey), for an encrypted dump such as a Redump ISO"), 3, new Padding(0, 0, 0, 2));
        dkey.Width = Width_ - 170; dkey.TextChanged += delegate { Refresh_(); };
        page.Controls.Add(dkey);
        var keyButton = SmallButton("Browse...", delegate { Pick(dkey, "Disc key (*.dkey)|*.dkey|All files (*.*)|*.*"); });
        page.Controls.Add(keyButton); page.SetColumnSpan(keyButton, 2);
        Add(keyCheck, 3, new Padding(2, 3, 0, 8));

        // Options.
        Add(toolsCheck, 3, new Padding(2, 4, 0, 4));
        shortcut.Text = "Create a desktop shortcut"; shortcut.AutoSize = true; shortcut.Checked = true;
        Add(shortcut, 3, new Padding(0, 2, 0, 8));

        // Steps, shown once the setup runs.
        steps.AutoSize = true; steps.ColumnCount = 4; steps.Visible = false;
        for (int i = 0; i < StepNames.Length; i++)
        {
            stepMarks[i] = new Label { Text = "○", AutoSize = true, ForeColor = Note, Width = 16, Margin = new Padding(0, 1, 2, 1) };
            steps.Controls.Add(stepMarks[i]);
            steps.Controls.Add(new Label { Text = StepNames[i], AutoSize = true, Margin = new Padding(0, 1, 24, 1) });
        }
        Add(steps, 3, new Padding(0, 4, 0, 4));

        bar.Width = Width_; bar.Height = 16; bar.Maximum = 1000;
        Add(bar, 3, new Padding(0, 8, 0, 4));
        status.AutoSize = true; status.MaximumSize = new Size(Width_, 0);
        Add(status, 3, new Padding(0, 0, 0, 4));

        log.Multiline = true; log.ReadOnly = true; log.WordWrap = false; log.ScrollBars = ScrollBars.Both;
        log.Font = new Font("Consolas", 8.5f); log.BackColor = SystemColors.Window; log.Size = new Size(Width_, 200); log.Visible = false;
        Add(log, 3, new Padding(0, 4, 0, 0));

        // Buttons: details on the left, the main one and Close on the right.
        var buttons = new TableLayoutPanel { AutoSize = true, ColumnCount = 5, Dock = DockStyle.Fill, Margin = new Padding(0, 12, 0, 0) };
        buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        buttons.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        buttons.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        details.Text = "Show details"; Fit(details); details.Click += delegate { ShowLog(!log.Visible); };
        report.Text = "Report a problem..."; Fit(report); report.Visible = false; report.Click += delegate { MakeReport(); };
        go.Font = new Font(Font, FontStyle.Bold); Fit(go); go.Click += delegate { if (built) Play(); else Start(); };
        close.Text = "Close"; Fit(close); close.Margin = new Padding(0); close.Click += delegate { Close(); };
        buttons.Controls.Add(details, 0, 0); buttons.Controls.Add(report, 1, 0);
        buttons.Controls.Add(go, 3, 0); buttons.Controls.Add(close, 4, 0);
        Add(buttons, 3, buttons.Margin);
        AcceptButton = go;

        LoadPaths();
        built = File.Exists(Path.Combine(root, @"port\build\prepare.done")) && File.Exists(Path.Combine(root, @"port\build\MyGameRecomp.exe"));
        report.Visible = built;    // the game's own logs go in the report too
        if (built) { bar.Value = bar.Maximum; status.Text = "The game is installed. Install again only after an update of this release."; }
        Refresh_();
        if (!File.Exists(Path.Combine(root, @"tools\Prepare.ps1")))
        {
            go.Enabled = false;
            Say("Start this program from the DivaF2ndRecomp folder: tools\\Prepare.ps1 is not here.", Bad);
        }
    }

    // ---------------------------------------------------------------- layout helpers
    void Add(Control c, int span, Padding margin)
    {
        c.Margin = margin;
        page.Controls.Add(c);
        page.SetColumnSpan(c, span);
    }
    static Label Wrap(string text, Color color) { return new Label { Text = text, AutoSize = true, MaximumSize = new Size(Width_, 0), ForeColor = color }; }
    Label Bold(string text) { return new Label { Text = text, AutoSize = true, Font = new Font(Font, FontStyle.Bold) }; }
    static void Fit(Button b) { b.AutoSize = true; b.MinimumSize = new Size(88, 28); b.Margin = new Padding(0, 0, 8, 0); }
    static Button SmallButton(string text, EventHandler click)
    {
        var b = new Button { Text = text, AutoSize = true, MinimumSize = new Size(80, 25), Margin = new Padding(6, 0, 0, 0) };
        b.Click += click;
        return b;
    }
    static void Mark(Label l, bool? ok, string text)
    {
        l.AutoSize = true;
        l.Text = text.Length == 0 ? "" : (ok == true ? "✓  " : ok == false ? "✗  " : "") + text;
        l.ForeColor = ok == true ? Ok : ok == false ? Bad : Note;
    }
    void Say(string text, Color color) { status.Text = text; status.ForeColor = color; }

    void Pick(TextBox box, string filter)
    {
        using (var d = new OpenFileDialog { Filter = filter })
            if (d.ShowDialog(this) == DialogResult.OK) box.Text = d.FileName;
    }
    void PickFolder(TextBox box)
    {
        using (var d = new FolderBrowserDialog { Description = "Choose the folder holding PS3_GAME" })
            if (d.ShowDialog(this) == DialogResult.OK) box.Text = d.SelectedPath;
    }

    // ---------------------------------------------------------------- live checks
    string GamePath() { return game.Text.Trim().Trim('"'); }
    string KeyPath() { return dkey.Text.Trim().Trim('"'); }
    bool HaveCopy() { return File.Exists(Path.Combine(root, @"game\PS3_GAME\USRDIR\EBOOT.BIN")); }

    // The checks the window can make at once; Setup.ps1 still makes the real ones.
    bool GameOk(out string text)
    {
        string g = GamePath();
        if (g.Length == 0)
        {
            text = HaveCopy() ? "not needed: the copy made by an earlier setup is used" : "";
            return HaveCopy();
        }
        if (Directory.Exists(g))
        {
            string sfo = Path.Combine(g, @"PS3_GAME\PARAM.SFO");
            if (!File.Exists(sfo) && Path.GetFileName(g).Equals("PS3_GAME", StringComparison.OrdinalIgnoreCase))
                sfo = Path.Combine(g, "PARAM.SFO");
            if (!File.Exists(sfo)) { text = "no PS3_GAME folder in there"; return false; }
            bool us = Encoding.ASCII.GetString(File.ReadAllBytes(sfo)).Contains("BLUS31431");
            text = us ? "BLUS-31431 (USA) found" : "this is not BLUS-31431: only the US release works";
            return us;
        }
        if (!File.Exists(g)) { text = "file not found"; return false; }
        long gb = new FileInfo(g).Length >> 30;
        text = gb < 1 ? "this file is too small to be the disc" : string.Format("disc image, {0} GB (the setup checks it is BLUS-31431)", gb);
        return gb >= 1;
    }

    bool? KeyOk(out string text)
    {
        string k = KeyPath();
        if (k.Length == 0) { text = "none: only an already decrypted dump works without it"; return null; }
        if (!File.Exists(k)) { text = "file not found"; return false; }
        string hex = File.ReadAllText(k).Trim();
        bool ok = Regex.IsMatch(hex, "^[0-9a-fA-F]{32}$");
        text = ok ? "disc key found" : "this is not a disc key (32 hexadecimal characters)";
        return ok;
    }

    // Setup.ps1 writes toolchain\path.txt once every private build tool is unpacked.
    bool ToolsReady() { return File.Exists(Path.Combine(root, @"toolchain\path.txt")); }

    void Refresh_()
    {
        if (proc != null) return;
        string text;
        bool g = GameOk(out text);
        Mark(gameCheck, GamePath().Length == 0 && !HaveCopy() ? (bool?)null : g, text);
        bool? k = KeyOk(out text);
        Mark(keyCheck, k, text);
        bool ready = ToolsReady();
        Mark(toolsCheck, ready ? true : (bool?)null,
             ready ? "build tools ready (toolchain folder)"
             : "build tools: downloaded into the toolchain folder (about 300 MB), nothing is installed on Windows");
        go.Text = built ? "Play" : "Install";
        go.Enabled = built || (g && k != false);
    }

    // ---------------------------------------------------------------- the run
    // Backslashes before the closing quote are doubled (Windows argument rules),
    // or a drive root such as E:\ would escape the quote and swallow the next argument.
    static string Quote(string s)
    {
        s = s.Replace("\"", "");
        int n = 0;
        while (n < s.Length && s[s.Length - 1 - n] == '\\') n++;
        return "\"" + s + new string('\\', n) + "\"";
    }

    // The paths picked last time (setup.ini beside the setup), so a setup that
    // stopped starts again without picking the files again.
    string IniPath() { return Path.Combine(root, "setup.ini"); }
    void LoadPaths()
    {
        try
        {
            foreach (var line in File.ReadAllLines(IniPath()))
            {
                if (line.StartsWith("game=")) game.Text = line.Substring(5);
                else if (line.StartsWith("dkey=")) dkey.Text = line.Substring(5);
            }
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
    void SavePaths()
    {
        try { File.WriteAllLines(IniPath(), new[] { "game=" + GamePath(), "dkey=" + KeyPath() }); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    void Start()
    {
        SavePaths();
        var args = new StringBuilder("-NoProfile -NonInteractive -ExecutionPolicy Bypass -File ");
        args.Append(Quote(Path.Combine(root, @"tools\Prepare.ps1")));
        if (GamePath().Length > 0) args.Append(' ').Append(Quote("--game=" + GamePath()));
        if (KeyPath().Length > 0) args.Append(' ').Append(Quote("--dkey=" + KeyPath()));

        proc = new Process
        {
            StartInfo = new ProcessStartInfo("powershell.exe", args.ToString())
            {
                WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8
            },
            EnableRaisingEvents = true
        };
        proc.OutputDataReceived += (s, e) => { if (e.Data != null) Ui(() => OnLine(e.Data)); };
        proc.ErrorDataReceived += (s, e) => { if (e.Data != null) Ui(() => Append(e.Data)); };
        proc.Exited += (s, e) => Ui(OnExit);

        log.Clear();
        bar.Value = 0;
        current = -1;
        foreach (var m in stepMarks) { m.Text = "○"; m.ForeColor = Note; }
        steps.Visible = true;
        report.Visible = false;
        SetBusy(true);
        Say("Starting...", SystemColors.ControlText);
        try { proc.Start(); }
        catch (Exception ex) { proc = null; SetBusy(false); Say("PowerShell could not start: " + ex.Message, Bad); return; }
        proc.BeginOutputReadLine();
        proc.BeginErrorReadLine();
    }

    // Output arrives on worker threads, and may still arrive after the window closed.
    void Ui(Action a)
    {
        try { if (!IsDisposed && IsHandleCreated) BeginInvoke(a); } catch (InvalidOperationException) { }
    }

    void OnLine(string line)
    {
        if (line.StartsWith("progress "))
        {
            var parts = line.Split(new[] { ' ' }, 3);
            double f;
            if (parts.Length >= 2 && double.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out f))
            {
                bar.Value = Math.Max(0, Math.Min(bar.Maximum, (int)(f * bar.Maximum)));
                Step(f >= 1 ? StepNames.Length : f >= 0.5 ? StepNames.Length - 1 : (int)Math.Round(f / 0.05));
            }
            if (parts.Length == 3) Say(parts[2], SystemColors.ControlText);
            Append("== " + (parts.Length == 3 ? parts[2] : ""));
        }
        else if (line.StartsWith("wrong-input "))
        {
            var parts = line.Split(new[] { ' ' }, 3);
            string reason = parts.Length == 3 ? parts[2] : line;
            Append(reason);
            var field = parts.Length > 1 && parts[1] == "dkey" ? dkey : game;
            Ui(() => { field.Focus(); MessageBox.Show(this, reason, Text, MessageBoxButtons.OK, MessageBoxIcon.Warning); });
        }
        else Append(line);
    }

    // Steps before i are done, step i runs.
    void Step(int i)
    {
        if (i <= current) return;
        current = i;
        for (int s = 0; s < stepMarks.Length; s++)
        {
            if (s < i) { stepMarks[s].Text = "✓"; stepMarks[s].ForeColor = Ok; }
            else if (s == i) { stepMarks[s].Text = "▶"; stepMarks[s].ForeColor = Teal; }
        }
    }

    void Append(string line) { log.AppendText(line + Environment.NewLine); }

    void OnExit()
    {
        int code = proc.ExitCode;
        proc.Dispose(); proc = null;
        SetBusy(false);
        if (stopping) return;
        built = code == 0;
        if (built)
        {
            Step(StepNames.Length);
            bar.Value = bar.Maximum;
            Say("Ready to play. Press F1 in the game for the options.", Ok);
            if (shortcut.Checked) MakeShortcut();
        }
        else
        {
            if (current >= 0 && current < stepMarks.Length) { stepMarks[current].Text = "✗"; stepMarks[current].ForeColor = Bad; }
            Say("The setup stopped. The details below say why; press Install to pick up where it stopped.", Bad);
            ShowLog(true);
            report.Visible = true;
        }
        Refresh_();
    }

    void SetBusy(bool busy)
    {
        go.Enabled = !busy;
        foreach (Control c in page.Controls) if (c is TextBox && c != log || c is CheckBox) c.Enabled = !busy;
        foreach (Control c in page.Controls) if (c is Button) c.Enabled = !busy;
        close.Text = busy ? "Cancel" : "Close";
        UseWaitCursor = busy;
        close.UseWaitCursor = details.UseWaitCursor = false;
    }

    void ShowLog(bool show)
    {
        log.Visible = show;
        details.Text = show ? "Hide details" : "Show details";
        if (show) { log.SelectionStart = log.TextLength; log.ScrollToCaret(); }
    }

    // ---------------------------------------------------------------- report
    // DivaF2nd-report.zip on the desktop: the setup's log, the game's logs and
    // what the PC is. Nothing of the game itself.
    void MakeReport()
    {
        string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        string zip = Path.Combine(desktop, "DivaF2nd-report.zip");
        try
        {
            if (File.Exists(zip)) File.Delete(zip);
            using (var z = System.IO.Compression.ZipFile.Open(zip, System.IO.Compression.ZipArchiveMode.Create))
            {
                Entry(z, "setup.log", log.Text);
                Entry(z, "pc.txt", PcInfo());
                var files = new System.Collections.Generic.List<string> { "run.log", "run.err", @"logs\run.log", "settings.ini",
                                               @"port\build\CMakeFiles\CMakeConfigureLog.yaml" };
                // The logs DivaF2nd.exe kept after the last crashes (newest two).
                string crashes = Path.Combine(root, "crashes");
                if (Directory.Exists(crashes))
                {
                    var kept = Directory.GetFiles(crashes);
                    Array.Sort(kept);
                    for (int i = Math.Max(0, kept.Length - 4); i < kept.Length; i++)
                        files.Add(@"crashes\" + Path.GetFileName(kept[i]));
                }
                foreach (var f in files)
                {
                    string path = Path.Combine(root, f);
                    if (!File.Exists(path)) continue;
                    // The game may still hold its log open.
                    using (var src = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                    using (var dst = z.CreateEntry(f.Replace('\\', '/')).Open())
                        src.CopyTo(dst);
                }
            }
            Process.Start("explorer.exe", "/select,\"" + zip + "\"");
            Say("DivaF2nd-report.zip is on your desktop: attach it to an issue on GitHub, with what you were doing.", SystemColors.ControlText);
        }
        catch (Exception ex) { Say("The report could not be made: " + ex.Message, Bad); }
    }

    static void Entry(System.IO.Compression.ZipArchive z, string name, string text)
    {
        using (var w = new StreamWriter(z.CreateEntry(name).Open(), new UTF8Encoding(false))) w.Write(text);
    }

    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
    class MemoryStatus
    {
        public uint Length = 64, Load;
        public ulong Total, Free, TotalPage, FreePage, TotalVirtual, FreeVirtual, FreeExtended;
    }
    [System.Runtime.InteropServices.DllImport("kernel32.dll")]
    static extern bool GlobalMemoryStatusEx([System.Runtime.InteropServices.In, System.Runtime.InteropServices.Out] MemoryStatus m);

    // One line each, so one that fails does not cost the others.
    static void Line(StringBuilder sb, string label, Func<string> value)
    {
        try { sb.AppendLine(label + ": " + value()); }
        catch (Exception ex) { sb.AppendLine(label + ": (" + ex.Message + ")"); }
    }

    // Only what .NET itself says (the GPU is in run.log, written by the game).
    string PcInfo()
    {
        var sb = new StringBuilder();
        Line(sb, "Windows", () => Environment.OSVersion.VersionString + (Environment.Is64BitOperatingSystem ? ", 64-bit" : ", 32-bit"));
        Line(sb, "Memory", () =>
        {
            var m = new MemoryStatus();
            GlobalMemoryStatusEx(m);
            return (m.Total >> 20) + " MB, " + (m.Free >> 20) + " MB free";
        });
        Line(sb, "CPU threads", () => Environment.ProcessorCount.ToString());
        Line(sb, "Free disk", () => { var d = new DriveInfo(Path.GetPathRoot(root)); return (d.AvailableFreeSpace >> 30) + " GB on " + d.Name; });
        Line(sb, "Folder", () => root);
        Line(sb, "Build tools ready", () => ToolsReady().ToString());
        return sb.ToString();
    }

    // ---------------------------------------------------------------- after the build
    string Launcher()
    {
        // From the setup, build.cmd leaves DivaF2nd.exe in port\build; it has to
        // sit at the root, where it finds the game.
        string exe = Path.Combine(root, "DivaF2nd.exe"), fromBuild = Path.Combine(root, @"port\build\DivaF2nd.exe");
        if (!File.Exists(exe) && File.Exists(fromBuild)) File.Copy(fromBuild, exe);
        return exe;
    }

    [System.Runtime.InteropServices.ComImport, System.Runtime.InteropServices.Guid("00021401-0000-0000-C000-000000000046")]
    class ShellLink { }

    [System.Runtime.InteropServices.ComImport, System.Runtime.InteropServices.Guid("000214F9-0000-0000-C000-000000000046"),
     System.Runtime.InteropServices.InterfaceType(System.Runtime.InteropServices.ComInterfaceType.InterfaceIsIUnknown)]
    interface IShellLinkW
    {
        void GetPath([System.Runtime.InteropServices.Out, System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] StringBuilder file, int cch, IntPtr fd, uint flags);
        void GetIDList(out IntPtr pidl);
        void SetIDList(IntPtr pidl);
        void GetDescription([System.Runtime.InteropServices.Out, System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] StringBuilder name, int cch);
        void SetDescription([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string name);
        void GetWorkingDirectory([System.Runtime.InteropServices.Out, System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] StringBuilder dir, int cch);
        void SetWorkingDirectory([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string dir);
        void GetArguments([System.Runtime.InteropServices.Out, System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] StringBuilder args, int cch);
        void SetArguments([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string args);
        void GetHotkey(out short key);
        void SetHotkey(short key);
        void GetShowCmd(out int cmd);
        void SetShowCmd(int cmd);
        void GetIconLocation([System.Runtime.InteropServices.Out, System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] StringBuilder path, int cch, out int icon);
        void SetIconLocation([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string path, int icon);
        void SetRelativePath([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string path, uint reserved);
        void Resolve(IntPtr hwnd, uint flags);
        void SetPath([System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.LPWStr)] string file);
    }

    void MakeShortcut()
    {
        try
        {
            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            string exe = Launcher();
            var link = (IShellLinkW)new ShellLink();
            link.SetPath(exe);
            link.SetWorkingDirectory(root);
            link.SetIconLocation(exe, 0);
            link.SetDescription("Project DIVA F 2nd");
            ((System.Runtime.InteropServices.ComTypes.IPersistFile)link).Save(Path.Combine(desktop, "Project DIVA F 2nd.lnk"), true);
        }
        catch (Exception ex) { Append("The desktop shortcut could not be made: " + ex.Message); }
    }

    void Play()
    {
        try
        {
            Process.Start(new ProcessStartInfo(Launcher()) { WorkingDirectory = root });
            Close();
        }
        catch (Exception ex) { MessageBox.Show(this, "The game could not start: " + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error); }
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (proc != null)
        {
            if (MessageBox.Show(this, "Stop the setup? The next one picks up where this one stopped.", Text,
                                MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) { e.Cancel = true; return; }
            stopping = true;
            // The whole tree: Setup.ps1, winget, RPCS3, the compiler.
            try
            {
                var kill = new ProcessStartInfo("taskkill", "/T /F /PID " + proc.Id) { CreateNoWindow = true, UseShellExecute = false };
                Process.Start(kill).WaitForExit();
            }
            catch { }
        }
        base.OnFormClosing(e);
    }
}
