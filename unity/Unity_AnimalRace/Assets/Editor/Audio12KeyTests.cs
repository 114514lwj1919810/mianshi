using System;
using UnityEngine;
public static class Audio12KeyTests {
    private static void Check(bool ok,string why) { if(!ok) throw new Exception(why); }
    public static void Run() {
        var parser=new GameProtocolParser(); ProtocolMessage message; string error;
        string betting="SHOW_BETTING:seq=1,round=1,credit=1000,total_bet=0,selected=1,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3";
        foreach(int step in new[]{10,50,100,500}) {
            Check(parser.TryParse(betting+",bs="+step,out message,out error),error);
            Check(((SequencedProtocolMessage)message).BetStepPoints==step,"Step value");
        }
        Check(!parser.TryParse(betting+",bs=13",out message,out error),"Reject unsupported step");
        string journal=",ov=1,oi=6,wm=3,pi=95,pv=2,sp=3,aw=580,bv=1,bp=100,ba=1,il=12000,av=1,bs=500";
        GameObject go=new GameObject("Audio12KeyTest");
        try {
            var state=go.AddComponent<DisplayStateController>();
            Check(state.ProcessRawLine("SHOW_RACE:seq=17,round=1,winner=1,partner=2,jackpot=1,duration_ms=15000,bets=10|10|0|0|0|0,odds=24|24|8|6|3|3"+journal),"Race journal");
            Check(state.AudioTimelineEnabled && state.BetStepPoints==500,"Audio capability and denomination");
            Check(!state.ProcessRawLine("AUDIO_STATE:seq=16,round=1,normal=480,stage=1"),"Reject old race");
            Check(state.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=1"),"Ordinary into WIN");
            Check(state.AudioStage==1,"Stage1");
            Check(state.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=2"),"Bonus starts");
            Check(state.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=1") && state.AudioStage==2,"No stage rollback");
            Check(state.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=3"),"Bonus acknowledged");
            Check(state.AudioPresentationDone,"Presentation done");
            string full="F:s=100,p=WIN_WAIT_START,r=1,c=1000,t=20,i=1,b=10|10|0|0|0|0,o=24|24|8|6|3|3,w=1,p2=2,j=1,wt=580,wr=580,l=0,rs=17,es=18,cs=0,ca=0,pp=0,f=0,pt=0,pd=0,rt=0,et=0,ct=0";
            Check(state.ProcessRawLine("UI:RECOVERY=0") && state.ProcessRawLine(full),"Normal collection snapshot");
            Check(!state.RecoveredWin,"Normal snapshot must not enable recovery cards");
            Check(state.ProcessRawLine("UI:RECOVERY=1") && state.ProcessRawLine(full.Replace("s=100,","s=101,")),"Boot recovery snapshot");
            Check(state.RecoveredWin,"Only MCU boot recovery enables blue winner cards");
            Check(state.ProcessRawLine("WIN_TRANSFER_DONE:seq=102,round=1,win=0,credit=1580,fast=1"),"Recovered collect complete");
            Check(!state.RecoveredWin,"Recovery blue cards clear when collection completes");
            Check(state.ProcessRawLine("UI:RECOVERY=1"),"Recovery marker fixture");
            Check(state.ProcessRawLine("SHOW_BETTING:seq=103,round=1,credit=1580,total_bet=0,selected=1,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3,bs=10"),"Next round fixture");
            state.CompleteWinTransferPresentation(1);
            Check(!state.RecoveredWin,"Next betting screen must clear stale recovery marker");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("AUDIO_12KEY_TESTS_PASSED steps 10/50/100/500, audio stages, stale packet and duplicate rejection");
    }
}

