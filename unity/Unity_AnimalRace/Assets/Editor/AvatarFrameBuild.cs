using System;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class AvatarFrameBuild
{
    private const string Source="Assets/Art/AvatarFrames/user_avatar_frames_20261204.png";
    private const string Output="Assets/Resources/AvatarFrames/fixed_avatar_frames.png";
    private static readonly int[] Starts={0,107,214,320,427,534};
    private static readonly float[] Centers={180.5f,543.5f,906.5f,1266.75f,1630f,1993f};

    private static Color SampleCircle(Texture2D source,int slot,int row,float u,float v)
    {
        float sx=Centers[slot]+(u-.5f)*333f;
        float sy=(row==0?44.5f:371.5f)+v*(row==0?327f:328f);
        Color color=source.GetPixelBilinear(sx/source.width,1f-sy/source.height);
        float coverage=Mathf.Clamp01((Mathf.Max(color.r,Mathf.Max(color.g,color.b))-.02f)/.08f);
        if(coverage==0) return Color.clear;
        color.r=Mathf.Clamp01(color.r/coverage);color.g=Mathf.Clamp01(color.g/coverage);color.b=Mathf.Clamp01(color.b/coverage);
        color.a=coverage;
        return color;
    }

    public static void PrepareAndVerify()
    {
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        if(!source.LoadImage(File.ReadAllBytes(Source)) || source.width!=2172 || source.height!=724)
            throw new Exception("Unexpected supplied avatar image");
        const int scale=3,size=97*scale,width=640*scale,height=204*scale;
        var pixels=new Color32[width*height];
        for(int slot=0;slot<6;slot++) for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
            float u=(x+.5f)/size,v=(y+.5f)/size;
            Color a=SampleCircle(source,slot,0,u,v),b=SampleCircle(source,slot,1,u,v);
            // Register the source circles before sharing their curved alpha.
            // Adjacent-row paint cannot enter either flash frame.
            float radius=new Vector2(x+.5f-size*.5f,y+.5f-size*.5f).magnitude;
            float alpha=Mathf.Min(Mathf.Clamp01(size*.5f-radius),Mathf.Min(a.a,b.a));
            a.a=b.a=alpha;
            int px=(Starts[slot]+5)*scale+x;
            pixels[(height-1-(6*scale+y))*width+px]=a;
            pixels[(height-1-(105*scale+y))*width+px]=b;
        }
        for(int slot=0;slot<6;slot++) for(int y=0;y<size;y++) for(int x=0;x<size;x++) {
            int px=(Starts[slot]+5)*scale+x;
            Color32 a=pixels[(height-1-(6*scale+y))*width+px],b=pixels[(height-1-(105*scale+y))*width+px];
            if(a.a!=b.a) throw new Exception("Flash frame silhouette mismatch "+slot);
            float radius=new Vector2(x+.5f-size*.5f,y+.5f-size*.5f).magnitude;
            if(radius>=size*.5f && a.a!=0) throw new Exception("Neighbour paint outside circle "+slot);
        }
        for(int y=103*scale;y<105*scale;y++) for(int x=0;x<width;x++)
            if(pixels[(height-1-y)*width+x].a!=0) throw new Exception("Nontransparent atlas gutter");
        for(int slot=0;slot<6;slot++) for(int row=0;row<2;row++) {
            Color32 c=pixels[(height-1-((row==0?6:105)*scale+size/2))*width+(Starts[slot]+5)*scale+size/2];
            if(c.a!=255) throw new Exception("Avatar center missing");
        }
        var atlas=new Texture2D(width,height,TextureFormat.RGBA32,false);
        atlas.SetPixels32(pixels);atlas.Apply();
        Directory.CreateDirectory(Path.GetDirectoryName(Output));File.WriteAllBytes(Output,atlas.EncodeToPNG());
        AssetDatabase.ImportAsset(Output,ImportAssetOptions.ForceSynchronousImport);
        var importer=(TextureImporter)AssetImporter.GetAtPath(Output);
        importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
        importer.mipmapEnabled=false;importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
        importer.textureCompression=TextureImporterCompression.Uncompressed;importer.npotScale=TextureImporterNPOTScale.None;importer.maxTextureSize=2048;
        importer.SaveAndReimport();
        UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(atlas);
        Debug.Log("APPROVED_AVATAR_ATLAS_OK six registered pairs, identical curved alpha, no neighbour paint");
    }

    public static void BuildAndroid()
    {
        PrepareAndVerify();ElevenOutcomeBuild.Verify();
        RK3128Build.BuildGd32SynchronizedApk(Path.GetFullPath("Builds/AnimalRace_Avatar_20261203.apk"));
    }
}
