using System;
using System.Collections;
using System.Collections.Generic;
using UnityEngine;

public sealed partial class AnimalRaceUI
{
    public bool ArtworkReady { get; private set; }
    private Texture2D animalShadowTexture;
    private int warmupFailures;

    public Texture2D[] GetWarmupTextures()
    {
        var result=new List<Texture2D>(); var seen=new HashSet<Texture2D>();
        Texture2D[][] groups={groundedActionArtwork,animalObstacleSheets,groundedRunArtwork,groundedIdleArtwork,
            animalRunSheets,animalIdleSheets,originalSceneTopStrips,originalSceneTrackTiles,
            animalJumpFrames,animalFallFrames,animalBallFrames};
        foreach(var group in groups) if(group!=null) foreach(var texture in group)
            if(texture!=null && seen.Add(texture)) result.Add(texture);
        Texture2D[] props={hayWallTexture,hayFragmentsTexture,lilyPadPoolTexture,beachBallStackTexture,beachBallSingleTexture};
        foreach(var texture in props) if(texture!=null && seen.Add(texture)) result.Add(texture);
        return result.ToArray();
    }
    private IEnumerator Start()
    {
        float began=Time.realtimeSinceStartup;
        var textures=GetWarmupTextures();
        var target=RenderTexture.GetTemporary(8,8,0,RenderTextureFormat.ARGB32);
        var endFrame=new WaitForEndOfFrame();
        try {
            for(int i=0;i<textures.Length;i++) {
                var watch=System.Diagnostics.Stopwatch.StartNew();
                try { Graphics.Blit(SmoothArtwork.Resolve(textures[i]),target); }
                catch(Exception error) { warmupFailures++; Debug.LogWarning("ARTWORK_WARMUP_FAILED "+textures[i].name+": "+error.Message); }
                if(watch.ElapsedMilliseconds>=15) Debug.Log("ARTWORK_WARMUP "+textures[i].name+" ms="+watch.ElapsedMilliseconds);
                if((i&1)==1) yield return endFrame;
            }
            yield return endFrame;
        } finally { RenderTexture.ReleaseTemporary(target); ArtworkReady=true; }
        Debug.Log("ARTWORK_WARMUP_DONE textures="+textures.Length+" failures="+warmupFailures+" seconds="+(Time.realtimeSinceStartup-began).ToString("0.000"));
    }
    private void LateUpdate()
    {
        if(ArtworkReady && animationController!=null && animationController.IsRunning && Time.unscaledDeltaTime>.080f)
            Debug.LogWarning("RACE_FRAME_HITCH ms="+(Time.unscaledDeltaTime*1000f).ToString("0.0")+" progress="+animationController.Progress01.ToString("0.000"));
    }
    public static Texture2D CreateAnimalShadowTexture()
    {
        const int width=256,height=32;
        var pixels=new Color[width*height];
        for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
            float nx=(x+.5f-width*.5f)/(width*.5f-1f),ny=(y+.5f-height*.5f)/(height*.5f-1f);
            float radius=Mathf.Sqrt(nx*nx+ny*ny);
            float alpha=Mathf.Clamp01((1f-radius)*12f);
            alpha=alpha*alpha*(3f-2f*alpha);
            pixels[y*width+x]=new Color(1f,1f,1f,alpha);
        }
        var texture=new Texture2D(width,height,TextureFormat.RGBA32,false);
        texture.name="UnifiedAnimalShadow";texture.filterMode=FilterMode.Bilinear;texture.wrapMode=TextureWrapMode.Clamp;
        texture.SetPixels(pixels);texture.Apply(false,true);return texture;
    }
}
