using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;

// Trusted first-run presets only. No runtime flags, no save/progression edits.
internal static class FirstRunProfile {
    const string Marker="profile.cfg", Pending=".encore-profile-pending";
    static readonly string[] Codes={"en","en-jp","ja","fr","de","it","es","pt-BR"};
    static readonly string[] Names={"English (official)","English (Japanese Script)","日本語 / Japanese","Français","Deutsch","Italiano","Español","Português (Brasil)"};
    static readonly string[] ConfigNames={"qol.cfg","language.cfg","voice.cfg","display.cfg","soundtrack.cfg","low-spec.cfg"};
    internal sealed class Choice {
        internal bool Encore,LowSpec,Legacy; internal string Language,Voice;
        internal string Record(){return (Legacy?"encore-profile-v1 ":"encore-profile-v2 ")+(Encore?"encore":"original")+" "+Language+" "+Voice+(Legacy?"":" "+(LowSpec?"low":"normal"))+"\n";}
    }
    static bool Pt {get{return CultureInfo.CurrentUICulture.Name.StartsWith("pt",StringComparison.OrdinalIgnoreCase);}}
    static string T(string en,string pt){return Pt?pt:en;}
    static string PathAt(string home,string name){return Path.Combine(home,name);}
    static bool Exists(string f){return File.Exists(f)||Directory.Exists(f);}
    static void CheckHome(string home){RuntimeIntegrity.CheckNotReparse(new DirectoryInfo(home).FullName);}
    static bool IsUserData(string path) {
        string n=Path.GetFileName(path).ToLowerInvariant();
        return n.EndsWith(".cfg")||n.EndsWith(".sav")||n.EndsWith(".dsv")||n.EndsWith(".srm")||
               n.EndsWith(".sav.bak")||n=="settings.toml"||n.StartsWith("settings.")||
               n=="states"||n=="saves"||n=="savestates"||n=="profile"||n==Pending;
    }
    // game.toml is copied by setup, not a user preference on a fresh install.
    // If it differs from the already prepared runtime's canonical template,
    // treat it as an existing user configuration. Never trust arbitrary paths.
    static bool GeneratedGameConfig(string home) {
        string current=PathAt(home,"game.toml");
        if(!Exists(current))return true;
        try {
            if(!File.Exists(current))return false;
            string marker=PathAt(home,".encore-art");
            if(!File.Exists(marker))return false;
            string id=ReadExact(marker,128).Trim();
            RuntimeIntegrity.CheckId(id);
            string cache=PathAt(home,".encore");
            RuntimeIntegrity.CheckNotReparse(cache);
            string run=Path.Combine(cache,id);
            RuntimeIntegrity.CheckNotReparse(run);
            string canonical=Path.Combine(run,"game.toml");
            RuntimeIntegrity.CheckNotReparse(current);RuntimeIntegrity.CheckNotReparse(canonical);
            using(var a=new FileStream(current,FileMode.Open,FileAccess.Read,FileShare.Read))
            using(var b=new FileStream(canonical,FileMode.Open,FileAccess.Read,FileShare.Read)){
                return a.Length<=65536&&a.Length==b.Length&&RuntimeIntegrity.Digest(a)==RuntimeIntegrity.Digest(b);
            }
        }catch(IOException){return false;}catch(UnauthorizedAccessException){return false;}
    }
    internal static bool IsFresh(string home) {
        CheckHome(home);
        foreach(string path in Directory.EnumerateFileSystemEntries(home))if(IsUserData(path))return false;
        return GeneratedGameConfig(home);
    }
    internal static bool VerifiedJapanesePack(string home) {
        string path=PathAt(home,"voice-jp.rjv");
        try {
            if(!File.Exists(path))return false;
            RuntimeIntegrity.CheckNotReparse(path);
            using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)) {
                bool legacy=f.Length==2364060;
                if(!legacy&&f.Length!=2399756)return false;
                byte[] h=new byte[8];if(f.Read(h,0,h.Length)!=h.Length||Encoding.ASCII.GetString(h,0,4)!="RJV1"||
                    BitConverter.ToUInt32(h,4)!=(legacy?424u:425u))return false;
                f.Position=0;
                using(var sha=SHA1.Create())return BitConverter.ToString(sha.ComputeHash(f)).Replace("-","").ToLowerInvariant()==
                    (legacy?"bfad727f94f105796ef3a279d1c92249fba77f7f":"1f558f7fb2220dde9bf5523bc53300eff9bd31ca");
            }
        }catch(IOException){return false;}catch(UnauthorizedAccessException){return false;}
    }
    static void Validate(Choice c,string home) {
        if(c==null||Array.IndexOf(Codes,c.Language)<0||(c.Voice!="en"&&c.Voice!="ja")||
           (c.Voice=="ja"&&!VerifiedJapanesePack(home)))throw new IOException(T("Invalid first-run selection or Japanese voice import missing.","Seleção inicial inválida ou vozes japonesas não importadas."));
    }
    internal static Dictionary<string,string> Settings(Choice c) {
        // v3: super, retrySpecial, stomp, airBoost, homing(0/1), twoDigitLives,
        // superHover, restartAct, restartSpecial. Super is only a preference;
        // the runtime independently requires the native Extra clear gate.
        var settings=new Dictionary<string,string>{
            {"qol.cfg",c.Encore?"v3 1 1 1 1 1 1 0 1 0\n":"v3 0 0 0 0 0 0 0 0 0\n"},
            {"language.cfg",c.Language+"\n"},{"voice.cfg",c.Voice+"\n"},
            // v1 window preset, backend, LCD grid, camera, stage zoom, mode,
            // vsync, triple-buffer, boss zoom, volume, stick, reticle.
            // Existing window size and 1x internal raster remain independent.
            {"display.cfg",c.Encore?"v1 3 0 1 0 3 0 0 0 3 5 0 0\n":"v1 3 0 1 1 0 0 0 0 0 5 0 0\n"},
            {"soundtrack.cfg","vanilla\n"}
        };
        if(!c.Legacy)settings.Add("low-spec.cfg",c.LowSpec?"on\n":"off\n");
        return settings;
    }
    static string ReadExact(string path,int max) {
        RuntimeIntegrity.CheckNotReparse(path);
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
            if(f.Length>max)throw new IOException("Unexpected profile data length.");
            byte[] data=new byte[(int)f.Length];int n=0;
            while(n<data.Length){int got=f.Read(data,n,data.Length-n);if(got<=0)throw new IOException("Incomplete profile data.");n+=got;}
            foreach(byte b in data)if(b>127||b==0)throw new IOException("Invalid profile data.");
            return Encoding.ASCII.GetString(data);
        }
    }
    static void PublishNew(string home,string name,string content) {
        string target=PathAt(home,name);
        if(Exists(target))throw new IOException("Profile destination already exists: "+name);
        string temp=PathAt(home,".encore-profile-"+Guid.NewGuid().ToString("N")+".tmp");
        try {
            using(var f=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None)) {
                byte[] bytes=Encoding.ASCII.GetBytes(content);f.Write(bytes,0,bytes.Length);f.Flush(true);
            }
            RuntimeIntegrity.CheckNotReparse(temp);
            File.Move(temp,target); // Windows no-clobber atomic rename.
        } finally { if(File.Exists(temp)){RuntimeIntegrity.CheckNotReparse(temp);File.Delete(temp);} }
    }
    static Choice Parse(string record) {
        string[] p=record.TrimEnd('\n').Split(' ');
        bool legacy=p.Length==4&&p[0]=="encore-profile-v1";
        bool modern=p.Length==5&&p[0]=="encore-profile-v2"&&(p[4]=="low"||p[4]=="normal");
        if((!legacy&&!modern)||(p[1]!="encore"&&p[1]!="original"))throw new IOException("Invalid first-run recovery data.");
        var c=new Choice{Encore=p[1]=="encore",Language=p[2],Voice=p[3],Legacy=legacy,LowSpec=modern&&p[4]=="low"};
        if(c.Record()!=record)throw new IOException("Invalid first-run recovery data.");
        return c;
    }
    // A pending marker exists only after an explicit confirmed choice. On
    // interrupted publication resume only the identical whitelisted set;
    // never overwrite any file, existing save, or unrelated preference.
    internal static void Recover(string home) {
        CheckHome(home);string pending=PathAt(home,Pending);
        if(!Exists(pending))return;
        if(!GeneratedGameConfig(home))throw new IOException(T("Existing custom game configuration found. The interrupted preset was not applied.","Foi encontrada uma configuração personalizada. O perfil interrompido não foi aplicado."));
        Choice c=Parse(ReadExact(pending,128));Validate(c,home);
        var expected=Settings(c);
        foreach(string path in Directory.EnumerateFileSystemEntries(home)) {
            string name=Path.GetFileName(path);
            if(!IsUserData(path)||name==Pending)continue;
            string value;
            if(!expected.TryGetValue(name,out value)||!File.Exists(path)||ReadExact(path,128)!=value)
                throw new IOException(T("First-run setup was interrupted and existing preferences were found. No files have been overwritten. Please contact Encore support.","A configuração inicial foi interrompida e há preferências existentes. Nenhum arquivo foi sobrescrito. Procure o suporte do Encore."));
        }
        foreach(var entry in expected) {
            string path=PathAt(home,entry.Key);
            if(!Exists(path))PublishNew(home,entry.Key,entry.Value);
            else if(ReadExact(path,128)!=entry.Value)throw new IOException("Existing preference changed during profile recovery.");
        }
        RuntimeIntegrity.CheckNotReparse(pending);
        File.Move(pending,PathAt(home,Marker)); // commit marker last, no clobber.
    }
    internal static void Commit(string home,Choice c) {
        Validate(c,home);
        if(!IsFresh(home))throw new IOException(T("Existing game settings were found. The preset was not applied.","Foram encontradas configurações existentes. O perfil não foi aplicado."));
        PublishNew(home,Pending,c.Record());
        Recover(home);
    }
    static string Summary(bool encore) {
        return encore ? T("Adaptive camera and extended view\nSpecial Stage retry\nAir Boost, Rush homing and Stomp\nTwo-digit lives and Act restart\nSuper Forms after legitimate Extra clear",
                           "Câmera adaptativa e visão ampliada\nRepetir Special Stage\nAir Boost, Homing Rush e Stomp\nVidas com dois dígitos e reinício de ato\nFormas Super após concluir a Extra Zone")
                      : T("Native camera and 1x stage/boss framing\nAll Quality of Life options off\nOriginal movement and soundtrack\nNo assisted retry or restart\nNo Super Forms in ordinary acts",
                           "Câmera nativa e enquadramento 1x\nTodas as opções de qualidade de vida desligadas\nMovimentação e trilha originais\nSem repetição ou reinício assistido\nSem formas Super nas fases normais");
    }
    internal static Choice Show(string home) {
        bool hasJapanese=VerifiedJapanesePack(home);Choice chosen=null;bool selected=false;bool encore=true;
        using(var f=new Form{Text=T("Sonic Rush Encore — Choose your experience","Sonic Rush Encore — Escolha sua experiência"),
             ClientSize=new Size(790,526),StartPosition=FormStartPosition.CenterScreen,
             FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,
             AutoScaleMode=AutoScaleMode.Font,Font=new Font("Segoe UI",10F),BackColor=Color.FromArgb(245,248,252)}) {
            var heading=new Label{Left=18,Top=12,Width=754,Height=32,Text=T("How would you like to play?","Como você quer jogar?"),Font=new Font("Segoe UI",16F,FontStyle.Bold),ForeColor=Color.FromArgb(24,44,74)};
            var subtitle=new Label{Left=18,Top=46,Width=754,Height=30,Text=T("These are starting presets. Change any option in the game later.","São perfis iniciais. Você pode mudar as opções depois, no jogo.")};
            f.Controls.Add(heading);f.Controls.Add(subtitle);
            var cards=new Panel[2];var radios=new RadioButton[2];
            var go=new Button{Left=594,Top=475,Width=176,Height=34,Text=T("Review and confirm","Revisar e confirmar"),Enabled=false};
            Action<int> choose=delegate(int i){
                selected=true;encore=i==1;go.Enabled=true;
                for(int k=0;k<2;k++){
                    radios[k].Checked=k==i;
                    cards[k].BackColor=k==i?Color.FromArgb(223,238,255):Color.White;
                }
            };
            for(int i=0;i<2;i++){
                int index=i;bool modern=i==1;
                var card=new Panel{Left=18+i*388,Top=83,Width=366,Height=195,BorderStyle=BorderStyle.FixedSingle,BackColor=Color.White,Cursor=Cursors.Hand};
                var radio=new RadioButton{Left=12,Top=10,Width=335,Height=30,Text=modern?"ENCORE":"ORIGINAL",Font=new Font("Segoe UI",15F,FontStyle.Bold),Cursor=Cursors.Hand};
                var body=new Label{Left=16,Top=48,Width=330,Height=138,Text=Summary(modern),Font=new Font("Segoe UI",10F),Cursor=Cursors.Hand};
                cards[i]=card;radios[i]=radio;card.Controls.Add(radio);card.Controls.Add(body);f.Controls.Add(card);
                card.Click+=delegate{choose(index);};body.Click+=delegate{choose(index);};
                radio.Click+=delegate{choose(index);};
            }
            var common=new Label{Left=18,Top=286,Width=754,Height=24,Text=T("Both: native 1x internal resolution, original music, customizable controls.","Ambos: resolução interna nativa 1x, trilha original e controles configuráveis.")};
            f.Controls.Add(common);
            var langLabel=new Label{Left=18,Top=320,Width=140,Height=23,Text=T("Text language","Idioma do texto")};
            var lang=new ComboBox{Left=164,Top=315,Width=606,DropDownStyle=ComboBoxStyle.DropDownList};lang.Items.AddRange(Names);lang.SelectedIndex=Pt?7:0;
            var voiceLabel=new Label{Left=18,Top=354,Width=140,Height=23,Text=T("Voice language","Idioma das vozes")};
            var voice=new ComboBox{Left=164,Top=349,Width=606,DropDownStyle=ComboBoxStyle.DropDownList};
            voice.Items.Add(T("English","Inglês"));if(hasJapanese)voice.Items.Add(T("Japanese (verified import)","Japonês (importado e verificado)"));voice.SelectedIndex=hasJapanese?1:0;
            var voiceNote=new Label{Left=164,Top=379,Width=606,Height=35,Text=hasJapanese?T("Text and voices are independent.","Texto e vozes são independentes."):T("Japanese voices are optional; import your own Japan ROM later from the Start menu.","Vozes japonesas opcionais: importe sua ROM Japan depois pelo menu Iniciar.")};
            var low=new CheckBox{Left=18,Top=417,Width=754,Height=25,Checked=false,Text=T("Low Spec mode (for slower computers)","Modo leve (para computadores mais fracos)")};
            var lowNote=new Label{Left=38,Top=444,Width=732,Height=25,Text=T("Keeps game speed at 1x by skipping pictures only when needed.","Prioriza a velocidade em 1x, pulando imagens apenas quando necessário.")};
            var cancel=new Button{Left=474,Top=475,Width=110,Height=34,Text=T("Cancel","Cancelar"),DialogResult=DialogResult.Cancel};
            f.Controls.AddRange(new Control[]{langLabel,lang,voiceLabel,voice,voiceNote,low,lowNote,cancel,go});f.CancelButton=cancel;f.AcceptButton=go;
            go.Click+=delegate{
                if(!selected)return;
                var c=new Choice{Encore=encore,Language=Codes[lang.SelectedIndex],Voice=voice.SelectedIndex==1?"ja":"en",LowSpec=low.Checked};
                string details=(encore?"ENCORE":"ORIGINAL")+"\n\n"+Summary(encore)+"\n\n"+
                    T("Text: ","Texto: ")+Names[lang.SelectedIndex]+"\n"+T("Voices: ","Vozes: ")+voice.SelectedItem+"\n"+
                    T("Performance: ","Desempenho: ")+(c.LowSpec?T("Low Spec","Modo leve"):T("Normal","Normal"))+"\n"+
                    T("Internal resolution: native 1x\nOriginal soundtrack\nThese settings can be changed later.",
                      "Resolução interna: nativa 1x\nTrilha original\nVocê pode mudar as configurações depois.");
                if(MessageBox.Show(f,details,T("Confirm your preset","Confirmar seu perfil"),MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
                chosen=c;f.DialogResult=DialogResult.OK;f.Close();
            };
            if(f.ShowDialog()!=DialogResult.OK)return null;
            Validate(chosen,home);return chosen;
        }
    }
}
