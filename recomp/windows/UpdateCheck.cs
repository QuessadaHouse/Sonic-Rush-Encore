using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;

// Read-only release notification. No downloader, credentials, or DS networking.
internal sealed class UpdateCheck {
    internal const string ApiUrl = "https://api.github.com/repos/QuessadaHouse/Sonic-Rush-Encore/releases/latest";
    internal const string ReleasesUrl = "https://github.com/QuessadaHouse/Sonic-Rush-Encore/releases";
    private const string Preference = "update-notifications.cfg", Attempt = "update-check.utc", Notified = "update-notified.version";
    private const int MaxResponse = 128 * 1024;
    private readonly string home;
    private readonly Version installed;
    private volatile Version newer;

    private UpdateCheck(string home, Version installed) {
        this.home = home; this.installed = installed;
    }

    internal static bool Enabled(string home) {
        // RecompLauncher installs every release itself and asks games not to check.
        if(Environment.GetEnvironmentVariable("RECOMPLAUNCHER")=="1") return false;
        try { return !String.Equals(File.ReadAllText(Path.Combine(home,Preference)).Trim(), "off", StringComparison.OrdinalIgnoreCase); }
        catch (FileNotFoundException) { return true; }
        catch (Exception) { return false; }
    }

    internal static void SetEnabled(string home, bool enabled) {
        File.WriteAllText(Path.Combine(home,Preference),enabled?"on\n":"off\n",Encoding.ASCII);
    }

    internal static Version StableTag(string tag) {
        if(String.IsNullOrEmpty(tag) || tag.Length>32 ||
           !Regex.IsMatch(tag,@"\Av?(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z",RegexOptions.CultureInvariant))
            return null;
        Version v;
        return Version.TryParse(tag.TrimStart('v'),out v) ? v : null;
    }

    internal static Version ReadRelease(string json) {
        if(String.IsNullOrEmpty(json) || json.Length>MaxResponse) return null;
        try {
            var parser = new JavaScriptSerializer { MaxJsonLength=MaxResponse, RecursionLimit=16 };
            var item=parser.DeserializeObject(json) as IDictionary<string,object>;
            object draft,pre,tag;
            if(item==null || !item.TryGetValue("draft",out draft) ||
                !(draft is bool) || (bool)draft ||
                !item.TryGetValue("prerelease",out pre) || !(pre is bool) || (bool)pre ||
                !item.TryGetValue("tag_name",out tag)) return null;
            return StableTag(tag as string);
        } catch (Exception) { return null; }
    }

    private static Version Fetch() {
        // Fixed public HTTPS GET; never trust a URL in API response.
        ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
        var request=(HttpWebRequest)WebRequest.Create(ApiUrl);
        request.Method="GET";
        request.Accept="application/vnd.github+json";
        request.UserAgent="SonicRushEncore-UpdateCheck";
        request.AllowAutoRedirect=false;
        request.UseDefaultCredentials=false;
        request.Credentials=null;
        request.Proxy=null; // no ambient proxy authentication
        request.Timeout=3500;
        request.ReadWriteTimeout=3500;
        using(var deadline=new System.Threading.Timer(delegate(object ignored){try{request.Abort();}catch(Exception){}},null,5000,Timeout.Infinite))
        using(var response=(HttpWebResponse)request.GetResponse()) {
            if(response.StatusCode!=HttpStatusCode.OK || response.ContentLength>MaxResponse) return null;
            using(var input=response.GetResponseStream())
            using(var data=new MemoryStream()) {
                if(input==null)return null;
                byte[] buffer=new byte[4096];
                int got;
                while((got=input.Read(buffer,0,buffer.Length))>0) {
                    if(data.Length+got>MaxResponse) return null;
                    data.Write(buffer,0,got);
                }
                return ReadRelease(Encoding.UTF8.GetString(data.ToArray()));
            }
        }
    }

    // One attempted request per 24 hours including offline/error attempts.
    internal static Version CheckIfDue(string home,Version installed,DateTime utcNow,Func<Version> fetch) {
        try {
            if(installed==null || !Enabled(home))return null;
            string stamp=Path.Combine(home,Attempt);
            long previous;
            if(File.Exists(stamp) && Int64.TryParse(File.ReadAllText(stamp).Trim(),NumberStyles.None,CultureInfo.InvariantCulture,out previous)
               && previous>=0 && previous<=utcNow.Ticks && utcNow.Ticks-previous<TimeSpan.TicksPerDay)
                return null;
            File.WriteAllText(stamp,utcNow.Ticks.ToString(CultureInfo.InvariantCulture),Encoding.ASCII);
            Version latest=fetch();
            return latest!=null && latest.CompareTo(installed)>0 ? latest : null;
        } catch(Exception) { return null; }
    }

    internal static UpdateCheck Start(string home,Version installed) {
        return Start(home,installed,Fetch);
    }

    internal static UpdateCheck Start(string home,Version installed,Func<Version> fetch) {
        var check=new UpdateCheck(home,installed);
        try {
            var worker=new Thread(delegate(){check.newer=CheckIfDue(home,installed,DateTime.UtcNow,fetch);});
            worker.IsBackground=true;
            worker.Name="Encore release notification";
            worker.Start();
        } catch(Exception) {}
        return check;
    }

