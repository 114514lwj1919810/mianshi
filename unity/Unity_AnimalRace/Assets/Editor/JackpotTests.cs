using System;
using UnityEngine;
public static class JackpotTests
{
    private static void Check(bool ok,string what) { if(!ok) throw new Exception(what); }
    public static void Run() {
        Check(Resources.Load<Texture2D>("PayoutFaultAtlas")!=null,"Payout fault atlas imported");
        Check(AnimalRaceUI.PayoutFaultUv.xMin==0 && AnimalRaceUI.PayoutFaultUv.yMin>0 && AnimalRaceUI.PayoutFaultUv.yMax<1,"Payout fault row crop");
        var parser=new GameProtocolParser(); ProtocolMessage packet; string error;
        string race="SHOW_RACE:seq=17,round=1,winner=1,partner=2,jackpot=1,duration_ms=15000,bets=10|10|0|0|0|0,odds=24|24|8|6|3|3";
        string journal=",ov=1,oi=6,wm=3,pi=95,pv=2,sp=3,aw=580,bv=2,bp=100,ba=1,il=12000,av=1,bs=10,bd=1600,bm=10";
        Check(parser.TryParse(race+journal,out packet,out error),"BONUS v2: "+error);
        Check(((SequencedProtocolMessage)packet).BonusDisplay==1600,"Separate locked display");
        Check(!parser.TryParse(race+journal.Replace("bd=1600","bd=100"),out packet,out error),"Actual bonus must be below display");
        Check(!parser.TryParse(race+journal.Replace("bm=10","bm=9"),out packet,out error),"Bonus must match lion stake x multiplier");
        Check(!parser.TryParse(race+journal.Replace("bd=1600","bd=1601"),out packet,out error),"Ceiling must be whole hundred");
        var viewObject=new GameObject("BonusDisplayTests");
        try {
            var view=viewObject.AddComponent<DisplayStateController>();
            Check(view.ProcessRawLine(race+journal),"Apply bonus race");
            Check(view.LockedBonusDisplay==1600 && view.VisualBonusDigits=="001600","Race displays locked ceiling, not payout");
            Check(view.BonusPoints==100,"Race retains authoritative bonus before audio/result messages arrive");
            Check(view.ProcessRawLine("SHOW_RESULT:seq=18,round=1,result=WIN,winner=1,partner=2,jackpot=1,odds=24,win_total=580,win_remaining=580,credit=1000,duration_ms=3000"+journal),"Apply full awarded result");
            Check(view.CompleteRacePresentation(1),"Finish race before presenting its result");
            Check(view.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=2"),"Music starts the reels");
            var timer=typeof(DisplayStateController).GetField("bonusShownAt",System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic);
            timer.SetValue(view,view.PresentationTime-JackpotPresentation.RollSeconds+.01f);
            Check(view.VisualResultWin==480 && view.WinPoints==580,"Only normal award visible before last reel stops; ledger untouched");
            timer.SetValue(view,view.PresentationTime-JackpotPresentation.RollSeconds-.01f);
            Check(view.VisualResultWin==580 && view.VisualBonusDigits=="000100","Last reel instantly reveals normal plus bonus");
            Check(view.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=2") && view.VisualResultWin==580,"Duplicate audio cannot hide or add bonus again");
            Check(view.ProcessRawLine("AUDIO_STATE:seq=17,round=1,normal=480,stage=3") && view.VisualResultWin==580 && view.WinPoints==580,"Audio completion never doubles the award");
            view.CompleteResultPresentation(1);
            Check(view.ProcessRawLine("SHOW_WIN_READY:seq=19,round=1,win=580,credit=1000"),"Enter collection page");
            Check(view.VisualBonusDigits=="000100" && view.WinPoints==580,"Collection keeps actual bonus, never locked 1600");
            Check(view.ProcessRawLine("WIN_TRANSFER_UPDATE:seq=20,round=1,win=570,credit=1010,delta=10,source=AUTO"),"Collection transfer update");
            Check(view.VisualBonusDigits=="000100" && view.WinPoints==570,"Partial collection keeps actual bonus without adding again");
            var net=new NetworkRaceState();
            Check(net.Process("N:v=1,mode=1,id=2,connected=1,conflict=0,phase=4,round=1,left=0,seed=1,members=3,duration=15000,bd=1600") && net.BonusDisplay==1600,"Shared network ceiling");
        } finally { UnityEngine.Object.DestroyImmediate(viewObject); }
        Check(JackpotPresentation.VisualWin(360,60,0)==300,"WIN before transfer");
        Check(JackpotPresentation.VisualWin(360,60,JackpotPresentation.RollSeconds)==360,"WIN after transfer");
        Check(JackpotPresentation.Digits(60,JackpotPresentation.RollSeconds)=="000060","BONUS retains 60");
        Check(JackpotPresentation.Digits(500,JackpotPresentation.RollSeconds/6f+.01f).EndsWith("0"),"Units stops first");
        Check(JackpotPresentation.Digits(500,JackpotPresentation.RollSeconds/3f+.01f).EndsWith("00"),"Tens stops second");
        Check(JackpotPresentation.Digits(500,JackpotPresentation.RollSeconds/2f+.01f).EndsWith("500"),"Hundreds stops third");
        Check(JackpotPresentation.Digits(987650,.2f).StartsWith("00000"),"Only rightmost digit rolls initially");
        for(int position=0;position<6;position++) {
            float time=(5-position)*(JackpotPresentation.RollSeconds/6f)+.1f;
            string rolling=JackpotPresentation.Digits(0,time);
            Check(rolling[position]!='0',"Zero target must still roll at position "+position);
            for(int other=0;other<6;other++) if(other!=position)
                Check(rolling[other]=='0',"Exactly one reel runs at a time");
        }
        Check(JackpotPresentation.Digits(0,JackpotPresentation.RollSeconds+.01f)=="000000","All six zero reels finally stop");
        Check(JackpotPresentation.VisualWin(360,60,JackpotPresentation.RollSeconds-.01f)==300 && JackpotPresentation.VisualWin(360,60,JackpotPresentation.RollSeconds)==360,"BONUS transfers in one step without ghost");
        Check(Mathf.Abs(JackpotPresentation.RollSeconds-5.05f)<.02f && JackpotPresentation.ReelChangesPerSecond<30f,"Slower reels finish with S012 music tail");
        bool right; float a=JackpotPresentation.ChaseX(2,3,out right),b=JackpotPresentation.ChaseX(3,3,out right);
        Check(a==b && !right,"Followers share speed and direction");
        Check(JackpotPresentation.ChaseX(1,6.1f,out right)<JackpotPresentation.ChaseTo,"Lion exits left");
        Check(JackpotPresentation.ChaseX(2,11.2f,out right)>JackpotPresentation.ChaseTo && right,"Followers complete a return pass");
        foreach(string name in new[]{"fireworks","coins","balls","lion"}) Check(Resources.Load<Texture2D>("JackpotOriginal/"+name)!=null,"Missing atlas "+name);
        foreach(string name in new[]{"lion_ride0","lion_ride1","coin0","coin1","ball0","ball1"}) Check(Resources.Load<Texture2D>("JackpotOriginal/"+name)!=null,"Missing cropped sprite "+name);
        Debug.Log("JACKPOT_V2_TESTS_PASSED");
    }
}

