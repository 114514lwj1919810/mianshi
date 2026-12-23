using System;
using System.Reflection;
using UnityEngine;
public static class LinkedMotionRegression
{
    public static void Verify()
    {
        var go=new GameObject("LinkedMotionRegression");
        try {
            var display=go.AddComponent<DisplayStateController>();
            var animation=go.AddComponent<AnimalRaceAnimationController>(); animation.DisplayController=display;
            var update=typeof(AnimalRaceAnimationController).GetMethod("Update",BindingFlags.NonPublic|BindingFlags.Instance);
            for(int partner=0;partner<=6;partner++) {
                if(partner==1) continue;
                int left=partner==0?-6000:-18000;
                string n="N:v=1,mode=1,id=1,connected=1,conflict=0,phase=4,round="+(100+partner)+",left="+left+",seed=3672491739,members=3,duration=15000";
                if(!display.ProcessRawLine(n)) throw new Exception("N rejected");
                string race="SHOW_RACE:seq="+(100+partner)+",round="+(100+partner)+",winner=1,partner="+partner+",jackpot="+(partner>0?1:0)+",duration_ms=15000,bets=10|10|10|10|10|10,odds=24|24|8|6|3|3";
                if(!display.ProcessRawLine(race)) throw new Exception("Race rejected: "+display.LastError);
                update.Invoke(animation,null);
                if(animation.Progress01<.3f || animation.GetWorldX(1)>2500f) throw new Exception("Race stuck: partner="+partner+" page="+display.CurrentPage+" progress="+animation.Progress01);
            }
            for(int scene=0;scene<3;scene++) for(int duration=5;duration<=60;duration+=5) for(uint seed=1;seed<32;seed++)
                new RacePresentationPlan(new RacePresentationRequest(1,scene,duration,unchecked(seed*2654435761U),2));
            Debug.Log("LINKED_REAL_UPDATE_AND_PLAN_REGRESSION_PASSED");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
    }
}
