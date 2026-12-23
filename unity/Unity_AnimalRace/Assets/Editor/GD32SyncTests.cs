using System;
using System.IO;
using System.Reflection;
using UnityEditor;
using UnityEngine;

public static class GD32SyncTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception("GD32 V3.2: "+reason); }
    public static void RunBatch()
    {
        string file=Path.Combine(Application.dataPath,"AnimalRace/Tests/protocol-fixtures.txt");
        string[] frames=File.ReadAllLines(file);
        var client=new MachineSettingsClient();
        Check(client.Process(frames[0]),"C settings snapshot");
        Check(client.HasSettings && client.StorageReady && client.Values.Length==44,"44 settings");
        Check(client.Values[31]==0 && client.Values[6]==9500,"masked password and target RTP");
        Check(client.Process(frames[1]) && client.Account.Count==22,"20 physical/game fields plus two service totals");
        Check(client.Account["service_in"]==0 && client.Account["service_out"]==0,"Legacy frame service defaults");
        Check(client.Process(frames[1].Replace(",service_in=0,service_out=0","")+",service_in=300,service_out=100") && client.Account["service_in"]==300 && client.Account["service_out"]==100,"Independent service totals");
        var parser=new GameProtocolParser(); ProtocolMessage message; string error;
        Check(parser.TryParse(frames[2],out message,out error),"compact C state: "+error);
        Check(message is FullStateMessage,"compact F decoded as full state");
        Check(parser.TryParse("SHOW_RACE:seq=9,round=2,winner=4,partner=6,jackpot=1,duration_ms=15000,bets=0|0|0|10|0|10,odds=24|24|8|6|3|3",out message,out error) &&
            message is ShowRaceMessage && ((ShowRaceMessage)message).PartnerId==6 && ((ShowRaceMessage)message).IsJackpot,"paired race decoded");
        Check(parser.TryParse("SHOW_RESULT:seq=10,round=2,result=WIN,winner=4,partner=6,jackpot=1,odds=6,win_total=90,win_remaining=90,credit=0,duration_ms=3000",out message,out error) &&
            message is ShowResultMessage && ((ShowResultMessage)message).PartnerId==6 && ((ShowResultMessage)message).IsJackpot,"paired result decoded");
        var pairedPlan=new RacePresentationPlan(new RacePresentationRequest(4,0,5f,1234U,6));
        Check(Mathf.Abs(pairedPlan.Sample(4,5f).Foot.x-RaceCourseGeometry.GetFinishContactWorldX(4))<2f &&
              Mathf.Abs(pairedPlan.Sample(6,5f).Foot.x-RaceCourseGeometry.GetFinishContactWorldX(6))<2f,
              "both champions reach their finish lines");
        Check(!parser.TryParse("F:s=1,p=IDLE",out message,out error),"truncated F rejected");
        Check(!client.Process("A:v=1,d=1|2|3"),"truncated account rejected");
        Check(!client.Process(frames[0].Replace("schema=6","schema=2")),"schema rejected");
        Check(!client.Process(frames[0]+",rev=2"),"duplicate keys rejected");
        int[] original=(int[])client.Values.Clone();
        Check(!client.Process(frames[0].Replace("|255|255","|27|255")),"half-configured payout rejected");
        Check(client.Values[35]==original[35],"bad snapshot leaves authoritative values intact");
        string sent=null; uint completed=0;
        client.Send=value=>{sent=value; return true;};
        client.Result+=(id,status)=>{completed=id;};
        uint request=client.Apply(client.Values,client.Revision);
        Check(request!=0 && client.Busy && sent.StartsWith("SETTINGS_APPLY:"),"versioned write");
        Check(client.Process("CONTROL_RESULT:req="+(request+1)+",status=OK,rev=2") && client.Busy,"foreign acknowledgement ignored");
        Check(!client.Process("CONTROL_RESULT:req="+request+",status=OK"),"incomplete acknowledgement ignored");
        Check(client.Busy,"incomplete acknowledgement does not finish write");
        Check(client.Process("CONTROL_RESULT:req="+request+",status=OK,rev=2") && !client.Busy && completed==request,"matching acknowledgement");
        Check(client.Process(frames[0].Replace("rev=1","rev=2")) && client.Revision==2,"saved snapshot");
        Check(client.Process("L:v=1,storage=1,locked=0,interval=100000,cycle=2,total=144,"+
            "mode=2,coins=30,gain=12,rev=7,h=0|0|0|00000000|0|0") &&
            client.Lock.Mode==2 && client.Lock.ProfitCoins==30 && client.Lock.GainCoins==12 &&
            client.Lock.Total==144 && client.Lock.Revision==7,"independent lock configuration snapshot");
        uint lockConfig=client.Request("LOCK_CONFIG",",base_rev=7,mode=2,minutes=100000,coins=30");
        Check(lockConfig!=0 && sent.Contains("mode=2,minutes=100000,coins=30"),"lock configuration command");
        Check(client.Process("CONTROL_RESULT:req="+lockConfig+",status=OK,rev=2") && !client.Busy,
            "lock configuration acknowledgement");
        Type pageType=typeof(SettingsDisplay).GetNestedType("SettingsPage",BindingFlags.NonPublic);
        var adjustment=typeof(SettingsDisplay).GetMethod("HasAdjustment",BindingFlags.NonPublic|BindingFlags.Static);
        object systemPage=Enum.Parse(pageType,"SystemSettings");
        Check(!(bool)adjustment.Invoke(null,new[]{systemPage,(object)0}),"runtime display is read-only");
        string[] singleItems=(string[])typeof(SettingsDisplay).GetField("SingleItems",BindingFlags.NonPublic|BindingFlags.Static).GetValue(null);
        Check(singleItems.Length==10 && singleItems[5]=="出奖设置" && singleItems[6]=="硬件设置" && singleItems[7]=="清账" && singleItems[8]=="恢复出厂","maintenance entries are in single-machine menu");
        bool disconnected=false; client.Disconnected+=()=>{disconnected=true;}; client.Reset();
        Check(disconnected && !client.HasSettings && !client.HasAccount && !client.Busy,"disconnect invalidates device state");
        var buffer=new SerialLineBuffer();
        string packed=string.Join("\r\n",frames)+"\r\n";
        for(int i=0;i<packed.Length;i+=7) buffer.Append(packed.Substring(i,Math.Min(7,packed.Length-i)));
        int count=0; string line; while(buffer.TryReadLine(out line)) count++;
        Check(count==frames.Length && buffer.DroppedLineCount==0,"fragmented UART fixtures");
        TestModeSave(frames);
        TestHistoryMaintenance(frames);
        TestDisplay(frames);
        ProtocolStep2Tests.RunBatch();
        ProtocolStep4Tests.RunBatch();
        ProtocolV31Tests.RunBatch();
        RacePresentationTests.RunBatch();
        Debug.Log("GD32_V32_SYNC_TESTS_PASSED");
    }
    private static void TestHistoryMaintenance(string[] frames)
    {
        const string key="AnimalRace.WinnerHistory.v2";
        bool had=PlayerPrefs.HasKey(key); string saved=PlayerPrefs.GetString(key,"");
        const string legacyKey="AnimalRace.WinnerHistory.v1";
        bool hadLegacy=PlayerPrefs.HasKey(legacyKey); string savedLegacy=PlayerPrefs.GetString(legacyKey,"");
        var root=new GameObject("HistoryMaintenanceTest");
        var flags=BindingFlags.NonPublic|BindingFlags.Instance;
        try {
            var display=root.AddComponent<DisplayStateController>();
            var menu=root.AddComponent<SettingsDisplay>(); menu.DisplayController=display;
            typeof(SettingsDisplay).GetMethod("BindDevice",flags).Invoke(menu,null);
            Check(display.Machine.Process(frames[0]),"History reset settings");
            display.Machine.Send=line=>true;
            var record=typeof(DisplayStateController).GetMethod("RecordWinner",flags);
            record.Invoke(display,new object[]{73U,1});
            Func<int,uint> begin=action=>{
                display.Machine.Send=line=>true;
                typeof(SettingsDisplay).GetMethod("BeginMaintenance",flags).Invoke(menu,new object[]{action});
                typeof(SettingsDisplay).GetField("maintenanceYes",flags).SetValue(menu,true);
                typeof(SettingsDisplay).GetMethod("ConfirmMaintenance",flags).Invoke(menu,null);
                return (uint)typeof(SettingsDisplay).GetField("maintenanceRequest",flags).GetValue(menu);
            };
            uint failed=begin(1); Check(failed!=0,"Clear request queued");
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+(failed+1)+",status=OK,rev=1"),"Foreign reset response");
            Check(display.WinnerHistory[0]==1 && PlayerPrefs.HasKey(key),"Unconfirmed clear keeps history");
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+failed+",status=STORAGE_ERROR,rev=1"),"Failed clear response");
            Check(display.WinnerHistory[0]==1 && PlayerPrefs.HasKey(key),"Failed clear keeps persistent history");
            uint clear=begin(1);
            Check(clear!=0,"Repeated clear request queued");
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+clear+",status=OK,rev=1"),"Confirmed clear response");
            foreach(int id in display.WinnerHistory) Check(id==0,"Cleared history item");
            Check(!PlayerPrefs.HasKey(key),"Clear deletes persistent history");
            record.Invoke(display,new object[]{73U,2});
            Check(display.WinnerHistory[0]==2,"History accepts a reused round after clear");
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+clear+",status=OK,rev=1"),"Duplicate clear response");
            Check(display.WinnerHistory[0]==2,"Old duplicate response cannot clear new history");
            uint factory=begin(2);
            Check(factory!=0,"Factory request queued");
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+factory+",status=OK,rev=2"),"Factory reset response");
            foreach(int id in display.WinnerHistory) Check(id==0,"Factory clears history item");
            Check(!PlayerPrefs.HasKey(key),"Factory deletes persistent history");
            var reload=new GameObject("HistoryReloadTest");
            try { foreach(int id in reload.AddComponent<DisplayStateController>().WinnerHistory) Check(id==0,"Restart cannot restore cleared history"); }
            finally { UnityEngine.Object.DestroyImmediate(reload); }
        } finally {
            UnityEngine.Object.DestroyImmediate(root);
            if(had) PlayerPrefs.SetString(key,saved); else PlayerPrefs.DeleteKey(key);
            if(hadLegacy) PlayerPrefs.SetString(legacyKey,savedLegacy); else PlayerPrefs.DeleteKey(legacyKey);
            PlayerPrefs.Save();
        }
        Debug.Log("HISTORY_RESET_TESTS_PASSED: confirmed clear/factory, failure, foreign/duplicate ACK, reused round and restart");
    }
    private static void TestModeSave(string[] frames)
    {
        foreach(int from in new[]{0,1}) {
            var root=new GameObject("ModeSaveRegression");
            try {
                var display=root.AddComponent<DisplayStateController>();
                Check(display.Machine.Process(frames[0]),"Mode settings snapshot");
                display.Machine.Values[22]=from; display.Machine.Values[23]=2;
                int[] before=(int[])display.Machine.Values.Clone();
                Check(before[2]!=before[5],"Legacy independent payout ratio fixture");
                var menu=root.AddComponent<SettingsDisplay>(); menu.DisplayController=display;
                var flags=BindingFlags.NonPublic|BindingFlags.Instance;
                typeof(SettingsDisplay).GetMethod("LoadValues",flags).Invoke(menu,null);
                typeof(SettingsDisplay).GetField("machineMode",flags).SetValue(menu,1-from);
                string sent=null; display.Machine.Send=line=>{sent=line; return true;};
                var pageType=typeof(SettingsDisplay).GetNestedType("SettingsPage",BindingFlags.NonPublic);
                typeof(SettingsDisplay).GetMethod("SaveAndReturn",flags).Invoke(menu,new[]{Enum.Parse(pageType,"Root"),(object)0});
                Check(sent!=null && sent.StartsWith("SETTINGS_APPLY:"),"Mode switch submits settings");
                string[] values=sent.Substring(sent.IndexOf(",values=",StringComparison.Ordinal)+8).Split('|');
                Check(values.Length==MachineSettingsClient.Count,"Mode packet contains all settings");
                for(int i=0;i<values.Length;i++) Check(int.Parse(values[i])==(i==22?1-from:before[i]),"Mode-only save changed unrelated field "+i);
            } finally { UnityEngine.Object.DestroyImmediate(root); }
        }
        Debug.Log("MODE_SAVE_TESTS_PASSED: both directions preserve coin ratios, ports and all unrelated fields");
    }
    private static void TestDisplay(string[] frames)
    {
        var root=new GameObject("GD32SyncTest");
        try {
            var serial=root.AddComponent<AndroidSerialService>();
            var display=root.AddComponent<DisplayStateController>(); display.SerialService=serial;
            var menu=root.AddComponent<SettingsDisplay>(); menu.DisplayController=display;
            typeof(SettingsDisplay).GetMethod("BindDevice",BindingFlags.NonPublic|BindingFlags.Instance).Invoke(menu,null);
            Check(display.ProcessRawLine("hello") && display.ProcessRawLine(frames[2]),"handshake with compact F");
            Check(display.HandshakeComplete,"handshake complete");
            Check(display.ProcessRawLine(frames[0]) && display.ProcessRawLine(frames[1]),"management frames routed");
            Check(display.ProcessRawLine("D:v=1,p=0,d=1|10|20|2|30|40|3|50|60"),"first statistics page");
            Check(display.ProcessRawLine("D:v=1,p=1,d=4|70|80|5|90|100|6|110|120"),"second statistics page");
            Check(display.ProcessRawLine("D:v=1,p=2,d=500|2|300|1|40|50") &&
                display.Machine.HasStatistics && display.Machine.AnimalWins[5]==6 &&
                display.Machine.RewardStats[2]==300 && display.BonusPoints==0,
                "legacy pools are archived, not used as current bonus");
            string managementCommand=null;
            display.Machine.Send=value=>{managementCommand=value; return true;};
            typeof(SettingsDisplay).GetMethod("OpenDataView",BindingFlags.NonPublic|BindingFlags.Instance)
                .Invoke(menu,null);
            Check(menu.CurrentMenuName=="DataView" && managementCommand=="ACCOUNT_GET:mode="+display.Machine.Values[22],
                "data view requests MCU statistics");
            typeof(SettingsDisplay).GetMethod("NavigateBack",BindingFlags.NonPublic|BindingFlags.Instance)
                .Invoke(menu,null);
            Check(menu.CurrentMenuName=="Root","data view returns to root");
            menu.OpenSingleMachineMenu(); menu.OpenReportConfirmation();
            Check(menu.CurrentMenuName=="LockReport" && managementCommand=="LOCK_GET",
                "report menu opens the report page");
            Check(display.ProcessRawLine("L:v=1,storage=1,locked=0,interval=0,cycle=0,total=0,h=0|0|0|00000000|0|0") &&
                menu.CurrentMenuName=="LockReport","unlocked status keeps manual report page open");
            Check(display.ProcessRawLine(frames[1]+",m="+display.Machine.Values[22]),"requested active account arrives before report");
            typeof(SettingsDisplay).GetMethod("RequestReport",BindingFlags.NonPublic|BindingFlags.Instance)
                .Invoke(menu,new object[]{false});
            Check(menu.CurrentMenuName=="SystemPassword","report operation asks for password");
            typeof(SettingsDisplay).GetField("authRequest",BindingFlags.NonPublic|BindingFlags.Instance)
                .SetValue(menu,(uint)42);
            typeof(SettingsDisplay).GetMethod("DeviceResult",BindingFlags.NonPublic|BindingFlags.Instance)
                .Invoke(menu,new object[]{(uint)42,"OK"});
            string reportPending=(string)typeof(MachineSettingsClient)
                .GetField("pending",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(display.Machine);
            Check(reportPending!=null && reportPending.StartsWith("ACCOUNT_REPORT:req=") &&
                menu.CurrentMenuName!="SystemSettings","report authentication resumes report operation");
            uint reportId=(uint)typeof(MachineSettingsClient)
                .GetField("pendingId",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(display.Machine);
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+reportId+",status=OK,rev=2") &&
                menu.CurrentMenuName=="LockReport","completed report returns to report page");
            typeof(SettingsDisplay).GetMethod("BeginMaintenance",BindingFlags.NonPublic|BindingFlags.Instance)
                .Invoke(menu,new object[]{1});
            Check(menu.CurrentMenuName=="MaintenanceConfirm","account reset needs no password and opens second confirmation");
            typeof(SettingsDisplay).GetField("maintenanceYes",BindingFlags.NonPublic|BindingFlags.Instance).SetValue(menu,true);
            typeof(SettingsDisplay).GetMethod("ConfirmMaintenance",BindingFlags.NonPublic|BindingFlags.Instance).Invoke(menu,null);
            string resetPending=(string)typeof(MachineSettingsClient)
                .GetField("pending",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(display.Machine);
            Check(resetPending!=null && resetPending.StartsWith("ACCOUNT_RESET:req=") && resetPending.Contains("base_rev="),
                "account reset uses versioned device command");
            uint resetId=(uint)typeof(MachineSettingsClient)
                .GetField("pendingId",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(display.Machine);
            Check(display.ProcessRawLine("CONTROL_RESULT:req="+resetId+",status=OK,rev=2") &&
                menu.CurrentMenuName=="SingleMenu","completed account reset returns to single-machine menu");
            Check(display.ProcessRawLine(frames[4]),"C race frame");
            uint raceSequence=display.CurrentSequence;
            Check(display.ProcessRawLine("BALANCE_UPDATE:seq=1000,round=1,credit=500,win=0,delta=10,source=COIN"),"coin during race");
            Check(display.CurrentSequence==raceSequence && display.Balance==500,"coin must not restart race");
            Check(display.ProcessRawLine(frames[2]),"restore idle");
            Check(display.ProcessRawLine("SERVICE_STATE:open=1") && menu.ShouldRender,"device menu open");
            Check(display.ProcessRawLine("MENU_KEY:key=DOWN"),"hardware menu key");
            display.Machine.Reset(); Check(!menu.ShouldRender,"disconnect closes stale local menu");
        } finally { UnityEngine.Object.DestroyImmediate(root); }
    }
}
