using System;
using UnityEngine;

public static class BonusPreviewTests
{
    static void Check(bool condition,string message) { if(!condition) throw new Exception(message); }
    public static void Run()
    {
        int ones=0;
        var seen=new bool[4,10];
        for(int tick=0;tick<10000;tick++) {
            string value=BonusPreview.Digits(216U,tick);
            Check(value.Length==6 && value[0]=='0',"Fixed leading zero");
            Check(value[1]=='0' || value[1]=='1',"Second digit only zero or one");
            if(value[1]=='1') ones++;
            for(int i=2;i<6;i++) seen[i-2,value[i]-'0']=true;
            Check(value==BonusPreview.Digits(216U,tick),"Independent screens produce identical digits");
        }
        Check(ones>1500 && ones<2500,"Second digit occasionally becomes one");
        for(int i=0;i<4;i++) for(int d=0;d<10;d++) Check(seen[i,d],"All suffix digits vary");
        for(int second=0;second<120;second++) {
            Check(BonusPreview.Tick(216U,second*1000)==second*2,"Whole second tick");
            Check(BonusPreview.Tick(216U,second*1000+999)==second*2+1,"Two changes per second");
        }
        var a=new GameObject("BonusMasterTest"); var b=new GameObject("BonusFollowerTest");
        try {
            var host=a.AddComponent<DisplayStateController>(); var peer=b.AddComponent<DisplayStateController>();
            string betting="SHOW_BETTING:seq=1,round=216,credit=100,total_bet=0,selected=1,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3,pending_payout=0,fault=0";
            Check(host.ProcessRawLine(betting) && peer.ProcessRawLine(betting),"Both screens at starting line");
            string frame="N:v=1,mode=1,id={0},connected=1,conflict=0,phase=1,round=216,left=8720,seed=0,members=3,duration=15000,paused={1},bd=0";
            Check(host.ProcessRawLine(string.Format(frame,1,0)),"Host clock");
            Check(peer.ProcessRawLine(string.Format(frame,2,0)),"Follower clock");
            Check(host.VisualBonusDigits==peer.VisualBonusDigits,"Same roll independent of machine ID/local seed");
            Check(host.VisualBonusDigits==BonusPreview.Sample(216U,8720),"Uses shared clock, not locked value");
            var net=host.Network;
            Check(host.ProcessRawLine(string.Format(frame,1,1)),"Pause");
            Check(net.BonusPreviewMilliseconds(Time.unscaledTime+30f)==8720,"Paused preview clock freezes");
            Check(host.ProcessRawLine(string.Format(frame,1,0)),"Resume");
            Check(net.BonusPreviewMilliseconds(Time.unscaledTime+1f)<=7721,"Running preview clock advances");
            Check(net.BonusPreviewMilliseconds(Time.unscaledTime+99f)==0,"Countdown does not underflow");
            Check(BonusPreview.Sample(216U,-50)==BonusPreview.Sample(216U,0),"Late clock clamps");
        } finally { UnityEngine.Object.DestroyImmediate(a); UnityEngine.Object.DestroyImmediate(b); }
        Debug.Log("BONUS_PREVIEW_TESTS_PASSED shared countdown, fixed prefix, occasional one, random suffix, pause/resume");
    }
}
