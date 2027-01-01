using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Windows.Forms;

// Import only one ASCII, data-only manifest. ZIP is NEVER extracted. The
// canonical catalog is one atomic file; runtime independently validates it.
internal static class ModManager {
    internal const int MaxMods=16, MaxRules=64, MaxManifest=16384, MaxCatalog=65536, MaxZip=131072;
    static readonly string[] Slots={"sonic-body0","sonic-body1","sonic-eye","sonic-face","sonic-shoes","sonic-spin0","sonic-spin1",
        "blaze-body0","blaze-body1","blaze-eye","blaze-face","blaze-shoes","blaze-spin0","blaze-spin1","blaze-spin2","blaze-spin3"};
    static readonly int[] Counts={16,16,16,16,16,8,16,8,16,16,8,16,16,16,16,16};
    internal sealed class Rule {
        internal string Slot; internal int Index, R,G,B;
        internal string Key {get{return Slot+":"+Index.ToString(CultureInfo.InvariantCulture);}}
        internal string Canonical {get{return String.Format(CultureInfo.InvariantCulture,"color\t{0}\t{1}\t{2}\t{3}\t{4}\n",Slot,Index,R,G,B);}}
    }
    internal sealed class Package {
        internal string Id,Name; internal bool Enabled;
        internal readonly List<Rule> Rules=new List<Rule>();
        public override string ToString(){return Name+" ["+Id+"]";}
    }
    static IOException Invalid(string why){return new IOException(why);}
    static bool IdOk(string s){
        if(s.Length<1||s.Length>40)return false;
        foreach(char c in s)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;
        return true;
    }
    static bool NameOk(string s){
        if(s.Length<1||s.Length>64||s[0]==' '||s[s.Length-1]==' ')return false;
        foreach(char c in s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c==' '))return false;
        return true;
    }
    static int Number(string s,int max){
        if(s.Length<1||s.Length>2)throw Invalid("Invalid numeric palette entry.");
        int n=0;foreach(char c in s){if(c<'0'||c>'9')throw Invalid("Invalid numeric palette entry.");n=n*10+c-'0';}
        if(n>max)throw Invalid("Palette value is outside its supported range.");return n;
    }
    static string[] Lines(byte[] bytes,int limit){
        if(bytes.Length==0||bytes.Length>limit||bytes[bytes.Length-1]!=10)throw Invalid("Invalid data manifest length or missing final newline.");
        foreach(byte c in bytes)if(c!=10&&c!=13&&c!=9&&(c<32||c>126))throw Invalid("Only ASCII data manifests are supported.");
        string[] lines=Encoding.ASCII.GetString(bytes).Split('\n');
        for(int i=0;i<lines.Length;++i){
            if(lines[i].EndsWith("\r"))lines[i]=lines[i].Substring(0,lines[i].Length-1);
            if(lines[i].Length>160||lines[i].IndexOf('\r')>=0)throw Invalid("Oversized or malformed manifest line.");
        }
        return lines;
    }
    static Rule ParseColor(string line){
        string[] f=line.Split('\t');if(f.Length!=6||f[0]!="color")throw Invalid("Unsupported mod operation.");
        int slot=Array.IndexOf(Slots,f[1]);if(slot<0)throw Invalid("Unknown player palette.");
        int index=Number(f[2],Counts[slot]-1);if(index==0)throw Invalid("Palette index 0 is reserved for transparency.");
        return new Rule{Slot=f[1],Index=index,R=Number(f[3],31),G=Number(f[4],31),B=Number(f[5],31)};
    }
    static void Add(Package p,Rule r){
        if(p.Rules.Count==MaxRules)throw Invalid("At most 64 colors per skin are supported.");
        foreach(Rule old in p.Rules)if(old.Key==r.Key)throw Invalid("Duplicate color in skin.");
        p.Rules.Add(r);
    }
    internal static Package ParseManifest(byte[] bytes){
        string[] l=Lines(bytes,MaxManifest);
        if(l.Length<5||l.Length>MaxRules+4||l[0]!="encore-skin-v1")throw Invalid("Unsupported skin manifest.");
        string[] a=l[1].Split('\t'),b=l[2].Split('\t');
        if(a.Length!=2||b.Length!=2||a[0]!="id"||b[0]!="name"||!IdOk(a[1])||!NameOk(b[1]))throw Invalid("Invalid skin ID or name.");
        Package p=new Package{Id=a[1],Name=b[1],Enabled=false};
        for(int i=3;i+1<l.Length;++i)Add(p,ParseColor(l[i]));
        if(p.Rules.Count==0)throw Invalid("Skin must contain a color.");
        return p;
    }
    internal static List<Package> ParseCatalog(byte[] bytes){
        string[] l=Lines(bytes,MaxCatalog);
        if(l.Length>MaxMods*(MaxRules+2)+2||l[0]!="encore-mods-v1")throw Invalid("Unsupported mod catalog.");
        List<Package> mods=new List<Package>();Package p=null;HashSet<string> ids=new HashSet<string>(StringComparer.Ordinal);
        for(int i=1;i+1<l.Length;++i){
            if(p==null){
                string[] f=l[i].Split('\t');
                if(f.Length!=4||f[0]!="mod"||!IdOk(f[1])||!NameOk(f[3])||(f[2]!="0"&&f[2]!="1")||
                   mods.Count==MaxMods||!ids.Add(f[1]))throw Invalid("Invalid or duplicate mod catalog record.");
                p=new Package{Id=f[1],Enabled=f[2]=="1",Name=f[3]};
            }else if(l[i]=="end"){
                if(p.Rules.Count==0)throw Invalid("Empty mod record.");mods.Add(p);p=null;
            }else Add(p,ParseColor(l[i]));
        }
        if(p!=null)throw Invalid("Unclosed mod record.");
        return mods;
    }
    internal static byte[] CatalogBytes(List<Package> mods){
        StringBuilder text=new StringBuilder("encore-mods-v1\n");
        foreach(Package p in mods){
            text.Append("mod\t").Append(p.Id).Append('\t').Append(p.Enabled?"1":"0").Append('\t').Append(p.Name).Append('\n');
            foreach(Rule r in p.Rules)text.Append(r.Canonical);
            text.Append("end\n");
        }
        byte[] result=Encoding.ASCII.GetBytes(text.ToString());ParseCatalog(result);return result;
    }
    // Source package paths may be selected with normal Windows dialogs.
    // Refuse any redirected component, and never derive a write path from it.
    static void NotRedirected(string path){
        string full=Path.GetFullPath(path);RuntimeIntegrity.CheckNotReparse(full);
        DirectoryInfo d=Directory.Exists(full)?new DirectoryInfo(full):new FileInfo(full).Directory;
        while(d!=null){RuntimeIntegrity.CheckNotReparse(d.FullName);d=d.Parent;}
    }
    static byte[] ReadFile(string path,int max){
        NotRedirected(path);
        if((File.GetAttributes(path)&FileAttributes.Directory)!=0)throw Invalid("A regular manifest file is required.");
        using(var file=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
            RuntimeIntegrity.CheckNotReparse(path);
            if(file.Length<1||file.Length>max)throw Invalid("Package file exceeds the size limit.");
            return ReadExactly(file,(int)file.Length);
        }
    }
    static byte[] ReadExactly(Stream stream,int size){
        byte[] bytes=new byte[size];int at=0;
        while(at<size){int n=stream.Read(bytes,at,size-at);if(n<=0)throw Invalid("Truncated package data.");at+=n;}
        if(stream.ReadByte()!=-1)throw Invalid("Package data exceeds the declared size.");
        return bytes;
    }
    static int U16(byte[] b,int p){
        if(p<0||p>b.Length-2)throw Invalid("Truncated ZIP metadata.");
        return b[p]|(b[p+1]<<8);
    }
    static uint U32(byte[] b,int p){
        if(p<0||p>b.Length-4)throw Invalid("Truncated ZIP metadata.");
        return (uint)(b[p]|(b[p+1]<<8)|(b[p+2]<<16)|(b[p+3]<<24));
    }
    static bool ManifestName(byte[] b,int at,int len){
        const string name="manifest.txt";if(len!=name.Length||at<0||at>b.Length-len)return false;
        for(int i=0;i<len;++i)if(b[at+i]!=(byte)name[i])return false;return true;
    }
    static uint Crc(byte[] b){
        uint c=0xffffffffu;foreach(byte x in b){c^=x;for(int i=0;i<8;++i)c=(c>>1)^((c&1)!=0?0xedb88320u:0);}
        return ~c;
    }
    // Only harmless, well-formed timestamp extras are permitted. In
    // particular, ZIP64 and Unix link payload extras are never interpreted.
    static void CheckExtras(byte[] z,int at,int len){
        if(len<0||len>1024||at<0||at>z.Length-len)throw Invalid("Invalid ZIP extra length.");
        int end=at+len;bool ut=false,ntfs=false;
        while(at<end){
            if(end-at<4)throw Invalid("Truncated ZIP extra header.");
            int id=U16(z,at),n=U16(z,at+2);at+=4;
            if(n>end-at)throw Invalid("Truncated ZIP extra.");
            if(id==0x5455&&!ut){
                // Extended timestamp: flags byte + zero to three timestamps.
                if(n<1||n>13||(n-1)%4!=0||(z[at]&~7)!=0)throw Invalid("Invalid ZIP timestamp.");
                ut=true;
            }else if(id==0x000a&&!ntfs){
                // NTFS reserved bytes followed by one 24-byte timestamp tag.
                if(n!=32||U32(z,at)!=0||U16(z,at+4)!=1||U16(z,at+6)!=24)throw Invalid("Invalid ZIP NTFS timestamp.");
                ntfs=true;
            }else throw Invalid("Unsupported or duplicate ZIP extra.");
            at+=n;
        }
    }
    // Strict single-entry ZIP v1, no comments/multi-disk/ZIP64/encryption,
    // no hidden entries or extraction. Inspect central and local metadata to
    // reject symlinks/directories before opening .NET's bounded stream.
    internal static byte[] ZipManifest(byte[] z){
        if(z.Length<100||z.Length>MaxZip)throw Invalid("Invalid skin ZIP size.");
        int e=z.Length-22;
        if(U32(z,e)!=0x06054b50u||U16(z,e+4)!=0||U16(z,e+6)!=0||U16(z,e+8)!=1||U16(z,e+10)!=1||U16(z,e+20)!=0)
            throw Invalid("ZIP must contain exactly one manifest.txt, no archive comments.");
        uint cs=U32(z,e+12),co=U32(z,e+16);
        if(co>int.MaxValue||cs>int.MaxValue||co>e||cs!=e-co||cs<46)throw Invalid("Invalid ZIP directory.");
        int c=(int)co;
        if(U32(z,c)!=0x02014b50u)throw Invalid("Invalid ZIP entry.");
        int flags=U16(z,c+8),method=U16(z,c+10),nl=U16(z,c+28),ex=U16(z,c+30),cl=U16(z,c+32);
        uint crc=U32(z,c+16),compressed=U32(z,c+20),plain=U32(z,c+24),attrs=U32(z,c+38);
        if((flags&~0x080e)!=0||(method!=0&&method!=8)||plain<1||plain>MaxManifest||compressed<1||compressed>MaxZip||
           (method==0&&(compressed!=plain||(flags&6)!=0))||!ManifestName(z,c+46,nl)||46+nl+ex+cl!=cs||ex>1024||cl!=0||
           U16(z,c+34)!=0||U32(z,c+42)!=0||(attrs&0x450u)!=0)
            throw Invalid("ZIP has unsupported flags, type, name or size.");
        CheckExtras(z,c+46+nl,ex);
        // Reject special Unix mode bits even if creator-OS metadata lies.
        uint mode=(attrs>>16)&0xf000u;
        if(mode!=0&&mode!=0x8000u)throw Invalid("ZIP links and special files are refused.");
        if(U32(z,0)!=0x04034b50u||U16(z,6)!=flags||U16(z,8)!=method||
           !ManifestName(z,30,U16(z,26))||U16(z,28)>1024)throw Invalid("Inconsistent ZIP local entry.");
        CheckExtras(z,30+U16(z,26),U16(z,28));
        int data=30+U16(z,26)+U16(z,28);long end=(long)data+compressed;
        if(end>c)throw Invalid("ZIP entry overlaps central directory.");
        int d=(int)end;
        if((flags&8)==0){
            if(d!=c||U32(z,14)!=crc||U32(z,18)!=compressed||U32(z,22)!=plain)throw Invalid("Inconsistent ZIP entry lengths.");
        }else{
            // Descriptor mode allows each local CRC/size to be zero or the
            // exact central value, never contradictory or ZIP64 sentinels.
            uint lc=U32(z,14),ls=U32(z,18),lp=U32(z,22);
            if((lc!=0&&lc!=crc)||(ls!=0&&ls!=compressed)||(lp!=0&&lp!=plain))throw Invalid("Inconsistent ZIP descriptor header.");
            if(c-d==16&&U32(z,d)==0x08074b50u)d+=4;
            if(c-d!=12||U32(z,d)!=crc||U32(z,d+4)!=compressed||U32(z,d+8)!=plain)throw Invalid("Invalid ZIP data descriptor.");
        }
        using(var memory=new MemoryStream(z,false))
        using(var zip=new ZipArchive(memory,ZipArchiveMode.Read)){
            if(zip.Entries.Count!=1)throw Invalid("ZIP must contain one manifest.");
            var entry=zip.Entries[0];
            if(entry.FullName!="manifest.txt"||entry.Length!=plain||entry.CompressedLength!=compressed)throw Invalid("ZIP metadata mismatch.");
            using(var stream=entry.Open()){
                byte[] manifest=ReadExactly(stream,(int)plain);
                if(Crc(manifest)!=crc)throw Invalid("ZIP checksum mismatch.");
                return manifest;
            }
        }
    }
    internal static Package ImportZip(string path){return ParseManifest(ZipManifest(ReadFile(path,MaxZip)));}
    internal static Package ImportFolder(string path){
        string root=Path.GetFullPath(path);NotRedirected(root);
        // Bounded enumeration: a directory with a million entries is rejected
        // after the second one, without allocating a giant path array.
        using(var entries=Directory.EnumerateFileSystemEntries(root).GetEnumerator()){
            if(!entries.MoveNext())throw Invalid("Folder must contain ONLY manifest.txt.");
            string manifest=entries.Current;
            if(Path.GetFileName(manifest)!="manifest.txt"||entries.MoveNext())throw Invalid("Folder must contain ONLY manifest.txt.");
            return ParseManifest(ReadFile(manifest,MaxManifest));
        }
    }
    internal static List<Package> Load(string home){
        string path=Path.Combine(home,"mods.cfg");
        return File.Exists(path)?ParseCatalog(ReadFile(path,MaxCatalog)):new List<Package>();
    }
    internal static void Save(string home,List<Package> mods){
        NotRedirected(home);byte[] bytes=CatalogBytes(mods);
        string path=Path.Combine(home,"mods.cfg"),tmp=Path.Combine(home,".encore-mods-"+Guid.NewGuid().ToString("N")+".tmp");
        bool created=false;
        try{
            using(var file=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){created=true;file.Write(bytes,0,bytes.Length);file.Flush(true);}
            NotRedirected(home);RuntimeIntegrity.CheckNotReparse(tmp);
            if(File.Exists(path)){NotRedirected(path);File.Replace(tmp,path,null);}
            else {if(Directory.Exists(path))throw Invalid("Mod catalog path is a directory.");File.Move(tmp,path);}
            created=false;
        }finally{if(created&&File.Exists(tmp)){RuntimeIntegrity.CheckNotReparse(tmp);File.Delete(tmp);}}
    }
    internal static void Show(string home){
        bool pt=CultureInfo.CurrentUICulture.Name.StartsWith("pt",StringComparison.OrdinalIgnoreCase);
        Func<string,string,string> tr=(en,br)=>pt?br:en;
        List<Package> mods;
        try{mods=Load(home);}
        catch(IOException){
            // A malformed local catalog boots stock. Allow explicit repair,
            // but never overwrite it unless the player clicks Apply.
            if(MessageBox.Show(tr("The mod catalog is invalid. Start an empty draft? The original catalog will remain unchanged unless you Apply.",
                                   "O catálogo de mods é inválido. Abrir um rascunho vazio? O catálogo original não será alterado até você Aplicar."),
                               tr("Encore Mod Manager","Gerenciador de mods Encore"),MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
            mods=new List<Package>();
        }
        using(var form=new Form{Text=tr("Encore Mod Manager","Gerenciador de mods Encore"),Width=620,Height=460,StartPosition=FormStartPosition.CenterScreen,
                                FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false}){
            var info=new Label{Left=12,Top=12,Width=585,Height=55,Text=tr(
                "Cosmetic palette skins only. Checked = enabled. Lowest to highest priority: later skins win individual colors. Changes apply on the next game launch.",
                "Apenas skins de paleta. Marcado = ativo. Prioridade crescente: a skin posterior vence conflitos de cor. Mudanças valem ao abrir o jogo novamente.")};
            var list=new CheckedListBox{Left=12,Top=76,Width=420,Height=262,CheckOnClick=true};
            form.Controls.Add(info);form.Controls.Add(list);
            Action sync=delegate{for(int i=0;i<mods.Count;++i)mods[i].Enabled=list.GetItemChecked(i);};
            Action<int> refresh=delegate(int i){list.Items.Clear();foreach(Package p in mods)list.Items.Add(p,p.Enabled);if(i>=0&&i<mods.Count)list.SelectedIndex=i;};
            Action<Package> import=delegate(Package p){
                sync();if(mods.Count>=MaxMods)throw Invalid("At most 16 skins may be installed.");
                foreach(Package old in mods)if(old.Id==p.Id)throw Invalid("This skin ID is already installed.");
                mods.Add(p);refresh(mods.Count-1);
            };
            Action<string,string,EventHandler,int> button=delegate(string en,string br,EventHandler click,int y){
                var b=new Button{Left=444,Top=y,Width=143,Height=30,Text=tr(en,br)};b.Click+=click;form.Controls.Add(b);
            };
            Action<Action> guard=delegate(Action a){try{a();}catch(Exception ex){MessageBox.Show(form,ex.Message,form.Text,MessageBoxButtons.OK,MessageBoxIcon.Warning);}};
            button("Import ZIP","Importar ZIP",delegate{guard(delegate{
                using(var d=new OpenFileDialog{Title=tr("Choose a skin ZIP","Escolha um ZIP de skin"),Filter="Skin ZIP (*.zip)|*.zip",Multiselect=false})
                    if(d.ShowDialog(form)==DialogResult.OK)import(ImportZip(d.FileName));
            });},76);
            button("Import folder","Importar pasta",delegate{guard(delegate{
                using(var d=new FolderBrowserDialog{Description=tr("Folder with only manifest.txt","Pasta somente com manifest.txt"),ShowNewFolderButton=false})
                    if(d.ShowDialog(form)==DialogResult.OK)import(ImportFolder(d.SelectedPath));
            });},112);
            button("Move up","Subir",delegate{int i=list.SelectedIndex;if(i<=0)return;sync();Package p=mods[i];mods.RemoveAt(i);mods.Insert(i-1,p);refresh(i-1);},154);
            button("Move down","Descer",delegate{int i=list.SelectedIndex;if(i<0||i+1>=mods.Count)return;sync();Package p=mods[i];mods.RemoveAt(i);mods.Insert(i+1,p);refresh(i+1);},190);
            button("Remove skin","Remover skin",delegate{int i=list.SelectedIndex;if(i<0)return;sync();mods.RemoveAt(i);refresh(Math.Min(i,mods.Count-1));},234);
            button("Disable all","Desativar tudo",delegate{foreach(Package p in mods)p.Enabled=false;refresh(list.SelectedIndex);},270);
            var note=new Label{Left=12,Top=348,Width=585,Height=35,Text=tr("No ROM, save or executable files are edited. Imported skins start disabled.","ROM, save e executáveis não são alterados. Skins importadas começam desativadas.")};form.Controls.Add(note);
            var apply=new Button{Left=344,Top=384,Width=116,Height=30,Text=tr("Apply","Aplicar")};
            apply.Click+=delegate{guard(delegate{sync();Save(home,mods);form.DialogResult=DialogResult.OK;form.Close();});};
            var cancel=new Button{Left=471,Top=384,Width=116,Height=30,Text=tr("Cancel","Cancelar"),DialogResult=DialogResult.Cancel};
            form.Controls.Add(apply);form.Controls.Add(cancel);form.AcceptButton=apply;form.CancelButton=cancel;
            refresh(-1);form.ShowDialog();
        }
    }
}
