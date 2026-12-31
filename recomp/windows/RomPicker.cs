using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

// Publisher/product identity for the Windows Properties dialog, not a digital signature.
// Encore is an independent fan fork; retain the original upstream notices.
[assembly: AssemblyTitle("Sonic Rush Encore")]
[assembly: AssemblyDescription("Unofficial fan-made ROM import launcher; Encore by Wesley Quessada, based on Sonic Rush Rescreened by laChateauQuay.")]
[assembly: AssemblyCompany("Quessada House")]
[assembly: AssemblyProduct("Sonic Rush Encore")]
[assembly: AssemblyCopyright("Encore contributions by Wesley Quessada / Quessada House (2026); upstream and original game rights retained by their respective owners. See NOTICE.md.")]
[assembly: AssemblyVersion("1.1.1.0")]
[assembly: AssemblyFileVersion("1.1.1.0")]
[assembly: AssemblyInformationalVersion("1.1.1")]

static class RomPicker {
    static readonly string Home = AppDomain.CurrentDomain.BaseDirectory;
    const string Title = "Sonic Rush Encore";
    const string RomHash = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986";

    static bool ValidRom(string path) {
        if (!File.Exists(path) || new FileInfo(path).Length != 64 * 1024 * 1024) return false;
        using (var source = File.OpenRead(path))
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(source)).Replace("-", "").ToLowerInvariant() == RomHash;
    }

    static string ChooseRom() {
        using (var dialog = new OpenFileDialog { Title = "Choose a Sonic Rush USA ROM",
                   Filter = "Nintendo DS ROM (*.nds)|*.nds", InitialDirectory = Home }) {
            while (dialog.ShowDialog() == DialogResult.OK) {
                if (ValidRom(dialog.FileName)) return dialog.FileName;
                MessageBox.Show("Choose an unmodified Sonic Rush USA revision 0 ROM (64 MiB).",
                                Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            }
            return null;
        }
    }

    static string Unpack(string id) {
        RuntimeIntegrity.CheckId(id);
        string cache = Path.Combine(Home, ".encore");
        string runtime = Path.Combine(cache, id);
        Directory.CreateDirectory(cache);
        RuntimeIntegrity.CheckNotReparse(cache);
        using (var payload = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload")) {
            if (payload == null || RuntimeIntegrity.Digest(payload) != id)
                throw new IOException("Embedded runtime fingerprint does not match.");
        }
        if (Directory.Exists(runtime)) {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload"))
            using (var archive = new ZipArchive(stream)) RuntimeIntegrity.Verify(archive, runtime);
            return runtime;
        }
        string stage = Path.Combine(cache, Guid.NewGuid().ToString("N"));
        try {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload"))
            using (var archive = new ZipArchive(stream)) {
                archive.ExtractToDirectory(stage);
                RuntimeIntegrity.Verify(archive, stage);
            }
            Directory.Move(stage, runtime);
        } finally {
            if (Directory.Exists(stage)) Directory.Delete(stage, true);
        }
        return runtime;
    }

    static void Play(string requested, bool setupOnly = false) {
        string cachedRom = Path.Combine(Home, "game.nds");
        string rom = requested ?? (ValidRom(cachedRom) ? cachedRom : ChooseRom());
        if (rom == null) return;
        if (!ValidRom(rom)) throw new IOException("Choose an unmodified Sonic Rush USA revision 0 ROM.");
        string id;
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("runtime-id"))
        using (var reader = new StreamReader(stream)) id = reader.ReadToEnd().Trim();
        string runtime = Unpack(id);
        string marker = Path.Combine(Home, ".encore-art");
        if (rom != cachedRom || !File.Exists(marker) || File.ReadAllText(marker) != id ||
            !File.Exists(Path.Combine(Home, "viewport-art.bin")) ||
            !File.Exists(Path.Combine(Home, "lcd-font.bin")) ||
            !File.Exists(Path.Combine(Home, "desktop-bars.bin")) ||
            !File.Exists(Path.Combine(Home, "language-bars.bin")) ||
            !File.Exists(Path.Combine(Home, "talk_m_eng.ptbr.bb")) ||
            !File.Exists(Path.Combine(Home, "menus.ptbr.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-en.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-fr.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-de.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-it.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-es.rum")) ||
            !File.Exists(Path.Combine(Home, "controls-ja.rum"))) {
            string target = Path.GetDirectoryName(cachedRom);
            var setup = new ProcessStartInfo {
                FileName = Path.Combine(runtime, "python", "python.exe"),
                Arguments = "-I -B \"runtime_art.py\" \"" + rom + "\" \"" + target + "\" --windows",
                WorkingDirectory = Path.Combine(runtime, "scripts"), CreateNoWindow = true,
                UseShellExecute = false, RedirectStandardError = true
            };
            using (var worker = Process.Start(setup)) {
                string error = worker.StandardError.ReadToEnd();
                worker.WaitForExit();
                if (worker.ExitCode != 0) throw new IOException(error.Length == 0 ? "Could not prepare artwork." : error);
            }
            File.WriteAllText(marker, id);
        }
        File.Copy(Path.Combine(runtime,"game.toml"),Path.Combine(Home,"game.toml"),true);
        if (setupOnly) return;
        Version version=Assembly.GetExecutingAssembly().GetName().Version;
        var updates=UpdateCheck.Start(Home,new Version(version.Major,version.Minor,version.Build));
        using (var game = Process.Start(new ProcessStartInfo {
            FileName = Path.Combine(runtime, "RushRuntime.exe"), WorkingDirectory = Home,
            Arguments = "game.nds", UseShellExecute = false
        })) game.WaitForExit();
        updates.NotifyAfterGame();
    }

    static void ImportCd(string album, string ffmpeg) {
        string rom = Path.Combine(Home, "game.nds");
        if (!ValidRom(rom)) throw new IOException("Import your own USA revision 0 ROM before importing CD audio.");
        string id;
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("runtime-id"))
        using (var reader = new StreamReader(stream)) id = reader.ReadToEnd().Trim();
        string runtime = Unpack(id);
        if (album == null) {
            using (var dialog = new FolderBrowserDialog { Description = "Choose the folder containing your own Sonic Rush album FLAC files" }) {
                if (dialog.ShowDialog() != DialogResult.OK) return;
                album = dialog.SelectedPath;
            }
        }
        if (ffmpeg == null) {
            using (var dialog = new OpenFileDialog { Title = "Choose your local FFmpeg executable", Filter = "FFmpeg (ffmpeg.exe)|ffmpeg.exe" }) {
                if (dialog.ShowDialog() != DialogResult.OK) return;
                ffmpeg = dialog.FileName;
            }
        }
        var setup = new ProcessStartInfo { FileName = Path.Combine(runtime, "python", "python.exe"),
            Arguments = "-I -B \"prepare_local_hd_pack.py\" \"" + album + "\" \"" + Home.TrimEnd(Path.DirectorySeparatorChar) + "\" --ffmpeg \"" + ffmpeg + "\"",
            WorkingDirectory = Path.Combine(runtime, "scripts"), CreateNoWindow = true, UseShellExecute = false,
            RedirectStandardOutput = true };
        using (var worker = Process.Start(setup)) {
            string report = worker.StandardOutput.ReadToEnd(); worker.WaitForExit();
            if(worker.ExitCode != 0) throw new IOException("Could not prepare the local album.");
            MessageBox.Show(report.Length == 0 ? "Local album import completed." : report, Title);
        }
    }

    static void ImportJapanese(string source, bool quiet) {
        string rom = Path.Combine(Home,"game.nds");
        if(!ValidRom(rom)) throw new IOException("Import your own USA revision 0 ROM first.");
        string id;
        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("runtime-id"))
        using(var reader=new StreamReader(stream)) id=reader.ReadToEnd().Trim();
        if(source==null) {
            using(var dialog=new OpenFileDialog { Title="Choose your own original Japanese Sonic Rush ROM", Filter="Nintendo DS ROM (*.nds)|*.nds" }) {
                if(dialog.ShowDialog()!=DialogResult.OK)return;
                source=dialog.FileName;
            }
        }
        string runtime=Unpack(id);
        var setup=new ProcessStartInfo {
            FileName=Path.Combine(runtime,"python","python.exe"),
            Arguments="-I -B \"jp_voice_import.py\" \""+rom+"\" \""+source+"\" \""+Home.TrimEnd(Path.DirectorySeparatorChar)+"\"",
            WorkingDirectory=Path.Combine(runtime,"scripts"),CreateNoWindow=true,UseShellExecute=false,
            RedirectStandardOutput=true
        };
        using(var worker=Process.Start(setup)) {
            string report=worker.StandardOutput.ReadToEnd();worker.WaitForExit();
            if(worker.ExitCode!=0)throw new IOException("Japanese voice import failed: use the original Japanese ROM. Your game and save have not been changed.");
            if(!quiet)MessageBox.Show(report,Title);
        }
    }

    [STAThread]
    static int Main(string[] args) {
#if ENCORE_UPDATE_TEST
        if(args.Length==1 && args[0]=="--test-update-check") return UpdateCheckTests.Run(Home);
#endif
        Application.EnableVisualStyles();
        // Keep one writer for this portable folder and its save.
        try {
            using (File.Open(Path.Combine(Home,".encore.lock"), FileMode.OpenOrCreate,
                             FileAccess.Write,FileShare.None))
                {
                    if(args.Length==1 && args[0]=="--update-settings") UpdateCheck.ShowSettings(Home);
                    else if(args.Length==1 && (args[0]=="--updates-on" || args[0]=="--updates-off")) UpdateCheck.SetEnabled(Home,args[0]=="--updates-on");
                    else if (args.Length > 0 && args[0] == "--import-cd") ImportCd(args.Length > 1 ? Path.GetFullPath(args[1]) : null, args.Length > 2 ? Path.GetFullPath(args[2]) : null);
                    else if(args.Length>0 && args[0]=="--import-jp-voices") ImportJapanese(args.Length>1?Path.GetFullPath(args[1]):null, args.Length==3 && args[2]=="--quiet");
                    else Play(args.Length == 0 ? null : Path.GetFullPath(args[0]), args.Length == 2 && args[1] == "--setup-only");
                }
            return 0;
        } catch (Exception error) {
            if(args.Length==3 && args[0]=="--import-jp-voices" && args[2]=="--quiet")
                Console.Error.WriteLine(error.Message);
            else MessageBox.Show(error.Message,Title,MessageBoxButtons.OK,MessageBoxIcon.Error);
            return 1;
        }
    }
}
