using System;
using UnityEngine;

public static class SharedAnimalScaleTests
{
    public static void Run()
    {
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        for(int i=0;i<6;i++) {
            Texture2D run=ui.animalRunSheets[i],idle=ui.animalIdleSheets[i];
            Vector2 size=AnimalRaceUI.GetRacerBoundsSize(i+1);
            Rect bounds=new Rect(100,100,size.x,size.y);float ground=AnimalRaceUI.GetLaneLowerEdgeY(i+1);
            Rect running=AnimalRaceUI.GetGroundedRacerBounds(bounds,run.width/4f,run.height,ground);
            Rect standing=AnimalRaceUI.GetIdleBoundsAtRunScale(bounds,idle.width,idle.height,run.width/4f,run.height,ground);
            float scale=running.height/run.height;
            if(Mathf.Abs(standing.height/idle.height-scale)>.0001f ||
               Mathf.Abs(standing.width/idle.width-scale)>.0001f)
                throw new Exception("Idle/run pixel scale differs: "+i);
            if(Mathf.Abs(standing.yMax-AnimalRaceUI.RecoveredFramePadding*scale-ground)>.001f ||
               Mathf.Abs(standing.center.x-bounds.center.x)>.001f)
                throw new Exception("Standing baseline/centre differs: "+i);
        }
        Debug.Log("SHARED_ANIMAL_SCALE_TESTS_PASSED six animals: idle uses unchanged running pixel scale and foot baseline");
    }
}
