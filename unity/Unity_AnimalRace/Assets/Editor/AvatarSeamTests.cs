using System;
using UnityEngine;

public static class AvatarSeamTests
{
    public static void Run()
    {
        for(int i=0;i<6;i++) {
            var frame=AnimalRaceUI.GetRecoveredAvatarFrameBounds(i,true,0f);
            var box=AnimalRaceUI.GetBetScoreBoxBounds(i);
            var clip=AnimalRaceUI.GetAvatarFrameClipBounds(frame,box);
            if(clip.x!=frame.x || clip.y!=frame.y || clip.width!=frame.width || clip.yMax!=box.y+8f || clip.yMax>=box.yMax)
                throw new Exception("Avatar/plaque overlap or lower cutoff changed: "+i);
            var alternate=AnimalRaceUI.GetAvatarFrameClipBounds(AnimalRaceUI.GetRecoveredAvatarFrameBounds(i,true,.3f),box);
            if(clip!=alternate)throw new Exception("Flash-state seam geometry differs: "+i);
        }
        Debug.Log("AVATAR_SEAM_TESTS_PASSED six pairs, 8px upper-corner overlap, unchanged ring/portrait/plaque positions and no lower-edge exposure");
    }
}
