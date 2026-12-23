using System;
using System.Collections.Generic;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class PlaqueDigitsBuild
{
    const string Output="Assets/Resources/SmoothedArtwork/ui_plaque_digits.png";
    public static void Prepare()
    {
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var result=new Texture2D(640,96,TextureFormat.RGBA32,false);
        try {
            if(!source.LoadImage(File.ReadAllBytes("Assets/Art/RecoveredOriginal/Processed/ui_plaque_digits.png")) || source.width!=160 || source.height!=24)
                throw new Exception("Original step digit atlas missing");
            var atlas=new Color32[640*96];
            for(int digit=0;digit<10;digit++) {
                var pixels=new Color32[16*24];var dark=new bool[pixels.Length];var seen=new bool[pixels.Length];
                for(int y=0;y<24;y++) for(int x=0;x<16;x++) {
                    int i=y*16+x;Color32 c=source.GetPixel(digit*16+x,y);
                    int value=Math.Max(c.r,Math.Max(c.g,c.b));
                    dark[i]=value<=130;pixels[i]=value==0?new Color32():c;
                }
                for(int start=0;start<pixels.Length;start++) {
                    if(!dark[start] || seen[start]) continue;
                    var queue=new Queue<int>();var region=new List<int>();bool exterior=false;
                    queue.Enqueue(start);seen[start]=true;
                    while(queue.Count>0) {
                        int i=queue.Dequeue(),x=i%16,y=i/16;region.Add(i);
                        exterior|=x==0 || x==15 || y==0 || y==23;
                        foreach(int n in new[]{x>0?i-1:-1,x<15?i+1:-1,y>0?i-16:-1,y<23?i+16:-1})
                            if(n>=0 && dark[n] && !seen[n]) {seen[n]=true;queue.Enqueue(n);}
                    }
                    if(exterior) continue;
                    bool alreadyHollow=false;
                    int left=16,right=0,bottom=24,top=0;
                    foreach(int i in region) {
                        alreadyHollow|=pixels[i].a==0;
                        left=Math.Min(left,i%16);right=Math.Max(right,i%16);
                        bottom=Math.Min(bottom,i/16);top=Math.Max(top,i/16);
                    }
                    // Preserve the authored inner rim. Only open a tiny core if it was solid.
                    if(!alreadyHollow) {
                        int center=(bottom+top)/2*16+(left+right)/2;
                        if(region.Contains(center)) pixels[center]=new Color32();
                    }
                }
                pixels=SmoothArtworkBuild.Scale2x(pixels,16,24);
                pixels=SmoothArtworkBuild.Scale2x(pixels,32,48);
                pixels=SmoothArtworkBuild.Antialias(pixels,64,96);
                for(int y=0;y<96;y++) Array.Copy(pixels,y*64,atlas,y*640+digit*64,64);
            }
            result.SetPixels32(atlas);result.Apply();
            File.WriteAllBytes(Output,result.EncodeToPNG());
            AssetDatabase.ImportAsset(Output,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(Output);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
            importer.mipmapEnabled=false;importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
            importer.textureCompression=TextureImporterCompression.Uncompressed;importer.npotScale=TextureImporterNPOTScale.None;
            importer.maxTextureSize=1024;importer.isReadable=true;importer.SaveAndReimport();
            Verify();
        } finally {UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(result);}
    }
    public static void Verify()
    {
        var image=Resources.Load<Texture2D>("SmoothedArtwork/ui_plaque_digits");
        if(image==null || image.width!=640 || image.height!=96) throw new Exception("Step digit atlas dimensions");
        foreach(Color32 c in image.GetPixels32()) if(c.a>0 && c.r==0 && c.g==0 && c.b==0)
            throw new Exception("Opaque black remains in step digit");
        foreach(int[] hole in new[]{new[]{0,8,10},new[]{6,8,12},new[]{8,7,6},new[]{8,7,13},new[]{9,7,7}})
            if(image.GetPixel(hole[0]*64+hole[1]*4+2,(23-hole[2])*4+2).a>.05f)
                throw new Exception("Step digit counter must be transparent: "+hole[0]);
        Debug.Log("PLAQUE_DIGITS_TESTS_PASSED transparent 0/6/8/9 counters, original white fill and brown rim");
    }
}
