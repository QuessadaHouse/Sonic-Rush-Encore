using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;

// Optional, local, no-save calibration. Never edits display/renderer/Low Spec preferences.
internal static class PerformanceDetector {
    internal sealed class Sample {
        internal double Speed,ActiveP95,ActiveP99,OverRatio,LateRatio,FrameRate,Pictures;
        internal string Renderer;
    }
    internal sealed class Candidate {
        internal readonly string Renderer; internal readonly int Scale; internal readonly bool Low;
        internal Candidate(string r,int s,bool l){Renderer=r;Scale=s;Low=l;}
        internal string Label {get{return Renderer+" / "+Scale+"x / Low Spec "+(Low?"ON":"OFF");}}
        internal List<Sample> Tests=new List<Sample>();
    }
    // The heaviest scenes measured across all 14 acts, 8 bosses and 7 Special
    // Stages, worst first so an unsuitable setting is rejected quickly.
    internal static readonly string[] Routes={"boss8","boss2","z21"};
    internal const int Frames=600;
    // Decide by the slow frames, with about 13% of the 16.67 ms budget to spare.
    internal static bool Smooth(Sample x,string renderer){
        return x.Renderer==renderer&&x.Speed>=99.5&&x.FrameRate>=59.5&&x.ActiveP95<=14.5&&x.ActiveP99<=16.0&&x.OverRatio<=0.005&&x.LateRatio<=0.005;
    }
    // Low Spec may leave pictures out, never game updates.
    internal static bool FullSpeed(Sample x,string renderer){return x.Renderer==renderer&&x.Speed>=99.0&&x.FrameRate>=59.0&&x.Pictures>=20.0;}
    internal static bool Stable(Candidate c){return c.Tests.Count>=Routes.Length && c.Tests.All(x=>Smooth(x,c.Renderer));}
    internal static bool KeepsSpeed(Candidate c){return c.Tests.Count>=Routes.Length && c.Tests.All(x=>FullSpeed(x,c.Renderer));}
    static bool Pt {get{return CultureInfo.CurrentUICulture.Name.StartsWith("pt",StringComparison.OrdinalIgnoreCase);}}
    static string T(string en,string pt){return Pt?pt:en;}
    static Sample Read(string f){
        var map=new Dictionary<string,string>();foreach(string line in File.ReadAllLines(f)){int i=line.IndexOf('=');if(i>0)map[line.Substring(0,i)]=line.Substring(i+1);}
        Func<string,double> n=k=>double.Parse(map[k],CultureInfo.InvariantCulture);
        double frames=n("frames");if(frames<Frames-10||frames>Frames)throw new IOException("Incomplete measurement.");
        var a=new Sample{Speed=n("speed_percent"),ActiveP95=n("active_p95_ms"),ActiveP99=n("active_p99_ms"),OverRatio=n("active_over_16_67")/frames,LateRatio=n("interval_over_25")/frames,FrameRate=n("game_fps"),Pictures=n("pictures_per_second"),Renderer=map["renderer"]};
        foreach(double v in new double[]{a.Speed,a.ActiveP95,a.ActiveP99,a.OverRatio,a.LateRatio,a.FrameRate,a.Pictures})if(double.IsNaN(v)||double.IsInfinity(v)||v<0)throw new IOException("Invalid measurement.");return a;
    }
    static string Display(string home){
        string f=Path.Combine(home,"display.cfg");string[] tokens=File.Exists(f)?File.ReadAllText(f).Trim().Split(new[]{' ','\t','\r','\n'},StringSplitOptions.RemoveEmptyEntries):new string[0];
        if(tokens.Length!=13||tokens[0]!="v1"||tokens.Skip(1).Any(v=>{int k;return !int.TryParse(v,out k)||k<0||k>200;}))return "v1 3 0 1 0 3 0 0 0 3 0 0 0\n";
        tokens[7]="0";tokens[8]="0"; // measure work without display refresh waits; pacing remains 60 Hz.
        tokens[10]="0"; // silence the benchmark only, before WASAPI.
        return string.Join(" ",tokens)+"\n";
    }
    static void CopyNamed(string home,string runtime,string template){
        foreach(string name in new[]{"game.nds","game.toml","viewport-art.bin","lcd-font.bin","desktop-bars.bin","language-bars.bin","controls-en.rum","controls-fr.rum","controls-de.rum","controls-it.rum","controls-es.rum","controls-ja.rum","menus.ptbr.rum","talk_m_eng.ptbr.bb"}){
            string src=Path.Combine(home,name);RuntimeIntegrity.CheckNotReparse(src);if(!File.Exists(src))throw new IOException(T("Run the game once to prepare its local files.","Abra o jogo uma vez para preparar os arquivos locais.")+" ("+name+")");File.Copy(src,Path.Combine(template,name));
        }
        string bios=Path.Combine(home,"bios","generated-identity.bin");if(File.Exists(bios)){RuntimeIntegrity.CheckNotReparse(bios);Directory.CreateDirectory(Path.Combine(template,"bios"));File.Copy(bios,Path.Combine(template,"bios","generated-identity.bin"));}
        File.Copy(Path.Combine(runtime,"SDL3.dll"),Path.Combine(template,"SDL3.dll"));
        File.WriteAllText(Path.Combine(template,"display.cfg"),Display(home),Encoding.ASCII);
        File.WriteAllText(Path.Combine(template,"soundtrack.cfg"),"vanilla\n",Encoding.ASCII);
        File.WriteAllText(Path.Combine(template,"voice.cfg"),"en\n",Encoding.ASCII);
        File.WriteAllText(Path.Combine(template,"language.cfg"),"en\n",Encoding.ASCII);
        File.WriteAllText(Path.Combine(template,"qol.cfg"),"v3 0 0 0 0 0 0 0 0 0\n",Encoding.ASCII);
    }
    // Only after the player explicitly confirms the recommendation. The portable
    // launcher holds its usual directory lock; rollback restores exact old bytes.
    internal static void Apply(string home,Candidate c){
        if(c==null||(c.Renderer!="hardware"&&c.Renderer!="software")||c.Scale<1||c.Scale>4||((c.Low||c.Renderer=="software")&&c.Scale!=1)||(!Stable(c)&&!(c.Low&&KeepsSpeed(c))))throw new IOException("Recommendation is not valid.");
        RuntimeIntegrity.CheckNotReparse(home);
        var names=new[]{"renderer3d.cfg","resolution3d.cfg","low-spec.cfg"};
        var values=new[]{c.Renderer+"\n",c.Scale.ToString(CultureInfo.InvariantCulture)+"x\n",(c.Low?"on":"off")+"\n"};
        var backups=new string[3];var staged=new string[3];var existed=new bool[3];var done=new bool[3];bool success=false;
        try{
            for(int i=0;i<3;i++){
                string target=Path.Combine(home,names[i]);
                if(Directory.Exists(target))throw new IOException("Invalid settings destination.");
                existed[i]=File.Exists(target);if(existed[i]){RuntimeIntegrity.CheckNotReparse(target);if(new FileInfo(target).Length>128)throw new IOException("Unexpected settings file.");}
                staged[i]=Path.Combine(home,".encore-perf-"+Guid.NewGuid().ToString("N")+".tmp");
                backups[i]=Path.Combine(home,".encore-perf-"+Guid.NewGuid().ToString("N")+".bak");
                using(var f=new FileStream(staged[i],FileMode.CreateNew,FileAccess.Write,FileShare.None)){var data=Encoding.ASCII.GetBytes(values[i]);f.Write(data,0,data.Length);f.Flush(true);}
            }
            for(int i=0;i<3;i++){string target=Path.Combine(home,names[i]);if(existed[i])File.Replace(staged[i],target,backups[i]);else File.Move(staged[i],target);done[i]=true;}
            success=true;
        }catch{
            for(int i=2;i>=0;i--)if(done[i]){string target=Path.Combine(home,names[i]);if(File.Exists(target)&&File.ReadAllText(target)==values[i]){if(existed[i]&&File.Exists(backups[i]))File.Replace(backups[i],target,null);else if(!existed[i])File.Delete(target);}}
            throw;
        }finally{
            for(int i=0;i<3;i++){if(staged[i]!=null&&File.Exists(staged[i]))File.Delete(staged[i]);if(success&&backups[i]!=null&&File.Exists(backups[i]))File.Delete(backups[i]);}
        }
    }
    internal static void Show(string home,string runtime,bool alreadyConfirmed=false){
        if(!alreadyConfirmed&&MessageBox.Show(T("Run a silent graphics calibration? Keep the PC idle for a few minutes. No saves or settings will be changed.","Executar uma calibração gráfica silenciosa? Deixe o PC livre por alguns minutos. Nenhum save ou configuração será alterado."),"Sonic Rush Encore",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        // A run that was killed leaves its private copy behind. Never keep those.
        foreach(string old in Directory.GetDirectories(Path.GetTempPath(),"Encore-performance-*"))
            try{RuntimeIntegrity.CheckNotReparse(old);Directory.Delete(old,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        string tmp=Path.Combine(Path.GetTempPath(),"Encore-performance-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(tmp);RuntimeIntegrity.CheckNotReparse(tmp);
        try {string template=Path.Combine(tmp,"data");Directory.CreateDirectory(template);CopyNamed(home,runtime,template);
            bool cancel=false,finished=false;Candidate recommended=null;var results=new List<Candidate>();var warnings=new List<string>();
            using(var form=new Form{Text=T("Detect Best Settings","Detectar melhores configurações"),Width=620,Height=180,StartPosition=FormStartPosition.CenterScreen,MaximizeBox=false,MinimizeBox=false,FormBorderStyle=FormBorderStyle.FixedDialog}){
                var label=new Label{Left=15,Top=15,Width=570,Height=55,Text=T("Preparing benchmark...","Preparando teste...")};var stop=new Button{Left=454,Top=85,Width=130,Text=T("Cancel","Cancelar")};form.Controls.Add(label);form.Controls.Add(stop);stop.Click+=delegate{cancel=true;stop.Enabled=false;};form.FormClosing+=delegate(object sender,FormClosingEventArgs e){if(!finished){cancel=true;e.Cancel=true;}};
                form.Shown+=delegate{try{
                    bool confirming=false;
                    Func<Candidate,bool> run=delegate(Candidate c){if(!results.Contains(c))results.Add(c);foreach(string route in confirming?new[]{Routes[0]}:Routes){if(cancel)return false;label.Text=c.Label+"\r\n"+(confirming?T("Confirming ","Confirmando "):T("Testing ","Testando "))+route;form.Refresh();string data=Path.Combine(tmp,"case-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(data);foreach(string file in Directory.GetFiles(template))File.Copy(file,Path.Combine(data,Path.GetFileName(file)));if(Directory.Exists(Path.Combine(template,"bios"))){Directory.CreateDirectory(Path.Combine(data,"bios"));File.Copy(Path.Combine(template,"bios","generated-identity.bin"),Path.Combine(data,"bios","generated-identity.bin"));}
                        File.WriteAllText(Path.Combine(data,"renderer3d.cfg"),c.Renderer+"\n",Encoding.ASCII);File.WriteAllText(Path.Combine(data,"resolution3d.cfg"),c.Scale+"x\n",Encoding.ASCII);File.WriteAllText(Path.Combine(data,"low-spec.cfg"),(c.Low?"on":"off")+"\n",Encoding.ASCII);
                        var si=new ProcessStartInfo{FileName=Path.Combine(runtime,"RushRuntime.exe"),Arguments="--bench "+route+" "+Frames.ToString(CultureInfo.InvariantCulture)+" result",WorkingDirectory=data,UseShellExecute=false,CreateNoWindow=true,WindowStyle=ProcessWindowStyle.Hidden};
                        foreach(string key in new System.Collections.ArrayList(si.EnvironmentVariables.Keys))if(key.StartsWith("RUSH_",StringComparison.OrdinalIgnoreCase)||key.StartsWith("NDS_",StringComparison.OrdinalIgnoreCase))si.EnvironmentVariables.Remove(key);
                        si.EnvironmentVariables["NDS_3D_RENDERER"]=c.Renderer=="software"?"soft":"auto";si.EnvironmentVariables["RUSH_3D_SCALE"]=c.Scale.ToString(CultureInfo.InvariantCulture);si.EnvironmentVariables["RUSH_LOW_SPEC"]=c.Low?"1":"0";
                        using(var proc=Process.Start(si)){var watch=Stopwatch.StartNew();while(!proc.WaitForExit(200)){Application.DoEvents();if(cancel||watch.Elapsed.TotalSeconds>240){proc.Kill();proc.WaitForExit();if(cancel)return false;warnings.Add(c.Label+": "+T("took too long","demorou demais"));return false;}}if(proc.ExitCode!=0||!File.Exists(Path.Combine(data,"result.txt"))||File.Exists(Path.Combine(data,"rush.sav"))){warnings.Add(c.Label+": "+T("test did not finish","o teste não terminou"));return false;}}
                        var sample=Read(Path.Combine(data,"result.txt"));c.Tests.Add(sample);
                        RuntimeIntegrity.CheckNotReparse(data);Directory.Delete(data,true); // one copy of the local files at a time
                        if(!(c.Low?FullSpeed(sample,c.Renderer):Smooth(sample,c.Renderer)))return false;
                    }return true;};
                    // Test native first; never recommend a higher scale if a lower scale failed the margin.
                    var passed=new List<Candidate>();
                    for(int scale=1;scale<=4&&!cancel;scale++){var c=new Candidate("hardware",scale,false);if(!run(c)||!Stable(c))break;passed.Add(c);}
                    // Repeat the heaviest scene before recommending; step down if it does not hold.
                    confirming=true;
                    for(int i=passed.Count-1;i>=0&&recommended==null&&!cancel;i--)if(run(passed[i])&&Stable(passed[i]))recommended=passed[i];
                    confirming=false;
                    if(recommended==null&&!cancel){var s=new Candidate("software",1,false);if(run(s)&&Stable(s))recommended=s;}
                    if(recommended==null&&!cancel){foreach(string renderer in new[]{"hardware","software"}){var c=new Candidate(renderer,1,true);
                        // Both keep the game at full speed: prefer the one that shows more pictures.
                        if(run(c)&&KeepsSpeed(c)&&(recommended==null||c.Tests.Min(x=>x.Pictures)>recommended.Tests.Min(x=>x.Pictures)))recommended=c;if(cancel)break;}}
                }catch(Exception err){warnings.Add(err.Message);}finally{finished=true;form.Close();}};form.ShowDialog();
            }
            if(cancel)return;
            var report=new StringBuilder();report.AppendLine(T("Recommendation (three of the heaviest scenes, with a safety margin; not a guarantee for every scene):","Recomendação (três das cenas mais pesadas, com margem de segurança; não é garantia para todas as cenas):"));
            report.AppendLine(recommended==null?T("No stable setting found. Start at 1x, test both renderers and enable Low Spec.","Nenhuma configuração estável encontrada. Comece em 1x, teste os dois renderizadores e ative o modo leve."):recommended.Label);
            // One line per setting, always the worst scene.
            foreach(var c in results)if(c.Tests.Count>0)report.AppendLine(c.Label+": "+string.Format(CultureInfo.InvariantCulture,T("game speed {0:F1}%, {1:F0} pictures/s, slow frames {2:F1} ms","velocidade do jogo {0:F1}%, {1:F0} imagens/s, quadros lentos {2:F1} ms"),c.Tests.Min(x=>x.Speed),c.Tests.Min(x=>x.Pictures),c.Tests.Max(x=>x.ActiveP95)));
            foreach(string warning in warnings)report.AppendLine(warning);
            if(recommended==null)report.AppendLine(T("Change these settings in Options > Display. No game settings changed.","Altere essas opções em Opções > Vídeo. Nenhuma configuração foi modificada."));
            if(recommended==null){MessageBox.Show(report.ToString(),"Sonic Rush Encore",MessageBoxButtons.OK,MessageBoxIcon.Information);return;}
            if(MessageBox.Show(report.ToString()+"\n\n"+T("Apply these three settings now?","Aplicar essas três configurações agora?"),"Sonic Rush Encore",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)==DialogResult.Yes){Apply(home,recommended);MessageBox.Show(T("Settings applied. Your save and other preferences are unchanged.","Configurações aplicadas. Seu save e as demais preferências foram preservados."),"Sonic Rush Encore",MessageBoxButtons.OK,MessageBoxIcon.Information);}
        }finally{RuntimeIntegrity.CheckNotReparse(tmp);if(Directory.Exists(tmp))Directory.Delete(tmp,true);}
    }
}