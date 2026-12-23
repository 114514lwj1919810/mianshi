using System;
using UnityEngine;

public static class AvatarReferenceTests
{
    public static void Run()
    {
        var texture=Resources.Load<Texture2D>("AvatarFrames/bottom_portraits_hd");
        if(texture==null || texture.width<2160 || Math.Abs(texture.width/(float)texture.height-360f/56f)>.001f)
            throw new Exception("Bottom ROM portrait strip is missing or has a different cell layout");
        Rect[] expected={
            new Rect(-15.480f,369.953f,118.938f,109.241f),
            new Rect(90.224f,372.214f,121.811f,111.452f),
            new Rect(205.239f,374.166f,110.467f,96.292f),
            new Rect(306.438f,370.026f,120.178f,110.715f),
            new Rect(417.150f,377.533f,120.128f,111.024f),
            new Rect(523.554f,373.311f,124.786f,114.695f)};
        for(int i=0;i<6;i++)
        {
            if(AnimalRaceUI.GetBottomPortraitBounds(i)!=expected[i])
                throw new Exception("Photographic portrait calibration changed: "+i);
            var uv=AnimalRaceUI.GetBottomPortraitUv(i);
            if(uv!=new Rect(i/6f,0f,1f/6f,1f))
                throw new Exception("ROM cell crop changed: "+i);
            var a=AnimalRaceUI.GetRecoveredAvatarFrameBounds(i,true,0f);
            var b=AnimalRaceUI.GetRecoveredAvatarFrameBounds(i,true,.30f);
            if(a!=b || a.y!=380f || a.height!=97f)
                throw new Exception("Avatar frame shifts between flash states: "+i);
            var label=AnimalRaceUI.GetRecoveredOddsBounds(i,"X24");
            if(label.y!=430f || label.width!=48f || label.height!=19f)
                throw new Exception("Reference odds label geometry: "+i);
        }
        Debug.Log("AVATAR_REFERENCE_TESTS_PASSED high-resolution art in calibrated ROM cells, six independent stretches, stable flashing frames");
    }
}
