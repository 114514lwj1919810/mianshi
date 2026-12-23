using System;
using System.IO;
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

public static class RefinedBetDigitsBuild
{
    const string Output="Assets/Resources/SmoothedArtwork/ui_bet_digits_refined.png";
    public static void Prepare()
    {
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        var atlas=new Texture2D(1232,144,TextureFormat.RGBA32,false);
        try {
            if(!source.LoadImage(File.ReadAllBytes("Assets/Art/RecoveredOriginal/Source/ui_bet_digits_240_original.png")) || source.width!=240 || source.height!=32)
                throw new Exception("Original bet digit cells missing");
            var output=new Color32[atlas.width*atlas.height];
            for(int cell=1;cell<11;cell++) {
                var input=new Color32[28*36];
                Color32[] cleaned=CutCell(source,cell-1);
                for(int y=0;y<32;y++) for(int x=0;x<24;x++) {
                    input[(y+2)*28+x+2]=cleaned[y*24+x];
                }
                var pixels=SmoothArtworkBuild.Scale2x(input,28,36);
                pixels=SmoothArtworkBuild.Scale2x(pixels,56,72);
                pixels=SmoothArtworkBuild.Antialias(pixels,112,144);
                for(int y=0;y<144;y++) Array.Copy(pixels,y*112,output,y*1232+cell*112,112);
            }
            atlas.SetPixels32(output); atlas.Apply();
            Directory.CreateDirectory(Path.GetDirectoryName(Output));
            File.WriteAllBytes(Output,atlas.EncodeToPNG());
            AssetDatabase.ImportAsset(Output,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(Output);
            importer.textureType=TextureImporterType.Default; importer.alphaIsTransparency=true;
            importer.mipmapEnabled=false; importer.filterMode=FilterMode.Bilinear;
            importer.wrapMode=TextureWrapMode.Clamp; importer.textureCompression=TextureImporterCompression.Uncompressed;
            importer.npotScale=TextureImporterNPOTScale.None; importer.maxTextureSize=2048;
            importer.isReadable=true; importer.SaveAndReimport();
            Verify();
        } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(atlas); }
    }
    static Color32[] CutCell(Texture2D source,int digit)
    {
        var pixels=new Color32[24*32];var dark=new bool[pixels.Length];var seen=new bool[pixels.Length];
        for(int y=0;y<32;y++) for(int x=0;x<24;x++) {
            int i=y*24+x;Color32 c=source.GetPixel(digit*24+x,y);
            dark[i]=Math.Max(c.r,Math.Max(c.g,c.b))<=150;
            pixels[i]=Math.Max(c.r,Math.Max(c.g,c.b))<=12?new Color32():c;
        }
        for(int start=0;start<pixels.Length;start++) {
            if(seen[start] || !dark[start]) continue;
            var queue=new Queue<int>();var component=new List<int>();queue.Enqueue(start);seen[start]=true;bool exterior=false;
            while(queue.Count>0) {
                int i=queue.Dequeue(),x=i%24,y=i/24;component.Add(i);
                exterior|=x==0 || x==23 || y==0 || y==31;
                foreach(int n in new[]{x>0?i-1:-1,x<23?i+1:-1,y>0?i-24:-1,y<31?i+24:-1})
                    if(n>=0 && !seen[n] && dark[n]) { seen[n]=true;queue.Enqueue(n); }
            }
            if(exterior || component.Count<4) continue;
            // Hollow the enclosed dark centre, retaining one source pixel of its brown rim.
            foreach(int i in component) if(i%24>0 && i%24<23 && i>=24 && i<24*31 &&
                dark[i-1] && dark[i+1] && dark[i-24] && dark[i+24]) pixels[i]=new Color32();
        }
        return pixels;
    }
    public static void Verify()
    {
        var image=Resources.Load<Texture2D>("SmoothedArtwork/ui_bet_digits_refined");
        if(image==null || image.width!=1232 || image.height!=144) throw new Exception("Refined digit dimensions");
        bool antialias=false,brown=false;
        foreach(Color32 c in image.GetPixels32()) if(c.a>0) {
            if(Math.Max(c.r,Math.Max(c.g,c.b))<=12) throw new Exception("Black fringe in bet digits");
            antialias|=c.a<255; brown|=c.r<130 && c.g<90;
        }
        for(int cell=0;cell<11;cell++) for(int y=0;y<144;y++)
            if(image.GetPixel(cell*112,y).a!=0 || image.GetPixel(cell*112+111,y).a!=0) throw new Exception("Digit gutters bleed");
        if(!antialias || !brown) throw new Exception("Missing smooth coverage or preserved brown border");
        foreach(int[] hole in new[]{new[]{0,11,16},new[]{6,11,19},new[]{8,11,10},new[]{8,11,20},new[]{9,11,10}})
            if(image.GetPixel((hole[0]+1)*112+(hole[1]+2)*4+2,(31-hole[2]+2)*4+2).a>.05f)
                throw new Exception("Enclosed numeral hole was filled: "+hole[0]);
        Debug.Log("REFINED_BET_DIGITS_TESTS_PASSED brown outlines, isolated padded cells, smooth alpha");
    }
}