    internal Version Available { get { return newer; } }

    internal static bool ShouldNotify(string home,Version installed,Version available) {
        try {
            if(!Enabled(home) || installed==null || available==null || available.CompareTo(installed)<=0)return false;
            string marker=Path.Combine(home,Notified);
            Version previous=File.Exists(marker)?StableTag(File.ReadAllText(marker).Trim()):null;
            if(previous!=null && previous.CompareTo(available)>=0)return false;
            File.WriteAllText(marker,available.ToString(3),Encoding.ASCII);
            return true;
        } catch(Exception) { return false; }
    }

    // Show after the game closes; never wait for the optional worker.
    internal void NotifyAfterGame() {
        try {
            Version available=newer;
            if(!ShouldNotify(home,installed,available))return;
            string[] text=Strings(home);
            if(MessageBox.Show(String.Format(CultureInfo.CurrentCulture,text[1],available.ToString(3)),text[0],
                   MessageBoxButtons.YesNo,MessageBoxIcon.Information,MessageBoxDefaultButton.Button2)==DialogResult.Yes)
                Process.Start(new ProcessStartInfo {FileName=ReleasesUrl,UseShellExecute=true});
        } catch(Exception) {}
    }

    internal static void ShowSettings(string home) {
        string[] text=Strings(home);
        bool on=Enabled(home);
        var answer=MessageBox.Show(text[2],text[0],MessageBoxButtons.YesNoCancel,
                    MessageBoxIcon.Question,on?MessageBoxDefaultButton.Button1:MessageBoxDefaultButton.Button2);
        if(answer==DialogResult.Yes)SetEnabled(home,true);
        if(answer==DialogResult.No)SetEnabled(home,false);
    }

    internal static string[] Strings(string home) {
        string lang="en";
        try {lang=File.ReadAllText(Path.Combine(home,"language.cfg")).Trim().ToLowerInvariant();}catch(Exception){}
        switch(lang) {
            case "fr": return new[]{"Mises \u00e0 jour d'Encore","La version {0} est disponible. Ouvrir les publications GitHub officielles ? Aucun fichier ne sera t\u00e9l\u00e9charg\u00e9 automatiquement.","V\u00e9rifier les mises \u00e0 jour automatiquement ? Oui : activer. Non : d\u00e9sactiver. Le jeu fonctionne hors ligne."};
            case "de": return new[]{"Encore-Updates","Version {0} ist verf\u00fcgbar. Offizielle GitHub-Ver\u00f6ffentlichungen \u00f6ffnen? Nichts wird automatisch heruntergeladen.","Automatisch nach Updates suchen? Ja: aktivieren. Nein: deaktivieren. Das Spiel funktioniert offline."};
            case "it": return new[]{"Aggiornamenti Encore","La versione {0} \u00e8 disponibile. Aprire le release ufficiali su GitHub? Nessun download automatico.","Controllare automaticamente gli aggiornamenti? S\u00ec: attiva. No: disattiva. Il gioco funziona offline."};
            case "es": return new[]{"Actualizaciones de Encore","La versi\u00f3n {0} est\u00e1 disponible. \u00bfAbrir las publicaciones oficiales de GitHub? No se descargar\u00e1 nada autom\u00e1ticamente.","\u00bfBuscar actualizaciones autom\u00e1ticamente? S\u00ed: activar. No: desactivar. El juego funciona sin conexi\u00f3n."};
            case "ja": return new[]{"Encore \u66f4\u65b0","{0} \u304c\u516c\u958b\u3055\u308c\u307e\u3057\u305f\u3002GitHub \u306e\u516c\u5f0f\u30ea\u30ea\u30fc\u30b9\u3092\u958b\u304d\u307e\u3059\u304b\uff1f\u81ea\u52d5\u30c0\u30a6\u30f3\u30ed\u30fc\u30c9\u306f\u3057\u307e\u305b\u3093\u3002","\u81ea\u52d5\u3067\u66f4\u65b0\u3092\u78ba\u8a8d\u3057\u307e\u3059\u304b\uff1f\u306f\u3044\uff1a\u6709\u52b9\u3002\u3044\u3044\u3048\uff1a\u7121\u52b9\u3002\u30aa\u30d5\u30e9\u30a4\u30f3\u3067\u3082\u904a\u3079\u307e\u3059\u3002"};
            case "pt-br": return new[]{"Atualiza\u00e7\u00f5es do Encore","A vers\u00e3o {0} est\u00e1 dispon\u00edvel. Abrir a p\u00e1gina oficial de releases do GitHub? Nada ser\u00e1 baixado automaticamente.","Verificar atualiza\u00e7\u00f5es automaticamente? Sim: ativar. N\u00e3o: desativar. O jogo funciona offline."};
            default: return new[]{"Encore updates","Version {0} is available. Open the official GitHub releases page? Nothing is downloaded automatically.","Automatically check for updates? Yes: enable. No: disable. The game works offline."};
        }
    }
}
