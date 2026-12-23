using System;
using UnityEngine;

public static class LinkedRecoveryTests
{
    static void Check(bool ok,string reason) { if(!ok) throw new Exception("Linked recovery: "+reason); }
    public static void Verify()
    {
        var go = new GameObject("LinkedPendingWinRecovery");
        try {
            var state = go.AddComponent<DisplayStateController>();
            Check(state.ProcessRawLine("N:v=1,mode=1,id=2,connected=0,conflict=0,phase=4,round=7,left=0,seed=1,members=3,duration=15000"), "Offline follower status");
            Check(state.ProcessRawLine("UI:RECOVERY=0"), "Android restart has no MCU recovery marker");
            Check(state.ProcessRawLine(Snapshot(100,"WAIT_RESULT_OVER",2000)), "Result snapshot after Android restart");
            Check(state.RecoveredWin && state.CurrentPage==DisplayPage.Result &&
                AnimalRaceUI.ShouldShowRecoveryWinner(state.CurrentPage,state.RecoveredWin,state.WinPoints), "Recovered result uses cards, not text");
            Check(state.WinnerId==1 && state.PartnerId==2 && state.WinPoints==2000 && state.Balance==1880, "Winners and debt preserved");
            Check(state.ProcessRawLine("UI:RECOVERY=0") && state.RecoveredWin, "MCU marker does not erase Android-only recovery");
            Check(state.ProcessRawLine(Snapshot(101,"WIN_WAIT_START",2000)) && state.RecoveredWin, "Repeated snapshot keeps recovery");
            Check(state.ProcessRawLine(Snapshot(102,"WIN_COLLECTING",1000)) &&
                AnimalRaceUI.ShouldShowRecoveryWinner(state.CurrentPage,state.RecoveredWin,state.WinPoints), "Partial collection keeps cards");
            Check(state.ProcessRawLine(Snapshot(103,"WIN_COLLECTING",0)) && !state.RecoveredWin, "Paid debt clears recovery");
            Check(state.ProcessRawLine("hello"), "Handshake");
            Check(state.ProcessRawLine("SHOW_RACE:seq=200,round=7,winner=1,duration_ms=15000,bets=10|10|10|10|10|10,odds=24|24|8|6|3|3"), "Live race");
            Check(state.ProcessRawLine(Snapshot(201,"WAIT_RESULT_OVER",2000)) && !state.RecoveredWin, "Live result does not become recovery");
            Check(!AnimalRaceUI.ShouldShowRecoveryWinner(DisplayPage.Result,false,2000) &&
                !AnimalRaceUI.ShouldShowRecoveryWinner(DisplayPage.Betting,true,2000) &&
                !AnimalRaceUI.ShouldShowRecoveryWinner(DisplayPage.Result,true,0), "Normal and zero award have no recovery cards");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("LINKED_RECOVERY_TESTS_PASSED Android reboot, result/ready/partial collect, paired winners and live round isolation");
    }
    static string Snapshot(uint sequence,string phase,int remaining)
    {
        return "F:s="+sequence+",p="+phase+",r=7,c=1880,t=60,i=1,b=10|10|10|10|10|10,o=24|24|8|6|3|3,"+
            "w=1,p2=2,j=1,wt=2000,wr="+remaining+",l=0,rs=90,es=91,cs=92,ca=0,pp=0,f=0,pt=0,pd=0,rt=1,et=1,ct=0";
    }
}
