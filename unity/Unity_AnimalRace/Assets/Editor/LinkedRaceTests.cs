using System;
using System.Reflection;
using UnityEngine;
public static class LinkedRaceTests
{
    static void Check(bool ok,string text){if(!ok)throw new Exception(text);}
    public static void Verify()
    {
        GameObject a=new GameObject("LinkTestA"),b=new GameObject("LinkTestB");
        try {
            var da=a.AddComponent<DisplayStateController>(); var db=b.AddComponent<DisplayStateController>();
            string n="N:v=1,mode=1,id=1,connected=1,conflict=0,phase=4,round=22,left=5000,seed=12345,members=3,duration=15000";
            var net=new NetworkRaceState();
            Check(net.Process(n.Replace("phase=4","phase=2")) && net.WarmingUp,"Locked stakes start opening run");
            float started=net.WarmupSince;
            Check(net.Process(n.Replace("phase=4","phase=3")) && net.WarmingUp && net.WarmupSince==started,"Saved result waits for all peers");
            Check(net.Process(n) && !net.WarmingUp,"ARM exits warmup");
            Check(net.Process(n.Replace("phase=4","phase=2").Replace("members=3","members=2")) && !net.WarmingUp,"Excluded station");
            var settingsClient=new MachineSettingsClient();
            string snapshot="SETTINGS_SNAPSHOT:schema=8,rev=10,storage=1,values=15000|3000|10|10|6000|100|9500|24|24|8|6|3|3|9|1|1|1500|5|4|1000|1000|30|0|1|9|0|0|0|0|0|0|0|400000|500|3|255|255|20|0|0|0|0|0|0";
            Check(settingsClient.Process(snapshot) && settingsClient.Values[33]==500,"Five point default");
            Check(!settingsClient.Process(snapshot.Replace("|500|3","|1100|3")),"Reject >10 point cap");
            Check(settingsClient.Process(snapshot.Replace("|500|3","|0|3")),"Disable dynamic adjustment");
            string sent=null;
            settingsClient.Send=line=>{ sent=line; return true; };
            Check(settingsClient.Apply(settingsClient.Values,10)!=0 && sent.Contains("schema=8,"),"V8 apply");
            Debug.Log("LINKED_WARMUP_AND_ADJUSTMENT_TESTS_PASSED");
            Check(da.ProcessRawLine(n) && db.ProcessRawLine(n.Replace("id=1","id=2")),"Network frame routing");
            Check(da.Network.Participating && db.Network.Participating && da.Network.Connected,"Node readiness");
            Check(!da.ProcessRawLine(n+",phase=1"),"Duplicate keys rejected");
            var aa=a.AddComponent<AnimalRaceAnimationController>(); var ab=b.AddComponent<AnimalRaceAnimationController>();
            aa.DisplayController=da; ab.DisplayController=db;
            aa.BeginRace(100,7,1,15000,2); ab.BeginRace(900,300,1,15000,2);
            aa.Evaluate(.4f); ab.Evaluate(.4f);
            for(int i=1;i<=6;i++) Check(Mathf.Abs(aa.GetWorldX(i)-ab.GetWorldX(i))<.001f,"Same shared race despite local sequence");
            Check(aa.ActiveCourseScene==ab.ActiveCourseScene,"Same scene");
            var field=typeof(AnimalRaceAnimationController).GetField("raceStartedAt",BindingFlags.NonPublic|BindingFlags.Instance);
            Check(Mathf.Abs((float)field.GetValue(aa)-da.Network.ScheduledAt-JackpotPresentation.IntroSeconds)<.001f,"Scheduled start");
            Check(da.ProcessRawLine(n+",paused=1") && da.GameplayPaused,"Global pause flag");
            float progress=aa.Progress01;
            typeof(AnimalRaceAnimationController).GetMethod("Update",BindingFlags.NonPublic|BindingFlags.Instance).Invoke(aa,null);
            Check(aa.Progress01==progress,"Paused animation cannot advance");
            Check(da.ProcessRawLine(n+",paused=0") && !da.GameplayPaused,"Global resume flag");
            var clock=new LinkedPresentationClock();
            Check(clock.Sample(10,false)==10 && clock.Sample(12,true)==12 && clock.Sample(42,true)==12 &&
                  clock.Sample(45,false)==12 && clock.Sample(46,false)==13,"Pause clock excludes held time");
            string settings=System.IO.File.ReadAllLines(System.IO.Path.Combine(Application.dataPath,"AnimalRace/Tests/protocol-fixtures.txt"))[0];
            Check(da.Machine.Process(settings),"Follower settings fixture");
            da.Machine.Values[22]=1; da.Machine.Values[23]=2;
            var menu=a.AddComponent<SettingsDisplay>(); menu.DisplayController=da;
            var flags=BindingFlags.NonPublic|BindingFlags.Instance;
            typeof(SettingsDisplay).GetMethod("LoadValues",flags).Invoke(menu,null);
            menu.OpenBranchParameterAdjustment();
            var row=typeof(SettingsDisplay).GetField("selectedRow",flags);
            var adjust=typeof(SettingsDisplay).GetMethod("SelectAdjustmentDirection",flags);
            row.SetValue(menu,1); adjust.Invoke(menu,new object[]{1});
            Check((int)typeof(SettingsDisplay).GetField("branchVolume",flags).GetValue(menu)==9,"Follower volume read-only");
            row.SetValue(menu,0); adjust.Invoke(menu,new object[]{1});
            Check((int)typeof(SettingsDisplay).GetField("branchNumber",flags).GetValue(menu)==3,"Follower ID editable");
            typeof(SettingsDisplay).GetMethod("RestoreBranchDefaults",flags).Invoke(menu,null);
            Check((int)typeof(SettingsDisplay).GetField("branchNumber",flags).GetValue(menu)==3,"Follower cannot restore host fields");
            typeof(SettingsDisplay).GetMethod("AdjustLinkTimes",flags).Invoke(menu,new object[]{1});
            Check(((int[])typeof(SettingsDisplay).GetField("draft",flags).GetValue(menu))[37]==20,"Follower countdown read-only");
            Check(da.ProcessRawLine(n.Replace("connected=1","connected=0")) && !da.Network.Connected,"Disconnected status");
            Check(da.ProcessRawLine(n.Replace("mode=1","mode=0")) && !da.Network.Mode,"Single mode status");
        } finally { UnityEngine.Object.DestroyImmediate(a); UnityEngine.Object.DestroyImmediate(b); }
        Debug.Log("LINKED_RACE_TESTS_PASSED");
    }
}
