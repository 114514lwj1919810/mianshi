using System;
using System.Reflection;
using UnityEngine;

public static class Models1205Tests
{
    private static void Check(bool value,string message) { if(!value) throw new Exception(message); }
    public static void Run()
    {
        var client=new MachineSettingsClient();
        Check(ElevenOutcomeTable.ComboPpm(20)==5000 && ElevenOutcomeTable.ComboPpm(21)==9000 &&
              ElevenOutcomeTable.ComboPpm(63)==177000 && ElevenOutcomeTable.ComboPpm(64)==180000,"V7 curve boundaries");
        for(int g=1;g<=3;g++) {
            for(int i=0;i<24;i++) {
                if(g==1 && i==11) continue;
                string line="Z:v=1,g="+g+",r=100,i="+i+",s=3,d="+(i<8?"100|95|5|1|1":"1|30|45|1|70|45|0|0|0");
                Check(MachineSettingsClient.IsFrame(line) && client.Process(line),"Network report");
                if(i==6) Check(client.Process(line),"Duplicate frame");
            }
            if(g==1) Check(client.Network==null,"Incomplete snapshot discarded");
            else Check(client.Network[7].Bet==100 && client.Network[7].Awards[4]==45 && client.Network[7].Bonus==5,"No double count");
        }
        client.Reset();
        Check(client.Network==null,"Clear network on reconnect");
        for(int id=100;id<130;id++) {
            Check(client.Process(OddsSimulatorTables.Frame(id)),"V7 table "+id+": "+client.Error);
            var table=client.Tables[id]; decimal total=0;
            for(int animal=0;animal<6;animal++) total+=table.SingleReturn(animal);
            Check(table.Version==7 && Math.Abs(1m/(5m*table.OutcomeProbability(6))-36.499m)<0.001m,"Mean combo interval "+id);
            Check(Math.Abs(total/6m-OddsProfiles.Rates[(id-100)/6]/10000m)<0.00005m,"Long-run equal-stake RTP "+id);
        }
        const string key="AnimalRace.WinnerHistory.v2",oldKey="AnimalRace.WinnerHistory.v1";
        bool had=PlayerPrefs.HasKey(key),hadOld=PlayerPrefs.HasKey(oldKey);
        string saved=PlayerPrefs.GetString(key),oldSaved=PlayerPrefs.GetString(oldKey);
        var root=new GameObject("Models1205Tests");
        try {
            PlayerPrefs.DeleteKey(key);
            PlayerPrefs.SetString(oldKey,"50,0,0,0,0,0,0,0,0,2,1");
            var state=root.AddComponent<DisplayStateController>();
            var load=typeof(DisplayStateController).GetMethod("LoadWinnerHistory",BindingFlags.NonPublic|BindingFlags.Instance);
            load.Invoke(state,null);
            Check(state.WinnerHistory[0]==1 && state.WinnerHistory[1]==2,"Migrate newest winner to slot 1");
            var record=typeof(DisplayStateController).GetMethod("RecordWinner",BindingFlags.NonPublic|BindingFlags.Instance);
            record.Invoke(state,new object[]{51U,3});
            Check(state.WinnerHistory[0]==3 && state.WinnerHistory[1]==1 && state.WinnerHistory[2]==2,"Newest-first row order");
            record.Invoke(state,new object[]{51U,4});
            Check(state.WinnerHistory[0]==3,"Duplicate round ignored");
            for(uint round=52;round<64;round++) record.Invoke(state,new object[]{round,(int)(round%6)+1});
            int[] history=state.WinnerHistory;
            Check(history[0]==4 && history[9]==1,"Ten-slot rollover preserves newest-first order");
            var reload=new GameObject("HistoryV2Reload");
            try { var restored=reload.AddComponent<DisplayStateController>(); load.Invoke(restored,null); Check(restored.WinnerHistory[0]==4,"History survives restart"); }
            finally { UnityEngine.Object.DestroyImmediate(reload); }
        } finally {
            UnityEngine.Object.DestroyImmediate(root);
            if(had) PlayerPrefs.SetString(key,saved); else PlayerPrefs.DeleteKey(key);
            if(hadOld) PlayerPrefs.SetString(oldKey,oldSaved); else PlayerPrefs.DeleteKey(oldKey);
            PlayerPrefs.Save();
        }
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        Check(ui!=null,"Race UI");
        var animation=ui.AnimationController; var display=ui.DisplayController;
        var locked=typeof(AnimalRaceAnimationController).GetField("finishSceneLocked",BindingFlags.NonPublic|BindingFlags.Instance);
        var align=typeof(AnimalRaceUI).GetMethod("AlignWinnerNose",BindingFlags.NonPublic|BindingFlags.Instance);
        bool oldLock=(bool)locked.GetValue(animation);
        try {
            locked.SetValue(animation,true);
            for(int animal=1;animal<=6;animal++) {
                Check(display.ProcessRawLine("hello"),"Handshake");
                Check(display.ProcessRawLine("F:s="+(800+animal)+",p=WIN_WAIT_START,r="+(800+animal)+",c=100,t=10,i=1,b=0|0|0|0|0|0,o=24|24|8|6|3|3,w="+animal+",p2=0,j=0,wt=10,wr=10,l=0,rs=90,es=91,cs=0,ca=0,pp=0,f=0,pt=0,pd=0,rt=1,et=1,ct=0"),"Finish winner snapshot");
                locked.SetValue(animation,true);
                for(int flat=0;flat<2;flat++) {
                    Rect reference=(Rect)align.Invoke(ui,new object[]{new Rect(0,0,100,100),animal,0,flat==1});
                    for(int frame=1;frame<4;frame++) {
                        Rect actual=(Rect)align.Invoke(ui,new object[]{new Rect(0,0,100,100),animal,frame,flat==1});
                        Check(actual.x==reference.x,"No frame-dependent finish translation");
                    }
                }
            }
        } finally { locked.SetValue(animation,oldLock); }
        Debug.Log("MODELS_1205_TESTS_PASSED 30 equal-stake tables and network ledger snapshots, newest-first migration/rollover/restart, six stable finish anchors");
    }
}
