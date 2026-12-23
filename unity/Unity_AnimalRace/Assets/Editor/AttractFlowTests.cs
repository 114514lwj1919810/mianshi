using System;
using UnityEditor;
using UnityEngine;

public static class AttractFlowTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception("Attract: "+reason); }
    public static void Run()
    {
        float now=100f; var state=new AttractPresentationState(()=>now);
        Check(state.Process("ATTRACT:v=1,s=10,p=1,left=10000,scene=0,animal=0"),"Continue frame");
        for(int i=0;i<10;i++) { now=100f+i; Check(state.ContinueSeconds==10-i,"Countdown 10 through 1"); }
        now=103f;
        Check(state.Process("ATTRACT:v=1,s=10,p=1,left=10000,scene=0,animal=0") && state.ContinueSeconds==7,"Replay cannot restart countdown");
        Check(!state.Process("ATTRACT:v=1,s=9,p=2,left=10000,scene=2,animal=1"),"Old phase rejected");
        Check(state.Process("ATTRACT:v=1,s=11,p=2,left=10000,scene=2,animal=6") && state.Scene==2 && state.Animal==6,"Showcase frame");
        Check(!state.Process("ATTRACT:v=1,s=12,p=2,left=10000,scene=3,animal=1"),"Bad scene rejected");
        Check(!state.Process("ATTRACT:v=1,s=12,p=2,left=10000,scene=2,animal=0"),"Exactly one valid animal");
        Check(!state.Process("ATTRACT:v=1,s=12,p=1,left=10000,scene=0,animal=0,p=2"),"Duplicate keys rejected");
        Check(state.Process("ATTRACT:v=1,s=12,p=0,left=0,scene=0,animal=0") && state.Phase==0,"Coin/normal state clears attract");
        Check(!state.Process("ATTRACT:v=1,s=11,p=2,left=5000,scene=2,animal=1"),"Late showcase cannot return");
        state.Reset(); Check(state.Process("ATTRACT:v=1,s=1,p=1,left=3000,scene=0,animal=0") && state.ContinueSeconds==3,"Reconnect restores remaining time");
        Check(AttractPresentationState.DemoPromptVisible(0) && AttractPresentationState.DemoPromptVisible(.99f) &&
            !AttractPresentationState.DemoPromptVisible(1) && !AttractPresentationState.DemoPromptVisible(1.99f) &&
            AttractPresentationState.DemoPromptVisible(2),"One second on, one second off");
        foreach(char c in "CONTINUE0123456789") {
            Rect uv=AnimalRaceUI.AttractGlyphUv(c);
            Check(uv.width>0 && uv.height>0 && uv.xMin>=0 && uv.yMin>=0 && uv.xMax<=1 && uv.yMax<=1,"Original bitmap glyph "+c);
        }
        var font=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Processed/ui_start_letters.png");
        Check(font!=null && font.width==184 && font.height==392,"Original gold alphabet");
        Check(AnimalRaceUI.AttractAnimalBounds.center.x>320 && AnimalRaceUI.AttractAnimalBounds.xMax<640,"Single animal center-right");
        Check(Mathf.Abs(AnimalRaceUI.DemoPromptUv.yMin-5f/6f)<.001f,"Demo prompt is first original sprite row");
        var go=new GameObject("AttractNetworkIsolation");
        try {
            var display=go.AddComponent<DisplayStateController>();
            Check(display.ProcessRawLine("SHOW_RACE:seq=10,round=1,winner=1,duration_ms=15000,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3,demo=1") && display.IsStandbyDemo,"Demo race begins");
            var animation=go.AddComponent<AnimalRaceAnimationController>(); animation.DisplayController=display;
            var update=typeof(AnimalRaceAnimationController).GetMethod("Update",System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic);
            update.Invoke(animation,null);
            Check(display.ProcessRawLine("ATTRACT:v=1,s=20,p=0,left=0,scene=0,animal=0"),"MCU stops demo at coin");
            Check(display.ProcessRawLine("SHOW_BETTING:seq=21,round=0,credit=10,total_bet=0,selected=1,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3") && !display.IsStandbyDemo && display.CurrentPage==DisplayPage.Betting,"Coin immediately returns to betting");
            update.Invoke(animation,null); Check(!animation.IsRunning,"Coin returns animals to start immediately");
            Check(display.ProcessRawLine("SHOW_RESULT:seq=11,round=1,result=LOSE,winner=1,odds=24,win_total=0,win_remaining=0,credit=0,duration_ms=3000,demo=1") && display.CurrentPage==DisplayPage.Betting,"Late demo result cannot replace coin screen");
            Check(display.ProcessRawLine("ATTRACT:v=1,s=22,p=2,left=10000,scene=1,animal=3"),"Standalone presentation");
            Check(display.ProcessRawLine("N:v=1,mode=1,id=2,connected=1,conflict=0,phase=1,round=1,left=10000,seed=1,members=3,duration=15000"),"Linked frame");
            Check(display.Attract.Phase==0 && !display.ProcessRawLine("ATTRACT:v=1,s=2,p=1,left=10000,scene=0,animal=0"),"Linked mode never enters local attract");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("ATTRACT_TESTS_PASSED countdown, replay, disconnect, linked isolation, bitmap glyphs and 1s blink");
    }
}
