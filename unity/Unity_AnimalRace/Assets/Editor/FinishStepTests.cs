using System;
using UnityEngine;

public static class FinishStepTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Run()
    {
        for(int arrival=0;arrival<4;arrival++) {
            foreach(float elapsed in new[]{0f,.1f,.38f,.54f,.879f})
                Check(AnimalRaceUI.FinishStepFrame(arrival,elapsed,true)==arrival,"Winner frozen before shutter completes");
            for(int frame=0;frame<16;frame++) {
                float elapsed=AnimalRaceUI.FinishShutterEndSeconds+(frame+.1f)/8f;
                Check(AnimalRaceUI.FinishStepFrame(arrival,elapsed,true)==(arrival+frame)%4,"Two complete four-frame loops per second");
                Check(AnimalRaceUI.FinishStepFrame(arrival,elapsed,false)==arrival,"Non-winner stays frozen");
            }
        }
        foreach(var page in new[]{DisplayPage.Idle,DisplayPage.Betting,DisplayPage.Result,DisplayPage.WinReady,DisplayPage.WinCollecting})
            for(int animal=1;animal<=6;animal++) Check(AnimalRaceUI.GetAnimalAnimationFrameRate(page,0,animal,true,animal)==8f,"All in-place rates match");
        Check(AnimalRaceUI.GiraffeRunLowering==2f,"Giraffe lowered by two logical pixels");
        Debug.Log("FINISH_STEP_TESTS_PASSED frozen shutter, both winners at 8fps/2 loops, fixed loser poses, all in-place rates identical");
    }
}
