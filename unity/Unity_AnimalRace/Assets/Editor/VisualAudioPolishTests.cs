using System;
using UnityEngine;

public static class VisualAudioPolishTests
{
    private static void Check(bool ok,string message) { if(!ok) throw new Exception(message); }
    public static void Run()
    {
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        Check(ui.groundedRunArtwork!=null && ui.groundedRunArtwork.Length==6,"Six grounded run sheets");
        Check(ui.groundedIdleArtwork.Length==6 && ui.groundedActionArtwork.Length==6,"Idle and action shadows isolated");
        VerifyCutouts();
        Check(ui.giraffeRunHeightOffset<0f && ui.giraffeRunHeightOffset>-.25f,"Giraffe run corrected upward");
        Rect head=new Rect(10,20,80,100);
        for(int step=0;step<=100;step++) {
            float time=step/100f; Rect pose=AnimalRaceUI.WinnerPortraitBob(head,time);
            Check(pose.width==head.width && pose.height==head.height && pose.x==head.x && Mathf.Abs(pose.y-head.y)<=.651f,"Small translation without stretch");
            Check(Mathf.Abs(pose.y-AnimalRaceUI.WinnerPortraitBob(head,time+.5f).y)<.001f,"Two bob cycles per second");
        }
        for(int animal=1;animal<=6;animal++) {
            Rect shadow=AnimalRaceUI.GetRacerGroundShadowBounds(new Rect(10,20,100+animal*10,200),animal);
            Check(shadow.width==110 && shadow.height==8,"All animals share one shadow size");
            for(int frame=0;frame<4;frame++) Check(AnimalRaceUI.ShouldShowAnimalShadow(RaceObstaclePhase.Running,frame,-1)==(frame!=3),"Only airborne run frame hides shadow");
        }
        foreach(var phase in new[]{RaceObstaclePhase.Jumping,RaceObstaclePhase.LeafRest,RaceObstaclePhase.BallRide})
            for(int step=0;step<=10;step++) Check(!AnimalRaceUI.ShouldShowAnimalShadow(phase,0,step*.1f),"No animal shadow during obstacle jump, leaf rest or ball ride");
        Check(AnimalRaceUI.ShouldShowAnimalShadow(RaceObstaclePhase.Fallen,0,-1f),"Grounded fallen animal retains its shadow");
        var warm=new System.Collections.Generic.HashSet<Texture2D>(ui.GetWarmupTextures());
        foreach(var texture in ui.groundedActionArtwork) Check(warm.Contains(texture),"Every action sheet prewarmed");
        foreach(var texture in ui.animalObstacleSheets) Check(warm.Contains(texture),"Legacy action paths prewarmed");
        Check(warm.Contains(ui.hayWallTexture) && warm.Contains(ui.lilyPadPoolTexture) && warm.Contains(ui.beachBallStackTexture),"All obstacle scenes prewarmed");
        Check(AnimalRaceUI.ConnectionFill(-1)==0 && AnimalRaceUI.ConnectionFill(1.5f)==.5f && AnimalRaceUI.ConnectionFill(30)==1,"Loading fills once and holds full");
        for(int scene=0;scene<3;scene++) for(int animal=1;animal<=6;animal++) {
            var timeline=new RaceObstacleTimeline(scene,animal,22,3,15,RaceCourseGeometry.GetFinishContactWorldX(animal));
            Check(timeline.PropAudioRemainingMs(timeline.InteractionStart-.001f)==0,"No queue window before interaction");
            Check(timeline.PropAudioRemainingMs((timeline.InteractionStart+timeline.InteractionEnd)*.5f)>0,"Queue window covers action");
            Check(timeline.PropAudioRemainingMs(timeline.InteractionEnd)==0 &&
                timeline.PropAudioRemainingMs(timeline.InteractionEnd+1f)==0,"Queue closes before normal running");
            int previous=0;
            for(int step=0;step<=15000;step++) {
                int cue=timeline.Sample(step*.001f).PropAudioCue;
                Check(cue>=previous && cue<=previous+1,"Ordered action cues"); previous=cue;
            }
            Check(previous==(scene==0?1:scene==1?3:2),"Barrel 1, pond 3, ball mount/dismount 2");
        }
        var source=new Texture2D(4,4,TextureFormat.RGBA32,false);
        try {
            var colors=new Color[16]; for(int i=0;i<16;i++) colors[i]=Color.white;
            source.SetPixels(colors); source.Apply();
            var portrait=ArcadeAvatarArtwork.CreateMaskedPortrait(source,new Rect(0,0,1,1),new Rect(0,0,1,1),true);
            try { Check(portrait.GetPixel(0,0).a>.99f,"History portrait overlays ring without radial clipping"); }
            finally { UnityEngine.Object.DestroyImmediate(portrait); }
        } finally { UnityEngine.Object.DestroyImmediate(source); }
        Debug.Log("VISUAL_AUDIO_POLISH_TESTS_PASSED obstacle animal shadows hidden/run apex visibility, 2Hz small bob, startup obstacle warmup, giraffe height, 36 prop cue paths");
    }
    private static void VerifyCutouts()
    {
        string[] animals={"lion","elephant","gorilla","zebra","giraffe","camel"};
        string[] kinds={"run","idle","actions"}; long protectedPixels=0;
        const string auditFolder=@"E:\game-pro\stm32\H743_AnimalRace\.cutout1205\audit";
        System.IO.Directory.CreateDirectory(auditFolder);
        foreach(string animal in animals) foreach(string kind in kinds) {
            var source=new Texture2D(2,2,TextureFormat.RGBA32,false);var result=new Texture2D(2,2,TextureFormat.RGBA32,false);
            try {
                Check(source.LoadImage(System.IO.File.ReadAllBytes("Assets/Resources/SmoothedArtwork/"+animal+"_"+kind+".png")),"Source artwork");
                string path="Assets/Art/GroundedRun/"+animal+(kind=="run"?"":"_"+kind)+"_grounded.png";
                Check(result.LoadImage(System.IO.File.ReadAllBytes(path)),"Grounded artwork");
                Check(source.width==result.width && source.height==result.height,"Artwork dimensions unchanged");
                var original=source.GetPixels32();var actual=result.GetPixels32();
                var mask=GroundedRunBuild.BuildShadowMask(original,source.width,source.height,kind=="run"?4:kind=="idle"?1:2,kind=="actions"?3:1);
                for(int i=0;i<original.Length;i++) {
                    if(mask[i]) Check(actual[i].a==0,"Isolated shadow removed");
                    else if(original[i].a>0) { Check(original[i].Equals(actual[i]),"Body pixel changed: "+animal+"/"+kind+"/"+i); protectedPixels++; }
                }
                var audit=(Color32[])original.Clone();
                for(int i=0;i<audit.Length;i++) if(mask[i]) audit[i]=new Color32(255,30,70,255);
                source.SetPixels32(audit);source.Apply();
                System.IO.File.WriteAllBytes(System.IO.Path.Combine(auditFolder,animal+"_"+kind+"_removed.png"),source.EncodeToPNG());
            } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(result); }
        }
        var test=new Color32[100*100];var gray=new Color32(116,110,96,255);
        for(int y=2;y<7;y++) for(int x=10;x<90;x++) test[y*100+x]=gray;
        for(int y=18;y<32;y++) for(int x=35;x<65;x++) test[y*100+x]=gray;
        var isolated=GroundedRunBuild.BuildShadowMask(test,100,100,1,1);
        Check(isolated[3*100+30] && !isolated[20*100+40],"Same palette on animal body is preserved");
        Debug.Log("CUTOUT_BODY_PIXELS_PRESERVED="+protectedPixels+" across all 18 sheets");
    }
}
