#if ENCORE_UPDATE_TEST
using System;
using System.IO;
using System.Net;
using System.Diagnostics;
using System.Threading;

internal static class UpdateCheckTests {
    private static int total;
    private static void Assert(bool value,string name) {
        if(!value) throw new Exception("FAIL "+name);
        ++total;Console.WriteLine("PASS "+name);
    }
    private static string NewDir(string root,string name) {
        string dir=Path.Combine(root,name+"-"+Guid.NewGuid().ToString("N"));Directory.CreateDirectory(dir);return dir;
    }
    private static string StableJson(string tag) {
        return "{\"tag_name\":\""+tag+"\",\"draft\":false,\"prerelease\":false,\"html_url\":\"https://invalid.example/ignored\"}";
    }
    internal static int Run(string home) {
        try {
            Version local=new Version(1,1,0), fresh=new Version(1,2,0), old=new Version(1,0,1);
            DateTime now=new DateTime(2026,12,30,12,0,0,DateTimeKind.Utc);
            Assert(UpdateCheck.ReadRelease(StableJson("v1.2.0"))==fresh,"valid stable version; external URL ignored");
            Assert(UpdateCheck.ReadRelease(StableJson("1.10.0"))==new Version(1,10,0),"numerical semver");
            foreach(var bad in new[]{"v1.2.0-beta.1","v1.2.0+meta","v01.2.0","v1.2","v1.2.0.0","v1.2.0\n","https://example.invalid",""})
                Assert(UpdateCheck.StableTag(bad)==null,"invalid tag "+bad);
            Assert(UpdateCheck.ReadRelease("{\"tag_name\":\"v2.0.0\",\"draft\":true,\"prerelease\":false}")==null,"draft ignored");
            Assert(UpdateCheck.ReadRelease("{\"tag_name\":\"v2.0.0\",\"draft\":false,\"prerelease\":true}")==null,"prerelease ignored");
            Assert(UpdateCheck.ReadRelease("{\"tag_name\":\"v2.0.0\"}")==null,"missing release flags rejected");
            Assert(UpdateCheck.ReadRelease("{\"tag_name\":\"v2.0.0\",\"draft\":0,\"prerelease\":false}")==null,"invalid flag types");
            Assert(UpdateCheck.ReadRelease("not JSON")==null && UpdateCheck.ReadRelease(new string('x',131073))==null,"invalid/oversized response");
            string root=NewDir(home,"release-tests");
            var same=NewDir(root,"same");
            Assert(UpdateCheck.CheckIfDue(same,local,now,()=>local)==null,"equal release ignored");
            Assert(UpdateCheck.CheckIfDue(NewDir(root,"old"),local,now,()=>old)==null,"old release ignored");
            var newer=NewDir(root,"new");
            int calls=0;
            Func<Version> latest=delegate(){calls++;return fresh;};
            Assert(UpdateCheck.CheckIfDue(newer,local,now,latest)==fresh && calls==1,"newer stable release detected");
            Assert(UpdateCheck.CheckIfDue(newer,local,now.AddHours(23),latest)==null && calls==1,"24-hour rate limiter");
            Assert(UpdateCheck.CheckIfDue(newer,local,now.AddHours(24),latest)==fresh && calls==2,"next day rechecks");
            var offline=NewDir(root,"offline");
            Assert(UpdateCheck.CheckIfDue(offline,local,now,()=>{throw new WebException("simulated offline");})==null,"offline silent");
            Assert(UpdateCheck.CheckIfDue(offline,local,now.AddHours(1),latest)==null && calls==2,"offline backoff");
            var invalid=NewDir(root,"invalid");
            Assert(UpdateCheck.CheckIfDue(invalid,local,now,()=>UpdateCheck.ReadRelease(StableJson("v1.2.0-beta")))==null,"invalid release silent");
            var off=NewDir(root,"off");
            Assert(UpdateCheck.Enabled(off),"default enabled");
            UpdateCheck.SetEnabled(off,false);
            Assert(!UpdateCheck.Enabled(off) && UpdateCheck.CheckIfDue(off,local,now,latest)==null && calls==2 && !File.Exists(Path.Combine(off,"update-check.utc")),"opt-out no fetch or timestamp");
            Assert(!UpdateCheck.ShouldNotify(off,local,fresh),"opt-out suppresses previously detected version");
            UpdateCheck.SetEnabled(off,true);
            Assert(UpdateCheck.CheckIfDue(off,local,now,latest)==fresh && calls==3,"opt-in restores check");
            Assert(UpdateCheck.ShouldNotify(newer,local,fresh),"notify new version");
            Assert(!UpdateCheck.ShouldNotify(newer,local,fresh),"same version notification suppressed");
            Assert(UpdateCheck.ShouldNotify(newer,local,new Version(1,3,0)),"next higher version notification");
            Assert(!UpdateCheck.ShouldNotify(newer,local,new Version(1,2,0)),"older notification suppressed");
            using(var entered=new ManualResetEvent(false))
            using(var release=new ManualResetEvent(false)) {
                var timer=Stopwatch.StartNew();
                var session=UpdateCheck.Start(NewDir(root,"async"),local,delegate(){
                    entered.Set();release.WaitOne(3000);return fresh;
                });
                Assert(timer.ElapsedMilliseconds<1000,"background worker does not block launcher");
                Assert(entered.WaitOne(3000) && session.Available==null,"pending network does not block caller");
                release.Set();
                Assert(SpinWait.SpinUntil(()=>session.Available!=null,3000) && session.Available==fresh,"background result reaches launcher");
            }
            string last=null;
            foreach(string lang in new[]{"en","fr","de","it","es","ja","pt-BR"}) {
                File.WriteAllText(Path.Combine(root,"language.cfg"),lang);
                var text=UpdateCheck.Strings(root);
                Assert(text.Length==3 && text[0]!=last && String.Format(text[1],"1.2.0").Contains("1.2.0"),"localized notice "+lang);
                last=text[0];
            }
            Console.WriteLine("PASS "+total+" isolated tests");
            return 0;
        } catch(Exception e) {Console.Error.WriteLine(e);return 1;}
    }
}
#endif
