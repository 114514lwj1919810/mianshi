using UnityEngine;

public sealed partial class AnimalRaceUI
{
    public const float FundedIdleStepSeconds=3f;
    private bool fundedIdleWasActive;
    private float fundedIdleStartedAt;
    public static bool IsFundedIdle(DisplayPage page,int credit,int totalBet,int pendingWin)
    {
        return (page==DisplayPage.Betting || page==DisplayPage.Idle) && credit>0 && totalBet==0 && pendingWin==0;
    }
    public static int FundedIdleLane(float elapsed)
    {
        int step=Mathf.FloorToInt(Mathf.Max(0f,elapsed)/FundedIdleStepSeconds)%10;
        return step<6?step+1:11-step;
    }
    private bool FundedIdleEnabled
    {
        get { return displayController!=null && !displayController.IsStandbyDemo &&
            displayController.Attract.Phase==0 && (settingsDisplay==null || !settingsDisplay.ShouldRender) &&
            (!displayController.Network.Mode || displayController.Network.Phase==1) &&
            IsFundedIdle(displayController.CurrentPage,displayController.Balance,displayController.TotalBet,displayController.WinPoints); }
    }
    private int FundedIdleAnimal { get { return fundedIdleWasActive && FundedIdleEnabled?FundedIdleLane(VisualTime-fundedIdleStartedAt):0; } }
    private void Update()
    {
        bool active=FundedIdleEnabled;
        if(active && !fundedIdleWasActive) fundedIdleStartedAt=VisualTime;
        fundedIdleWasActive=active;
    }
    public static int BetBoxPalette(bool selected,bool winner,float time)
    {
        bool bright=(Mathf.FloorToInt(time*4f)&1)!=0;
        return bright?(winner?2:selected?1:0):0;
    }
    private bool IsJackpotOpeningActive { get { return displayController.BonusActive &&
        displayController.CurrentPage==DisplayPage.Race && animationController!=null &&
        animationController.IsJackpotIntro; } }
    public static int JackpotBetBoxPalette(float time) { return Mathf.FloorToInt(time)%2==0?0:1; }
    public static Rect BetBoxPaletteUv(int palette)
    { return new Rect(Mathf.Clamp(palette,0,2)*94f/384f,0,94f/384f,1); }
}
