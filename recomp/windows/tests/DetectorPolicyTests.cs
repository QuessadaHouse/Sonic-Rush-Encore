// Offline policy/apply test. Usage: DetectorPolicyTests.exe <fresh private folder>
using System;
using System.IO;
internal static class DetectorTests {
 static void Require(bool b,string what){if(!b)throw new Exception("Detector policy failed: "+what);}
 static PerformanceDetector.Sample S(double speed,double p95,double p99,double over,double late,string renderer,double pictures=60){return new PerformanceDetector.Sample{Speed=speed,ActiveP95=p95,ActiveP99=p99,OverRatio=over,LateRatio=late,FrameRate=60*speed/100,Pictures=pictures,Renderer=renderer};}
 static PerformanceDetector.Candidate C(string r,int s,bool l,params PerformanceDetector.Sample[] t){var c=new PerformanceDetector.Candidate(r,s,l);c.Tests.AddRange(t);return c;}
 static bool Throws(Action a){try{a();return false;}catch(IOException){return true;}}
 static int Main(string[] args){
  var ok=S(100,13.9,14.5,.002,0,"hardware");
  Require(!PerformanceDetector.Stable(C("hardware",2,false,ok,ok)),"needs every scene");
  Require(PerformanceDetector.Stable(C("hardware",2,false,ok,ok,ok)),"good case");
  foreach(var bad in new[]{S(100,17.2,17.9,.0767,0,"hardware"),S(100,14,18,.004,0,"hardware"),S(100,11,13,0,.03,"hardware"),S(98,13,14,0,0,"hardware"),S(100,13,14,0,0,"software")})
   Require(!PerformanceDetector.Stable(C("hardware",3,false,ok,ok,bad)),"one bad scene rejects");
  var low=S(100,17,20,.1,.02,"software",44);
  Require(PerformanceDetector.KeepsSpeed(C("software",1,true,low,low,low)),"low spec may drop pictures");
  Require(!PerformanceDetector.KeepsSpeed(C("software",1,true,low,low,S(95,17,20,.1,.02,"software",50))),"low spec never slows the game");
  Require(!PerformanceDetector.KeepsSpeed(C("software",1,true,low,low,S(100,17,20,.1,.02,"software",15))),"too few pictures");
  Require(args.Length==1&&!Directory.Exists(args[0]),"fresh folder");Directory.CreateDirectory(args[0]);var h=args[0];
  Func<string,string> text=n=>File.ReadAllText(Path.Combine(h,n));
  File.WriteAllText(Path.Combine(h,"rush.sav"),"keep");File.WriteAllText(Path.Combine(h,"renderer3d.cfg"),"software\n");
  Require(Throws(()=>PerformanceDetector.Apply(h,C("hardware",4,false,ok,ok))),"refuses unproven");
  Require(Throws(()=>PerformanceDetector.Apply(h,C("hardware",2,true,ok,ok,ok))),"low spec only at 1x");
  Require(text("renderer3d.cfg")=="software\n"&&!File.Exists(Path.Combine(h,"resolution3d.cfg")),"refusal changes nothing");
  PerformanceDetector.Apply(h,C("hardware",2,false,ok,ok,ok));
  Require(text("rush.sav")=="keep"&&text("renderer3d.cfg")=="hardware\n"&&text("resolution3d.cfg")=="2x\n"&&text("low-spec.cfg")=="off\n","apply");
  PerformanceDetector.Apply(h,C("software",1,true,low,low,low));
  Require(text("rush.sav")=="keep"&&text("renderer3d.cfg")=="software\n"&&text("resolution3d.cfg")=="1x\n"&&text("low-spec.cfg")=="on\n","apply again");
  Require(Directory.GetFiles(h,".encore-perf-*").Length==0,"no leftovers");
  // A destination that cannot be replaced must roll everything back.
  File.Delete(Path.Combine(h,"low-spec.cfg"));Directory.CreateDirectory(Path.Combine(h,"low-spec.cfg"));
  Require(Throws(()=>PerformanceDetector.Apply(h,C("hardware",2,false,ok,ok,ok)))&&text("renderer3d.cfg")=="software\n"&&text("resolution3d.cfg")=="1x\n","rollback");
  Require(Directory.GetFiles(h,".encore-perf-*").Length==0,"no leftovers after rollback");
  Console.WriteLine("PASS detector policy, apply, repeat, refusal and rollback");return 0;
 }
}
