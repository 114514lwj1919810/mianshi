using System;
using UnityEngine;
public static class LinkedDetailTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Run() {
        int[] multipliers={24,24,8,6,3,3};
        foreach(string text in new[]{"1","5","10","20","50","100","500"}) {
            Rect step=AnimalRaceUI.GetBetStepDigitsBounds(text);
            Check(Mathf.Abs(step.center.x-38f)<.001f && Mathf.Abs(step.y+10f/24f*step.height-53f)<.001f,"Step glyph ink centered on plaque, not transparent cell padding");
        }
        for(int slot=0;slot<6;slot++) foreach(string text in new[]{"0","1","5","7","10","111","105","1000","123456"}) {
            Rect box=AnimalRaceUI.GetBetScoreBoxBounds(slot), digits=AnimalRaceUI.GetBetDigitsBounds(text,box);
            float width=digits.width/text.Length,left=AnimalRaceUI.BetDigitInkLeft(text[0]);
            char last=text[text.Length-1];
            float right=last=='1'?19f/24f:22f/24f;
            float inkCenter=digits.x+(left+text.Length-1+right)*width*.5f;
            Check(Mathf.Abs(inkCenter-box.center.x)<.001f && Mathf.Abs(digits.y+15f-box.center.y)<.001f,"Bet glyph ink centered on score box in both axes");
        }
        for(int i=0;i<6;i++) {
            string label=AnimalRaceUI.FormatAnimalOdds(i,multipliers[i],false);
            Rect bounds=AnimalRaceUI.GetRecoveredOddsBounds(i,label);
            Check(Mathf.Abs(bounds.width/label.Length-16f)<.001f && bounds.height==19f,"Equal anchored odds glyph size");
            Check(bounds.xMin>=i*640f/6f && bounds.xMax<=(i+1)*640f/6f,"Odds stay inside animal slot");
        }
        Check(AnimalRaceUI.FormatAnimalOdds(0,24,false)=="24~40","Lion range has no multiplication prefix");
        Check(AnimalRaceUI.FormatAnimalOdds(0,31,true)=="31","Final lion odds has no multiplication prefix");
        Check(AnimalRaceUI.FormatAnimalOdds(1,24,true)=="X24","Other animal odds unchanged");
        Check(!DisplayStateController.ShouldShowFinalLionOdds(true,DisplayPage.Race,99),"Do not reveal during race");
        Check(!DisplayStateController.ShouldShowFinalLionOdds(true,DisplayPage.Result,JackpotPresentation.RollSeconds-.01f),"Keep range until final reel stops");
        Check(DisplayStateController.ShouldShowFinalLionOdds(true,DisplayPage.Result,JackpotPresentation.RollSeconds),"Reveal when bonus reels finish");
        Check(DisplayStateController.ShouldShowFinalLionOdds(true,DisplayPage.WinReady,0),"Recovery uses final odds");
        Check(!DisplayStateController.ShouldShowFinalLionOdds(false,DisplayPage.WinReady,99),"No ordinary-round reveal");
        Check(SettingsDisplay.FormatAppearanceRate(1,4)=="25.00%" && SettingsDisplay.FormatAppearanceRate(0,0)=="--","Occurrence denominator and empty sample");
        Check(AnimalRaceUI.FormatBettingCountdown(9)=="09" && AnimalRaceUI.FormatBettingCountdown(8)=="08","Leading zero");
        Check(AnimalRaceUI.FormatBettingCountdown(26)=="26" && AnimalRaceUI.FormatBettingCountdown(.2f)=="01","Countdown rounding");
        for(float t=0;t<.9f;t+=.001f) Check(AnimalRaceUI.GetFinishShutterOpen01(t)>=.099f,"Never close to black");
        Vector2 aperture=AnimalRaceUI.FinishShutterHalfExtents(.1f);
        Check(aperture.y>=78f && Mathf.Abs(aperture.x/aperture.y-Mathf.Sqrt(3f)/2)<.0001f,"Regular hexagon");
        Check(Resources.Load<Texture2D>("JackpotOriginal/countdown")!=null,"Original red/white countdown atlas");
        VerifyCountdownCuts();
        GameObject go=new GameObject("CollectWindowTest");
        try {
            var state=go.AddComponent<DisplayStateController>();
            Check(state.ProcessRawLine("N:v=1,mode=1,id=1,connected=1,conflict=0,phase=5,round=1,left=9000,seed=12345,members=1,duration=15000"),"Linked window");
            Check(state.ProcessRawLine("SHOW_WIN_READY:seq=1,round=1,win=60,credit=100"),"Pending win");
            Check(state.ProcessRawLine("WIN_TRANSFER_DONE:seq=2,round=1,win=0,credit=160,fast=1"),"Manual fast collect");
            Check(state.CompleteWinTransferPresentation(1),"Complete local transfer animation");
            Check(state.CurrentPage==DisplayPage.WinReady && state.Balance==160,"Stay at finish after early collect");
            Check(state.ProcessRawLine("SHOW_BETTING:seq=3,round=1,credit=160,total_bet=0,selected=1,bets=0|0|0|0|0|0,odds=24|24|8|6|3|3,pending_payout=0,fault=0"),"Authority opens next round");
            Check(state.CurrentPage==DisplayPage.Betting,"Only authority opens the starting line");
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("LINKED_DETAIL_TESTS_PASSED regular hex, countdown atlas, two digits, early collect barrier");
    }
    private static void VerifyCountdownCuts()
    {
        string path="Assets/Resources/JackpotOriginal/countdown.png";
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        try {
            Check(image.LoadImage(System.IO.File.ReadAllBytes(path)),"Countdown PNG");
            Check(image.width==504 && image.height==64,"Original atlas dimensions");
            int[] first={1,59,101,152,200,252,301,351,401,451};
            int[] last={48,91,148,198,249,297,348,397,448,498};
            var pixels=image.GetPixels32();
            int opaque=0,covered=0;
            foreach(var pixel in pixels) if(pixel.a!=0) opaque++;
            for(int d=0;d<10;d++) {
                Rect uv=AnimalRaceUI.CountdownDigitUv(d,image.width);
                int begin=Mathf.RoundToInt(uv.xMin*image.width),end=Mathf.RoundToInt(uv.xMax*image.width);
                Check(begin==d*50 && end==(d+1)*50,"Exact 50px digit cell "+d);
                for(int y=0;y<image.height;y++) for(int x=begin;x<end;x++) if(pixels[y*image.width+x].a!=0) {
                    Check(x>=first[d] && x<=last[d],"No adjacent digit pixels "+d);
                    covered++;
                }
                Check(begin<=first[d] && end>last[d],"Whole digit retained "+d);
            }
            Check(covered==opaque,"All opaque pixels retained exactly once");
        } finally { UnityEngine.Object.DestroyImmediate(image); }
        Debug.Log("COUNTDOWN_PIXEL_TESTS_PASSED ten exact 50px cells, no clipped or adjacent pixels");
    }
}

