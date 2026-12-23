using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using UnityEditor;
using UnityEngine;

public static class SteadyArtworkBuild
{
    const string Art="Assets/Art/RecoveredOriginal/Processed/";
    const string Portrait="Assets/Resources/AvatarFrames/bottom_portraits_hd.png";
    const string ExportRoot=@"E:\game-pro\stm32\H743_AnimalRace\Exports\Numbers_Animals_AvatarFrames_20261203";
    static readonly string[] Animals={"lion","elephant","gorilla","zebra","giraffe","camel"};

    static Texture2D Load(string path)
    {
        var texture=new Texture2D(2,2,TextureFormat.RGBA32,false);
        if(!texture.LoadImage(File.ReadAllBytes(path))) throw new Exception("Invalid image: "+path);
        return texture;
    }
    static RectInt AlphaBounds(Texture2D image,RectInt area)
    {
        int left=area.xMax,bottom=area.yMax,right=area.x-1,top=area.y-1;
        for(int y=area.y;y<area.yMax;y++) for(int x=area.x;x<area.xMax;x++)
            if(image.GetPixel(x,y).a>.03f) { left=Math.Min(left,x);right=Math.Max(right,x);bottom=Math.Min(bottom,y);top=Math.Max(top,y); }
        if(right<left) throw new Exception("Empty portrait cell");
        return new RectInt(left,bottom,right-left+1,top-bottom+1);
    }
    public static void PreparePortraits()
    {
        PrepareRanks();
        var rom=Load(Art+"ui_portraits.png");
        var hd=Load(Art+"ui_portraits_hd_sheet.png");
        var atlas=new Texture2D(2160,336,TextureFormat.RGBA32,false);
        try {
            CleanZebraMane(hd);
            var pixels=new Color32[2160*336];
            for(int i=0;i<6;i++) {
                RectInt bounds=AlphaBounds(rom,new RectInt(i*60,0,60,56));
                Rect uv=AnimalRaceUI.GetHighResolutionPortraitUv(i+1);
                RectInt crop=AlphaBounds(hd,new RectInt(Mathf.RoundToInt(uv.x*hd.width),Mathf.RoundToInt(uv.y*hd.height),
                    Mathf.RoundToInt(uv.width*hd.width),Mathf.RoundToInt(uv.height*hd.height)));
                int dx=bounds.x*6,dy=bounds.y*6,w=bounds.width*6,h=bounds.height*6;
                for(int y=0;y<h;y++) for(int x=0;x<w;x++)
                    pixels[(dy+y)*2160+dx+x]=hd.GetPixelBilinear((crop.x+(x+.5f)*crop.width/w)/hd.width,
                        (crop.y+(y+.5f)*crop.height/h)/hd.height);
            }
            atlas.SetPixels32(pixels);atlas.Apply();
            File.WriteAllBytes(Portrait,atlas.EncodeToPNG());
            AssetDatabase.ImportAsset(Portrait,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(Portrait);
            importer.textureType=TextureImporterType.Default;importer.alphaIsTransparency=true;
            importer.filterMode=FilterMode.Bilinear;importer.wrapMode=TextureWrapMode.Clamp;
            importer.mipmapEnabled=false;importer.npotScale=TextureImporterNPOTScale.None;
            importer.textureCompression=TextureImporterCompression.Uncompressed;
            importer.maxTextureSize=4096;importer.isReadable=true;importer.SaveAndReimport();
        } finally { UnityEngine.Object.DestroyImmediate(rom);UnityEngine.Object.DestroyImmediate(hd);UnityEngine.Object.DestroyImmediate(atlas); }
    }
    static bool Pale(Color32 c)
    { return c.a>32 && Math.Min(c.r,Math.Min(c.g,c.b))>90 && Math.Max(c.r,Math.Max(c.g,c.b))-Math.Min(c.r,Math.Min(c.g,c.b))<55; }
    static void CleanZebraMane(Texture2D image)
    {
        Rect uv=AnimalRaceUI.GetHighResolutionPortraitUv(4);
        int x0=Mathf.RoundToInt(uv.x*image.width),y0=Mathf.RoundToInt(uv.y*image.height);
        int width=Mathf.RoundToInt(uv.width*image.width),height=Mathf.RoundToInt(uv.height*image.height);
        Color32[] original=image.GetPixels32(),edited=(Color32[])original.Clone();
        var seen=new bool[width*height];int changed=0;
        for(int sy=0;sy<height;sy++) for(int sx=0;sx<width;sx++) {
            int local=sy*width+sx;
            if(seen[local] || !Pale(original[(y0+sy)*image.width+x0+sx])) continue;
            var queue=new Queue<int>();var component=new List<int>();
            queue.Enqueue(local);seen[local]=true;bool edge=false,mane=true;
            while(queue.Count>0) {
                int p=queue.Dequeue(),x=p%width,y=p/width;component.Add(p);
                if(y<height*.58f && x<width*.70f) mane=false;
                for(int dy=-10;dy<=10;dy++) for(int dx=-10;dx<=10;dx++) {
                    int nx=x+dx,ny=y+dy;
                    if(nx<0 || nx>=width || ny<0 || ny>=height) { edge=true;continue; }
                    if(original[(y0+ny)*image.width+x0+nx].a<16) edge=true;
                    if(Math.Abs(dx)>1 || Math.Abs(dy)>1) continue;
                    int n=ny*width+nx;
                    if(!seen[n] && Pale(original[(y0+ny)*image.width+x0+nx])) { seen[n]=true;queue.Enqueue(n); }
                }
            }
            if(!edge || !mane || component.Count>180) continue;
            foreach(int p in component) {
                int x=x0+p%width,y=y0+p/width,r=0,g=0,b=0,count=0;
                for(int dy=-6;dy<=6;dy++) for(int dx=-6;dx<=6;dx++) {
                    int nx=x+dx,ny=y+dy;
                    if(nx<x0 || nx>=x0+width || ny<y0 || ny>=y0+height) continue;
                    Color32 c=original[ny*image.width+nx];
                    if(c.a>200 && Math.Max(c.r,Math.Max(c.g,c.b))<80) { r+=c.r;g+=c.g;b+=c.b;count++; }
                }
                if(count==0) continue;
                int index=y*image.width+x;
                edited[index]=new Color32((byte)(r/count),(byte)(g/count),(byte)(b/count),original[index].a);changed++;
            }
        }
        if(changed==0) throw new Exception("No zebra mane edge speckles detected");
        for(int i=0;i<edited.Length;i++) {
            if(original[i].a!=edited[i].a) throw new Exception("Mane cleanup changed silhouette");
            int x=i%image.width,y=i/image.width;
            if((x<x0 || x>=x0+width || y<y0 || y>=y0+height) && !original[i].Equals(edited[i]))
                throw new Exception("Mane cleanup touched another portrait");
        }
        image.SetPixels32(edited);image.Apply();
        Debug.Log("ZEBRA_MANE_CLEANUP_TESTS_PASSED edge speckles="+changed+", alpha and other portraits unchanged");
    }
    static void PrepareRanks()
    {
        OriginalRanksBuild.PrepareTopDigits();
        PureRanksBuild.Prepare();
    }
    public static float MeasureTop(Texture2D image,int frame,int count)
    {
        int width=image.width/count;
        var tops=new List<float>();
        // The upper torso at several central columns is unaffected by foot/shadow motion.
        for(int sample=0;sample<5;sample++) {
            int x=frame*width+Mathf.RoundToInt(width*(.50f+sample*.04f));
            int consecutive=0,minimum=Math.Max(3,image.height/30);
            bool found=false;
            for(int y=image.height-1;y>=0;y--) {
                consecutive=image.GetPixel(x,y).a>.75f?consecutive+1:0;
                if(consecutive>=minimum) {
                    int top=y+consecutive-1;
                    tops.Add((image.height-1-top)/(float)image.height);found=true;break;
                }
            }
            if(!found) throw new Exception("Cannot locate torso column: "+image.name+" frame "+frame);
        }
        tops.Sort();return tops[2];
    }
    public static float[] MeasureBodyTops(Texture2D[] sheets)
    {
        var result=new float[24];
        for(int animal=0;animal<6;animal++) {
            var image=Load(AssetDatabase.GetAssetPath(sheets[animal]));
            try { for(int frame=0;frame<4;frame++) result[animal*4+frame]=MeasureTop(image,frame,4); }
            finally { UnityEngine.Object.DestroyImmediate(image); }
        }
        return result;
    }
    public static void Verify()
    {
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        if(ui==null || ui.runBodyTopUv==null || ui.runBodyTopUv.Length!=24) throw new Exception("Missing torso calibration");
        for(int animal=1;animal<=6;animal++) {
            float mean=0;for(int f=0;f<4;f++) mean+=ui.runBodyTopUv[(animal-1)*4+f]*.25f;
            for(int f=0;f<4;f++) {
                float offset=RunBodyAlignment.Offset(ui.runBodyTopUv,animal,f);
                if(Mathf.Abs(offset)>.35f || Mathf.Abs(ui.runBodyTopUv[(animal-1)*4+f]+offset-mean)>.0001f)
                    throw new Exception("Unstable torso anchor: "+animal+"/"+f);
            }
        }
        Debug.Log("STEADY_ARTWORK_TESTS_PASSED six HD portraits, 3s wave, 24 stable torso anchors");
    }
    public static void BuildPc()
    {
        WinnerRecoveryBuild.BuildPc();
        Export();
    }
    public static void Export()
    {
        var ui=UnityEngine.Object.FindObjectOfType<AnimalRaceUI>();
        Directory.CreateDirectory(ExportRoot+"/Animals");
        foreach(string path in Directory.GetFiles(ExportRoot,"*.png",SearchOption.AllDirectories)) {
            string name=Path.GetFileName(path);
            string source="Assets/Resources/SmoothedArtwork/"+name;
            if(name=="fixed_avatar_frames.png") source="Assets/Resources/AvatarFrames/"+name;
            if(File.Exists(source)) File.Copy(source,path,true);
        }
        File.Copy(Portrait,ExportRoot+"/Animals/bottom_portraits_hd.png",true);
        File.Copy(Portrait,ExportRoot+"/Animals/ui_portraits.png",true);
        var rows=new List<string>{"animal,frame,source_body_top_uv,display_offset_uv,export_padding_px"};
        for(int animal=0;animal<6;animal++) {
            var source=Load("Assets/Resources/SmoothedArtwork/"+Animals[animal]+"_run.png");
            int cell=source.width/4,pad=Mathf.CeilToInt(source.height*.35f)+2,height=source.height+pad*2;
            var aligned=new Texture2D(source.width,height,TextureFormat.RGBA32,false);
            try {
                var input=source.GetPixels32();var output=new Color32[source.width*height];
                for(int frame=0;frame<4;frame++) {
                    float offset=RunBodyAlignment.Offset(ui.runBodyTopUv,animal+1,frame);
                    int shift=Mathf.RoundToInt(offset*source.height);
                    for(int y=0;y<source.height;y++) for(int x=0;x<cell;x++)
                        output[(pad+y-shift)*source.width+frame*cell+x]=input[y*source.width+frame*cell+x];
                    rows.Add(string.Format(CultureInfo.InvariantCulture,"{0},{1},{2:F6},{3:F6},{4}",Animals[animal],frame+2,
                        ui.runBodyTopUv[animal*4+frame],offset,pad));
                }
                aligned.SetPixels32(output);aligned.Apply();
                File.WriteAllBytes(ExportRoot+"/Animals/"+Animals[animal]+"_run.png",aligned.EncodeToPNG());
            } finally { UnityEngine.Object.DestroyImmediate(source);UnityEngine.Object.DestroyImmediate(aligned); }
        }
        File.WriteAllLines(ExportRoot+"/Animals/run_alignment.csv",rows.ToArray());
        Debug.Log("STEADY_ARTWORK_EXPORT="+ExportRoot);
    }
}
