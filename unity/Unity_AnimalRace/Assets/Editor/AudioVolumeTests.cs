using System;
using System.Reflection;
using UnityEngine;

public static class AudioVolumeTests
{
    static void Check(bool ok,string why) { if(!ok) throw new Exception("Audio volumes: "+why); }
    static object Get(SettingsDisplay ui,string name) { return typeof(SettingsDisplay).GetField(name,BindingFlags.Instance|BindingFlags.NonPublic).GetValue(ui); }
    static void Set(SettingsDisplay ui,string name,object value) { typeof(SettingsDisplay).GetField(name,BindingFlags.Instance|BindingFlags.NonPublic).SetValue(ui,value); }
    static void Call(SettingsDisplay ui,string name,params object[] args) { typeof(SettingsDisplay).GetMethod(name,BindingFlags.Instance|BindingFlags.NonPublic).Invoke(ui,args); }
    public static void Run()
    {
        var client=new MachineSettingsClient();
        Check(!client.HasAudio && client.ApplyAudio(new[]{100,30,70,70},1)==0,"No invented device defaults");
        Check(client.Process("V:v=1,rev=1,storage=1,m=100,b=30,n=70,e=70"),"V1 snapshot");
        Check(!client.Process("V:v=1,rev=2,storage=1,m=101,b=30,n=70,e=70") && client.AudioRevision==1,"Invalid snapshot is atomic");
        Check(!client.Process("V:v=2,rev=2,storage=1,m=50,b=30,n=70,e=70"),"Unsupported version");
        string sent=""; client.Send=line=>{sent=line;return true;};
        uint request=client.ApplyAudio(new[]{50,20,80,60},1);
        Check(request!=0 && sent.Contains(",v=1,base=1,m=50,b=20,n=80,e=60"),"Compact versioned save");
        bool accepted=false; client.Result+=(id,status)=>{accepted=id==request && status=="OK";};
        Check(client.Process("CONTROL_RESULT:req="+(request+1)+",status=OK,rev=1") && !accepted && client.Busy,"Foreign ACK rejected");
        Check(client.Process("CONTROL_RESULT:req="+request+",status=OK,rev=1") && accepted && !client.Busy,"Matching ACK");
        var go=new GameObject("AudioVolumeSettingsTest");
        try {
            var display=go.AddComponent<DisplayStateController>(); var ui=go.AddComponent<SettingsDisplay>();
            ui.DisplayController=display; Call(ui,"BindDevice");
            var device=display.Machine; device.Send=line=>{sent=line;return true;};
            int[] settings={15000,3000,10,10,6000,100,9500,24,24,8,6,3,3,9,1,1,1500,5,4,1000,1000,1,1,1,9,0,0,0,0,0,0,0,10000,800,12,13,0,20,0,0,0,0,0,0};
            Check(device.Process("SETTINGS_SNAPSHOT:schema=6,rev=1,storage=1,values="+string.Join("|",Array.ConvertAll(settings,x=>x.ToString()))),"Host settings");
            Check(device.Process("V:v=1,rev=1,storage=1,m=100,b=30,n=70,e=70"),"Host audio");
            ui.OpenParameterAdjustmentTwo(); Call(ui,"ConfirmSelection");
            Check(ui.CurrentMenuName=="Audio","Existing volume row opens new page");
            Set(ui,"selectedRow",1); Call(ui,"SelectAdjustmentDirection",1);
            Check(((int[])Get(ui,"audioDraft"))[1]==35 && device.AudioVolumes[1]==30,"Draft does not change live audio");
            Set(ui,"selectedRow",5); Call(ui,"ConfirmSelection");
            uint save=(uint)Get(ui,"audioSaveRequest"); Check(save!=0 && ui.CurrentMenuName=="Audio","Save waits for MCU");
            device.Process("CONTROL_RESULT:req="+save+",status=OK,rev=1");
            Check(ui.CurrentMenuName=="Audio","ACK alone is not a matching settings snapshot");
            device.Process("V:v=1,rev=2,storage=1,m=100,b=35,n=70,e=70");
            Check(ui.CurrentMenuName=="SingleParameters2","Confirmed save returns");
            settings[23]=2;
            Check(device.Process("SETTINGS_SNAPSHOT:schema=6,rev=2,storage=1,values="+string.Join("|",Array.ConvertAll(settings,x=>x.ToString()))),"Follower settings");
            Call(ui,"ConfirmSelection"); Set(ui,"selectedRow",1); Call(ui,"SelectAdjustmentDirection",1);
            Check(((int[])Get(ui,"audioDraft"))[1]==35,"Follower cannot change volumes");
            device.Process("V:v=1,rev=3,storage=1,m=80,b=25,n=65,e=60");
            Check(((int[])Get(ui,"audioDraft"))[0]==80 && ((int[])Get(ui,"audioDraft"))[1]==25,"Follower refreshes host values");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("AUDIO_VOLUME_TESTS_PASSED bounds, version, matching ACK/snapshot, draft/save and follower read-only sync");
    }
}
