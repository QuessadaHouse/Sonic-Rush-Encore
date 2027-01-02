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
[assembly: AssemblyVersion("1.2.1.0")]
[assembly: AssemblyFileVersion("1.2.1.0")]
[assembly: AssemblyInformationalVersion("1.2.1")]

static class RomPicker {
    static readonly string Home = AppDomain.CurrentDomain.BaseDirectory;
    const string Title = "Sonic Rush Encore";
    const string RomHash = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986";

    static bool HasPack(string name,string digest) {
        string file=Path.Combine(Home,name);
        if(!File.Exists(file))return false;
        using(var stream=File.OpenRead(file))
        using(var sha=SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","").ToLowerInvariant()==digest;
    }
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
            // A virus scanner may still hold one of the files just extracted.
            for (int attempt = 0; ; attempt++) {
                try { Directory.Move(stage, runtime); break; }
                catch (IOException) { if (attempt == 20) throw; }
                catch (UnauthorizedAccessException) { if (attempt == 20) throw; }
                System.Threading.Thread.Sleep(250);
            }
        } finally {
            if (Directory.Exists(stage)) Directory.Delete(stage, true);
        }
        return runtime;
    }

    // Compatibility for completed USA saves with the two final story counters
    // but no transient Extra flag. A stale or torn record must not unlock.
    internal static bool CompletedPair(byte[] data) {
        if(data.Length!=8192 || System.Text.Encoding.ASCII.GetString(data,0,11)!="sonic_rush_")return false;
        int best=-1; uint latest=0;
        for(int i=0;i<8000;i+=800) {
            uint seq=BitConverter.ToUInt32(data,i+16);
            if(seq==uint.MaxValue)continue;
            if(best<0 || seq>latest){best=i;latest=seq;}
        }
        if(best<0)return false;
        int other=best%1600==0?best+800:best-800;
        for(int j=12;j<800;j++)if(data[best+j]!=data[other+j])return false;
        uint crc=uint.MaxValue;
        for(int j=16;j<800;j++){
            crc^=data[best+j];
            for(int k=0;k<8;k++)crc=(crc>>1)^((crc&1)!=0?0xedb88320U:0U);
        }
        return (~crc)==BitConverter.ToUInt32(data,best+12)
            && (BitConverter.ToUInt32(data,best+20)&0x003e0300u)==0x003e0300u
            && BitConverter.ToUInt16(data,best+24)==26 && BitConverter.ToUInt16(data,best+112)==28
            && data[best+27]==127 && data[best+115]==127;
    }

    static bool FormsReady() {
        return HasPack("sr_super_blz.bin","1ad520faa41f011abcbb6966fcaf9f4ed3bd3f18364672383ea9cdb9bd2f966c") &&
            HasPack("sr_super_son.bin","78c09664bae2127bb794a43e04cf2bd842e317a279ad88d1ae4573fcc273f0b8") &&
            HasPack("sr_super_transform.bin","861dcbd9d48c52d4c0f4b202dc55aea68fce8ba92bdf9295e4ad898759779860") && HasPack("sr_super_result_pose.bin","f5d6f2c8717942fea35172d95b1eb32632a7ad2a113213852d3d163533b583ea");
    }
    static void PrepareForms(string runtime,string rom) {
        if (FormsReady()) return;
        var prep = new ProcessStartInfo {
            FileName=Path.Combine(runtime,"python","python.exe"),
            WorkingDirectory=Path.Combine(runtime,"scripts","forms"),
            Arguments="-I -B prepare.py \""+rom+"\"",
            CreateNoWindow=true,UseShellExecute=false,RedirectStandardError=true
        };
        using (var child=Process.Start(prep)) {
            var text=new System.Text.StringBuilder();
            child.ErrorDataReceived+=delegate(object sender,DataReceivedEventArgs e){if(e.Data!=null)lock(text)text.AppendLine(e.Data);};
            child.BeginErrorReadLine();
            // Takes seconds on a normal PC. A crashed helper can also sit behind a debugger (Wine/Proton).
            if(!child.WaitForExit(180000)) { try{child.Kill();}catch{} child.WaitForExit(10000); throw new IOException("Super Forms preparation timed out."); }
            child.WaitForExit();
            string error; lock(text)error=text.ToString();
            if(child.ExitCode!=0 || !FormsReady())
                throw new IOException("Super Forms preparation failed. Existing files were preserved. "+error);
        }
    }
    // Super Forms are optional. If this PC cannot prepare them the rest of the
    // game must still open; try again only when a new version is installed.
    static void TryPrepareForms(string runtime,string rom,string id,bool quiet) {
        string skip=Path.Combine(Home,".encore-forms-skipped");
        // An interrupted preparation can leave its private working folder.
        foreach(string old in Directory.GetDirectories(Home,".forms-*"))
            try{RuntimeIntegrity.CheckNotReparse(old);Directory.Delete(old,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        if(FormsReady()) { if(File.Exists(skip))File.Delete(skip); return; }
        if(File.Exists(skip) && File.ReadAllText(skip).Trim()==id) return;
        try { PrepareForms(runtime,rom); if(File.Exists(skip))File.Delete(skip); }
        catch(Exception error) {
            File.WriteAllText(skip,id+"\n");
            bool pt=System.Globalization.CultureInfo.CurrentUICulture.Name.StartsWith("pt",StringComparison.OrdinalIgnoreCase);
            string text=pt?"Super Sonic e Burning Blaze não puderam ser preparados neste PC. O restante do jogo funciona normalmente.":"Super Sonic and Burning Blaze could not be prepared on this PC. The rest of the game works normally.";
            if(quiet) Console.Error.WriteLine(text+" "+error.Message);
            else MessageBox.Show(text+"\n\n"+error.Message,Title,MessageBoxButtons.OK,MessageBoxIcon.Warning);
        }
    }
    static void Play(string requested, bool setupOnly = false) {
        string cachedRom = Path.Combine(Home, "game.nds");
        string rom = requested ?? (ValidRom(cachedRom) ? cachedRom : ChooseRom());
        if (rom == null) return;
        if (!ValidRom(rom)) throw new IOException("Choose an unmodified Sonic Rush USA revision 0 ROM.");
        FirstRunProfile.Choice firstRun = null;
        // Setup-only, mod manager and voice importer do not enter the wizard.
        // Ask before unpacking/preparing anything: Cancel leaves files unchanged.
        if(!setupOnly) {
            FirstRunProfile.Recover(Home);
            if(FirstRunProfile.IsFresh(Home)) {
                firstRun=FirstRunProfile.Show(Home);
                if(firstRun==null)return;
            }
        }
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
            !File.Exists(Path.Combine(Home, "talk_m_eng.jpscript.bb")) ||
            !File.Exists(Path.Combine(Home, "captions.jpscript.rum")) ||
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
        TryPrepareForms(runtime,cachedRom,id,setupOnly);
        if (setupOnly) return;
        if(firstRun!=null)FirstRunProfile.Commit(Home,firstRun);
        Version version=Assembly.GetExecutingAssembly().GetName().Version;
        var updates=UpdateCheck.Start(Home,new Version(version.Major,version.Minor,version.Build));
        var start = new ProcessStartInfo {
            FileName = Path.Combine(runtime, "RushRuntime.exe"), WorkingDirectory = Home,
            Arguments = "game.nds", UseShellExecute = false
        };
        for(;;) {
        foreach(string key in new System.Collections.ArrayList(start.EnvironmentVariables.Keys))
            if(key.StartsWith("RUSH_",StringComparison.OrdinalIgnoreCase))start.EnvironmentVariables.Remove(key);
        start.EnvironmentVariables["RUSH_LAUNCHER_MANAGED"]="1";
        if(FormsReady()) {
            start.EnvironmentVariables["RUSH_SUPER_POC"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_GENERAL"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_MOVES"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_FASTBOOST"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_SFX"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_TRANSITION"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_RESPECT_QOL"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_CONTACT"]="1";
            start.EnvironmentVariables["RUSH_QOL_QA_STOMP_FX"]="1";
            if(HasPack("blaze.private-mxp","2cba09d53ff6e16c51d5dd1e7bbe995f29d5a764b054c5f9193cdb479ccc850a") &&
            HasPack("sonic.private-mxp","be8aa22a864e6f296667b8126ab28ab9e693417a34a45834c06329cac66cb907")) {
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_PROVENANCE"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_HOST_OFFSCREEN"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_HOST_PRESENT"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_HOST_BOOST_ONLY"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_HOST_MIXED_NATIVE"]="1";
            start.EnvironmentVariables["RUSH_SUPER_QA_HOVER_HOST_PLAYABLE"]="1";
            }
            start.EnvironmentVariables["RUSH_SUPER_QA_REQUIRE_CLEAR"]="1";
            start.EnvironmentVariables["RUSH_SUPER_BOSS_TRIAL"]="1";
            string savePath=Path.Combine(Home,"rush.sav");
            if(File.Exists(savePath) && new FileInfo(savePath).Length==8192 && CompletedPair(File.ReadAllBytes(savePath)))
                start.EnvironmentVariables["RUSH_SUPER_MANUAL_ELIGIBILITY_QA"]="ENCORE12-MANUAL-REAL-RINGS-STORY-ONLY";
        }
        int status;
        using(var game=Process.Start(start)){game.WaitForExit();status=game.ExitCode;}
        if(status==73) {
            try { PerformanceDetector.Show(Home,runtime,true); }
            catch(Exception error) { MessageBox.Show(error.Message,Title,MessageBoxButtons.OK,MessageBoxIcon.Error); }
            continue; // Return to title either after Apply, Cancel or a recoverable detector error.
        }
        if(status==74) continue; // Ordinary renderer/language/voice restarts retain launcher lock.
        break;
        }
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
            using (var dialog = new FolderBrowserDialog { Description = "Step 1 of 2 - Select the extracted folder containing the .flac tracks (not Scans)" }) {
                if (dialog.ShowDialog() != DialogResult.OK) return;
                album = dialog.SelectedPath;
            }
        }
        if (Directory.GetFiles(album, "*.flac").Length == 0) throw new IOException("No FLAC tracks in this folder. Extract the album and select the folder containing the .flac files.");
        if (ffmpeg == null) {
            using (var dialog = new OpenFileDialog { Title = "Step 2 of 2 - Open FFmpeg / bin and select ffmpeg.exe (not the music folder)", Filter = "FFmpeg (ffmpeg.exe)|ffmpeg.exe" }) {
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

    static void ImportJapanese(string source, bool quiet, bool selectJapanese = false) {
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
            if(selectJapanese && !FirstRunProfile.IsFresh(Home)) {
                // Fresh installs defer the voice preference to the first-run
                // wizard; existing players explicitly selecting JP retain
                // the original installer behavior under the launcher lock.
                // Only the explicit installer choice selects Japanese voices.
                // Write the preference atomically under the existing launcher lock.
                string target=Path.Combine(Home,"voice.cfg");
                if(File.Exists(target)) RuntimeIntegrity.CheckNotReparse(target);
                string temp=Path.Combine(Home,"voice-"+Guid.NewGuid().ToString("N")+".tmp");
                try {
                    using(var file=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                    using(var writer=new StreamWriter(file,new System.Text.UTF8Encoding(false))) {
                        writer.Write("ja\r\n");writer.Flush();file.Flush(true);
                    }
                    RuntimeIntegrity.CheckNotReparse(temp);
                    if(File.Exists(target)) {
                        RuntimeIntegrity.CheckNotReparse(target);
                        File.Replace(temp,target,null);
                    } else File.Move(temp,target);
                } finally { if(File.Exists(temp)) { RuntimeIntegrity.CheckNotReparse(temp); File.Delete(temp); } }
            }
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
                    if(args.Length==1 && args[0]=="--detect-settings") {
                        if(!ValidRom(Path.Combine(Home,"game.nds")))throw new IOException("Import a valid USA ROM and launch the game once first.");
                        string id;
                        using(var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("runtime-id"))
                        using(var reader=new StreamReader(stream))id=reader.ReadToEnd().Trim();
                        PerformanceDetector.Show(Home,Unpack(id));
                    }
                    else if(args.Length==1 && args[0]=="--mods") ModManager.Show(Home);
                    else if(args.Length==1 && args[0]=="--update-settings") UpdateCheck.ShowSettings(Home);
                    else if(args.Length==1 && (args[0]=="--updates-on" || args[0]=="--updates-off")) UpdateCheck.SetEnabled(Home,args[0]=="--updates-on");
                    else if (args.Length > 0 && args[0] == "--import-cd") ImportCd(args.Length > 1 ? Path.GetFullPath(args[1]) : null, args.Length > 2 ? Path.GetFullPath(args[2]) : null);
                    else if(args.Length==4 && args[0]=="--import-jp-voices" && args[2]=="--quiet" && args[3]=="--select-japanese")
                        ImportJapanese(Path.GetFullPath(args[1]),true,true);
                    else if(args.Length>0 && args[0]=="--import-jp-voices") ImportJapanese(args.Length>1?Path.GetFullPath(args[1]):null, args.Length==3 && args[2]=="--quiet");
                    else if(args.Length==3 && args[1]=="--setup-only" && args[2]=="--quiet")
                        Play(Path.GetFullPath(args[0]),true);
                    else Play(args.Length == 0 ? null : Path.GetFullPath(args[0]), args.Length == 2 && args[1] == "--setup-only");
                }
            return 0;
        } catch (Exception error) {
            // A short local report helps when setup ran without a window.
            try { File.WriteAllText(Path.Combine(Home,"launcher-error.txt"),DateTime.Now.ToString("s")+" "+error+"\r\n"); } catch { }
            if((args.Length==3 && args[0]=="--import-jp-voices" && args[2]=="--quiet") ||
               (args.Length==4 && args[0]=="--import-jp-voices" && args[2]=="--quiet" && args[3]=="--select-japanese") ||
               (args.Length==3 && args[1]=="--setup-only" && args[2]=="--quiet"))
                Console.Error.WriteLine(error.Message);
            else MessageBox.Show(error.Message,Title,MessageBoxButtons.OK,MessageBoxIcon.Error);
            return 1;
        }
    }
}
