using System;
using UnityEngine;

public static class PayoutPresentationTests
{
    static void Check(bool ok,string reason) { if(!ok) throw new Exception("Payout presentation: "+reason); }
    public static void Run()
    {
        var go=new GameObject("PayoutPulseRecovery");
        try {
            var state=go.AddComponent<DisplayStateController>();
            Check(state.ProcessRawLine(Snapshot(1,70,7,0,0)),"Start snapshot");
            Check(state.Balance==70 && state.CurrentPage==DisplayPage.Payout,"Pressing IN1 retains full credit");
            Check(state.ProcessRawLine("SHOW_FAULT:seq=2,code=2,detail=PAYOUT_CHECK,recoverable=1"),"5s timeout");
            Check(state.CurrentPage==DisplayPage.Fault && state.Balance==70,"Timeout does not lose funds");
            const string pulse="SHOW_PAYOUT_PROGRESS:seq=3,target=7,done=1,remainder=0,credit=60";
            Check(state.ProcessRawLine(pulse),"First pulse");
            Check(state.FaultCode==0 && state.CurrentPage==DisplayPage.Payout && state.Balance==60,"One actual coin clears fault and deducts ten");
            Check(state.ProcessRawLine(pulse) && state.Balance==60,"Duplicate cannot deduct again");
            Check(state.ProcessRawLine("SHOW_FAULT:seq=4,code=2,detail=PAYOUT_CHECK,recoverable=1"),"New timeout");
            Check(state.ProcessRawLine(pulse) && state.CurrentPage==DisplayPage.Fault,"Old progress cannot clear a newer fault");
            Check(state.ProcessRawLine(Snapshot(5,60,6,1,0)) && state.Balance==60 && state.FaultCode==0,"IN1 retry snapshot keeps remaining funds");
            Check(state.ProcessRawLine("SHOW_PAYOUT_PROGRESS:seq=6,target=7,done=6,remainder=0,credit=10") && state.Balance==10,"Actual pulses count down");
            Check(!state.ProcessRawLine("SHOW_PAYOUT_PROGRESS:seq=7,target=7,done=8,remainder=0,credit=0") && state.Balance==10,"Impossible progress rejected");
            Check(!state.ProcessRawLine("SHOW_PAYOUT_PROGRESS:seq=7,target=7,done=7,remainder=0,credit=-1"),"Negative credit rejected");
            Check(state.ProcessRawLine("SHOW_FAULT:seq=8,code=3,detail=PAYOUT_CHECK,recoverable=1"),"Other payout fault");
            Check(state.ProcessRawLine("SHOW_PAYOUT_DONE:seq=9,coins=7,balance=0") && state.FaultCode==0 && state.Balance==0,"Final coin clears both payout faults");
            Check(state.ProcessRawLine("SHOW_IDLE:seq=10,round=1,credit=0,last_win=0,win=0") && state.CurrentPage==DisplayPage.Idle,"Completion returns to game");
            Check(state.ProcessRawLine(Snapshot(11,35,3,0,2)) && state.Balance==35,"Legacy journal's reserved funds are visible after reboot");
            Check(state.ProcessRawLine(Snapshot(12,25,2,1,0)) && state.Balance==25 && state.FaultCode==0,"Recovery snapshot clears old error immediately");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("PAYOUT_PRESENTATION_TESTS_PASSED actual-credit countdown, pulse/fault/retry, duplicate/stale packets, completion and reboot");
    }
    static string Snapshot(uint seq,int credit,int pending,int done,int fault)
    {
        return "F:s="+seq+",p=PAYOUT,r=1,c="+credit+",t=0,i=1,b=0|0|0|0|0|0,o=24|24|8|6|3|3,w=0,p2=0,j=0,wt=0,wr=0,l=0,"+
            "rs=0,es=0,cs=0,ca=0,pp="+pending+",f="+fault+",pt="+(pending+done)+",pd="+done+",rt=0,et=0,ct=0";
    }
}
