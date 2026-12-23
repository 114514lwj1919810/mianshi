using System;
using UnityEngine;

public static class CabinetFeedbackTests
{
    static void Check(bool ok,string why) { if(!ok) throw new Exception("Cabinet feedback: "+why); }
    public static void Run()
    {
        Check(AnimalRaceUI.IsFundedIdle(DisplayPage.Betting,10,0,0),"Credit without bets enters wave");
        Check(!AnimalRaceUI.IsFundedIdle(DisplayPage.Betting,0,0,0) &&
            !AnimalRaceUI.IsFundedIdle(DisplayPage.Betting,10,10,0) &&
            !AnimalRaceUI.IsFundedIdle(DisplayPage.Payout,10,0,0) &&
            !AnimalRaceUI.IsFundedIdle(DisplayPage.WinReady,10,0,100) &&
            !AnimalRaceUI.IsFundedIdle(DisplayPage.Setting,10,0,0),"Other game states never enter funded wave");
        int[] expected={1,2,3,4,5,6,5,4,3,2};
        Check(AnimalRaceUI.FundedIdleStepSeconds==3f,"Each animal stays for three seconds");
        for(int animal=1;animal<=6;animal++)
            Check(AnimalRaceUI.GetAnimalAnimationFrameRate(DisplayPage.Betting,0,animal)>=7f,"Stepping is no longer too slow");
        for(int step=0;step<100;step++) {
            int lane=AnimalRaceUI.FundedIdleLane((step+.1f)*AnimalRaceUI.FundedIdleStepSeconds);
            Check(lane==expected[step%10],"Top/bottom ping-pong sequence");
            for(int id=1;id<=6;id++) Check(!AnimalRaceUI.ShouldAnimateAnimal(DisplayPage.Betting,id,id),"Selection never drives running");
        }
        Check(AnimalRaceUI.BetBoxPalette(false,false,.3f)==0,"Normal plates stay blue");
        Check(AnimalRaceUI.BetBoxPalette(true,false,0)==0 && AnimalRaceUI.BetBoxPalette(true,false,.3f)==1,"Selected blue/green");
        Check(AnimalRaceUI.BetBoxPalette(true,true,0)==0 && AnimalRaceUI.BetBoxPalette(true,true,.3f)==2,"Winner blue/red takes precedence");
        Check(Mathf.Abs(AnimalRaceUI.BetBoxPaletteUv(2).xMin*384f-188)<.01f,"Original red cell, no tint approximation");
        float span=JackpotPresentation.ChaseFrom-JackpotPresentation.ChaseTo;
        bool right;
        float lionAtEntry=JackpotPresentation.ChaseX(1,JackpotPresentation.FollowersStart,out right);
        Check(!right && Mathf.Abs((JackpotPresentation.ChaseFrom-lionAtEntry)/span-.45f)<.0001f,"Followers start at lion 45 percent");
        float othersAtLionExit=JackpotPresentation.ChaseX(2,JackpotPresentation.LionExit,out right);
        Check(!right && Mathf.Abs((JackpotPresentation.ChaseFrom-othersAtLionExit)/span-1f/3f)<.0001f,"Followers one third when lion exits");
        Check(Mathf.Abs(JackpotPresentation.LionSpeed/JackpotPresentation.FollowerSpeed-1.65f)<.0001f,"Correct delayed-start speed ratio");
        Check(JackpotPresentation.ChaseX(1,JackpotPresentation.LionReturn-.001f,out right)<JackpotPresentation.ChaseTo && !right,"Lion waits backstage");
        Check(JackpotPresentation.ChaseX(2,JackpotPresentation.LionReturn,out right)<=JackpotPresentation.ChaseTo && !right,"Followers wait backstage while lion returns first");
        Check(JackpotPresentation.ChaseX(1,JackpotPresentation.IntroSeconds,out right)>=JackpotPresentation.ChaseFrom && right,"Lion completes return before race");
        for(float t=JackpotPresentation.FollowersReturn+.01f;t<JackpotPresentation.IntroSeconds;t+=.1f) for(int id=2;id<=6;id++)
            Check(JackpotPresentation.ChaseX(id,t,out right)>JackpotPresentation.ChaseTo && right,"Followers also return");
        Check(JackpotPresentation.BallDiameter>46,"Bigger ball");
        for(int id=2;id<=6;id++) {
            float x=JackpotPresentation.ChaseX(id,JackpotPresentation.IntroSeconds,out right);
            Check(right && Mathf.Abs(x-JackpotPresentation.ChaseFrom)<.01f,"Every follower completes both passes before race");
        }
        Check(JackpotPresentation.CoinEmitterLeft==160 && JackpotPresentation.CoinEmitterRight==480,"Middle-half coin opening");
        for(float t=0;t<4.8f;t+=.017f) {
            int fresh=0;
            for(int i=0;i<JackpotPresentation.CoinCount;i++) if(JackpotPresentation.CoinAge(i,t)<.2f) fresh++;
            Check(fresh>=10,"Continuous emission has no burst gaps");
        }
        for(int i=0;i<4;i++) Check(JackpotPresentation.FireworkBounds(i).width==190,"Slightly smaller fireworks");
        Debug.Log("CABINET_FEEDBACK_TESTS_PASSED funded wave, selection/winner palettes, 1.65x delayed chase, lion-only return and overlay bounds");
    }
}
