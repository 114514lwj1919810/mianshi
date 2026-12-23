using System;
using System.IO;
using UnityEditor;
using UnityEditor.SceneManagement;
using UnityEditor.Build.Reporting;
using UnityEngine;

public static class WinnerRecoveryBuild
{
    static void Check(bool ok,string message) { if(!ok) throw new Exception(message); }
    public static void Prepare()
    {
        PromptArtworkBuild.Prepare();
        SteadyArtworkBuild.PreparePortraits();
        PlaqueDigitsBuild.Prepare();
        AvatarFrameBuild.PrepareAndVerify();
        RecoveredOriginalAssetProcessor.PrepareTransparentCopy(
            "Assets/Art/RecoveredOriginal/Source/ui_winner_frame.png",
            "Assets/Art/RecoveredOriginal/Processed/ui_winner_frame.png");
        EditorSceneManager.OpenScene("Assets/Scenes/SampleScene.unity");
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        Check(ui!=null,"Game UI missing");
        ui.originalHistoryPanel=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Source/ui_history_panel.png");
        Check(ui.originalHistoryPanel!=null && ui.originalHistoryPanel.isReadable,"Original history panel must be readable");
        ui.originalWinnerFrame=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Processed/ui_winner_frame.png");
        RecoveredOriginalAssetProcessor.PrepareAllBlackTransparentCopy(
            "Assets/Art/RecoveredOriginal/Source/ui_start_letters.png",
            "Assets/Art/RecoveredOriginal/Processed/ui_start_letters.png");
        ui.originalStartLetters=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Processed/ui_start_letters.png");
        Check(ui.originalStartLetters!=null,"Start letters missing");
        RecoveredOriginalAssetProcessor.PrepareAllBlackTransparentCopy(
            "Assets/Art/RecoveredOriginal/Source/ui_bet_prompt.png",
            "Assets/Art/RecoveredOriginal/Processed/ui_bet_prompt.png");
        ui.originalBetPrompt=AssetDatabase.LoadAssetAtPath<Texture2D>("Assets/Art/RecoveredOriginal/Processed/ui_bet_prompt.png");
        Check(ui.originalBetPrompt!=null,"Bet prompt artwork missing");
        Check(ui.originalWinnerFrame!=null,"Winner artwork missing");
        ui.runBodyTopUv=SteadyArtworkBuild.MeasureBodyTops(ui.animalRunSheets);
        GroundedRunBuild.Prepare(ui);
        ui.finishSheetLeadingUv=new float[24]; ui.finishFlatLeadingUv=new float[24];
        for(int animal=0;animal<6;animal++) for(int frame=0;frame<4;frame++) {
            int index=animal*4+frame;
            ui.finishSheetLeadingUv[index]=MeasureLeading(ui.animalRunSheets[animal],frame,4);
            ui.finishFlatLeadingUv[index]=ui.animalRunFrames!=null && index<ui.animalRunFrames.Length?MeasureLeading(ui.animalRunFrames[index],0,1):-1f;
        }
        EditorUtility.SetDirty(ui);
        EditorSceneManager.MarkSceneDirty(ui.gameObject.scene);
        EditorSceneManager.SaveScene(ui.gameObject.scene);
        AssetDatabase.SaveAssets();
        Verify();
    }
    public static void Verify()
    {
        HistoryArtworkTests.Run();
        CashSerialReceiveTests.Run();
        UpgradeClearTests.Run();
        AvatarSeamTests.Run();
        ReportEntryTests.Run();
        Release1206Tests.Run();
        ElevenOutcomeBuild.Verify();
        LinkedRaceTests.Verify();
        LinkedRecoveryTests.Verify();
        AudioVolumeTests.Run();
        PayoutPresentationTests.Run();
        AnimalRunFrameTests.Run();
        CabinetFeedbackTests.Run();
        AvatarReferenceTests.Run();
        BonusPreviewTests.Run();
        RainAndRankTests.Run();
        CollectionReadyTests.Run();
        SharedAnimalScaleTests.Run();
        ProfitAccountTests.Run();
        SettingsAccountEditorTests.Run();
        CabinetDetailTests.Run();
        PlaqueDigitsBuild.Verify();
        SteadyArtworkBuild.Verify();
        Models1205Tests.Run();
        VisualAudioPolishTests.Run();
        FinishStepTests.Run();
        ModeAccountTests.Run();
        ReportSnapshotTests.Run();
        Check(AnimalRaceUI.FormatBettingCountdown(9)=="09" && AnimalRaceUI.FormatBettingCountdown(8)=="08","Two-digit countdown");
        Check(AnimalRaceUI.IsCollectionPage(DisplayPage.WinReady),"Ready page");
        Check(AnimalRaceUI.IsCollectionPage(DisplayPage.WinCollecting),"Collect page");
        Check(!AnimalRaceUI.IsCollectionPage(DisplayPage.Betting),"Next round page");
        Rect a=AnimalRaceUI.WinnerCardBounds(true,0), b=AnimalRaceUI.WinnerCardBounds(true,1);
        Check(Mathf.Abs((a.xMin+b.xMax)*.5f-320f)<.01f,"Double winner centered");
        Check(Mathf.Abs(AnimalRaceUI.WinnerCardBounds(false,0).center.x-320f)<.01f,"Single winner centered");
        Check(Mathf.Abs(AnimalRaceUI.WinnerCardBounds(false,0).center.y-240f)<.01f,"Single winner vertically centered");
        for(int count=1;count<=3;count++) Check(AnimalRaceUI.BettingCountdownBounds(count).center==new Vector2(320f,240f),"Countdown centered");
        Check(a.xMax<b.xMin && a.yMax<380 && b.xMax<640,"Paired card layout");
        var go=new GameObject("RecoveryTests");
        try {
            var state=go.AddComponent<DisplayStateController>();
            Check(!state.RecoveredWin,"Normal result is not recovery");
            Check(state.ProcessRawLine("UI:RECOVERY=1") && state.RecoveredWin,"Explicit MCU recovery marker");
            Check(state.ProcessRawLine("UI:RECOVERY=0") && !state.RecoveredWin,"Normal round clears recovery marker");
            Check(MachineSettingsClient.Validate(new[]{15000,3000,10,10,3000,100,9500,24,24,8,6,3,3,9,1,1,1500,5,4,100,100,1,0,1,9,0,0,0,0,0,0,0,10000,800,0,1,0,20,0,0,0,0,0,0}),"Linked time default schema");
            Check(state.ProcessRawLine("UI:BET_REQUIRED") && state.BetRequiredVisible,"Repeat failure prompt");
            Check(Mathf.Abs(state.BetRequiredUntil-Time.unscaledTime-1.5f)<.01f,"Prompt duration 1.5 seconds");
            for(int id=1;id<=6;id++) {
                Check(state.ProcessRawLine("hello"),"Handshake");
                Check(state.ProcessRawLine("F:s="+(100+id)+",p=WIN_WAIT_START,r="+id+",c=1880,t=60,i=1,"+
                    "b=10|10|10|10|10|10,o=24|24|8|6|3|3,w="+id+",p2=0,j=0,wt=2000,wr=2000,l=0,rs=90,es=91,cs=0,ca=0,pp=0,f=0,pt=0,pd=0,rt=1,et=1,ct=0"),"Recovery state");
                Check(state.WinnerId==id && state.WinPoints==2000 && state.CurrentPage==DisplayPage.WinReady,"Recovered winner and score");
            }
        } finally { UnityEngine.Object.DestroyImmediate(go); }
        Debug.Log("WINNER_RECOVERY_TESTS_PASSED");
    }
    public static void BuildPc()
    {
        Prepare();
        string path=Path.GetFullPath("Builds/WinnerRecoveryPC/AnimalRace.exe");
        Directory.CreateDirectory(Path.GetDirectoryName(path));
        PlayerSettings.defaultIsFullScreen=false;
        PlayerSettings.defaultScreenWidth=1280; PlayerSettings.defaultScreenHeight=720;
        PlayerSettings.displayResolutionDialog=ResolutionDialogSetting.Disabled;
        var r=BuildPipeline.BuildPlayer(new[]{"Assets/Scenes/SampleScene.unity"},path,BuildTarget.StandaloneWindows64,BuildOptions.None);
        Check(r.summary.result==BuildResult.Succeeded,"PC build failed");
    }
    private static float MeasureLeading(Texture2D source,int frame,int count)
    {
        if(source==null) return -1f;
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        try {
            Check(image.LoadImage(File.ReadAllBytes(AssetDatabase.GetAssetPath(source))),"Runner PNG");
            Color32[] pixels=image.GetPixels32();
            int cell=image.width/count,min=cell,start=frame*cell;
            for(int y=0;y<image.height*35/100;y++) for(int x=0;x<cell;x++) {
                Color32 pixel=pixels[y*image.width+start+x];
                bool shadow=Math.Abs(pixel.r-116)<=8 && Math.Abs(pixel.g-110)<=8 && Math.Abs(pixel.b-96)<=8;
                if(pixel.a>96 && !shadow && pixel.r+pixel.g+pixel.b>25 && x<min) min=x;
            }
            Check(min<cell,"Runner painted nose");
            return min/(float)cell;
        } finally { UnityEngine.Object.DestroyImmediate(image); }
    }
    public static void BuildAndroid()
    {
        Prepare();
        PlayerSettings.bundleVersion=SettingsDisplay.AndroidRelease;
        PlayerSettings.Android.bundleVersionCode=int.Parse(SettingsDisplay.AndroidRelease,System.Globalization.CultureInfo.InvariantCulture);
        RK3128Build.BuildGd32SynchronizedApk(Path.GetFullPath("Builds/AnimalRace_Linked_9600.apk"));
    }
}
