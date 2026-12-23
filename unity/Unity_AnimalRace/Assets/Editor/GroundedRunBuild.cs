using System;
using System.IO;
using System.Collections.Generic;
using UnityEditor;
using UnityEngine;

public static class GroundedRunBuild
{
    private static readonly string[] Animals={"lion","elephant","gorilla","zebra","giraffe","camel"};
    private static Texture2D Read(string path)
    {
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        if(!image.LoadImage(File.ReadAllBytes(path))) throw new Exception("Invalid runner image: "+path);
        return image;
    }
    public static bool IsShadow(Color32 c)
    {
        return Math.Abs(c.r-116)<=2 && Math.Abs(c.g-110)<=2 && Math.Abs(c.b-96)<=2;
    }
    public static bool[] BuildShadowMask(Color32[] pixels,int width,int height,int columns,int rows)
    {
        var mask=new bool[pixels.Length]; var seen=new bool[pixels.Length];
        int cw=width/columns,ch=height/rows;
        for(int row=0;row<rows;row++) for(int column=0;column<columns;column++) {
            int left=column*cw,bottom=row*ch,right=left+cw,top=bottom+ch*35/100;
            for(int y=bottom;y<top;y++) for(int x=left;x<right;x++) {
                int seed=y*width+x;
                if(seen[seed] || pixels[seed].a==0 || !IsShadow(pixels[seed])) continue;
                var pending=new Queue<int>(); var component=new List<int>();
                int minX=x,maxX=x,minY=y,maxY=y;
                seen[seed]=true; pending.Enqueue(seed);
                while(pending.Count>0) {
                    int index=pending.Dequeue(),px=index%width,py=index/width;
                    component.Add(index); minX=Math.Min(minX,px);maxX=Math.Max(maxX,px);minY=Math.Min(minY,py);maxY=Math.Max(maxY,py);
                    for(int d=0;d<4;d++) {
                        int nx=px+(d==0?-1:d==1?1:0),ny=py+(d==2?-1:d==3?1:0);
                        if(nx<left || nx>=right || ny<bottom || ny>=top) continue;
                        int next=ny*width+nx;
                        if(!seen[next] && pixels[next].a>0 && IsShadow(pixels[next])) { seen[next]=true;pending.Enqueue(next); }
                    }
                }
                int w=maxX-minX+1,h=maxY-minY+1;
                // Only a wide, shallow patch close to the feet is a ground shadow.
                // Similar gray/brown body paint must never become a cutout mask.
                if(component.Count<20 || w<cw*.18f || h>ch*.12f || w<h*2.5f || minY-bottom>ch*.12f) continue;
                foreach(int index in component) mask[index]=true;
            }
        }
        return mask;
    }
    private static int RemoveShadows(Texture2D image,int columns,int rows)
    {
        var pixels=image.GetPixels32(); var mask=BuildShadowMask(pixels,image.width,image.height,columns,rows);
        int removed=0;
        for(int i=0;i<pixels.Length;i++) if(mask[i]) { pixels[i]=new Color32(0,0,0,0);removed++; }
        image.SetPixels32(pixels); image.Apply();return removed;
    }
    public static void Prepare(AnimalRaceUI ui)
    {
        const string output="Assets/Art/GroundedRun";
        Directory.CreateDirectory(output);
        ui.groundedRunArtwork=new Texture2D[6];
        ui.groundedIdleArtwork=new Texture2D[6]; ui.groundedActionArtwork=new Texture2D[6];
        for(int animal=0;animal<6;animal++) {
            ui.groundedIdleArtwork[animal]=PrepareSheet(Animals[animal],"idle",1);
            ui.groundedActionArtwork[animal]=PrepareSheet(Animals[animal],"actions",3);
            var source=Read("Assets/Resources/SmoothedArtwork/"+Animals[animal]+"_run.png");
            try {
                int removed=RemoveShadows(source,4,1);
                string path=output+"/"+Animals[animal]+"_grounded.png";
                File.WriteAllBytes(path,source.EncodeToPNG());
                AssetDatabase.ImportAsset(path,ImportAssetOptions.ForceSynchronousImport);
                var importer=(TextureImporter)AssetImporter.GetAtPath(path);
                importer.textureType=TextureImporterType.Default; importer.alphaIsTransparency=true;
                importer.npotScale=TextureImporterNPOTScale.None; importer.mipmapEnabled=false;
                importer.filterMode=FilterMode.Bilinear; importer.wrapMode=TextureWrapMode.Clamp;
                importer.textureCompression=TextureImporterCompression.Uncompressed;
                importer.maxTextureSize=4096; importer.isReadable=true; importer.SaveAndReimport();
                ui.groundedRunArtwork[animal]=AssetDatabase.LoadAssetAtPath<Texture2D>(path);
                if(removed<20) throw new Exception("Missing baked shadow: "+Animals[animal]);
            } finally { UnityEngine.Object.DestroyImmediate(source); }
        }
        var run=Read(AssetDatabase.GetAssetPath(ui.animalRunSheets[4]));
        var idle=Read(AssetDatabase.GetAssetPath(ui.animalIdleSheets[4]));
        try {
            float mean=0f; for(int f=0;f<4;f++) mean+=SteadyArtworkBuild.MeasureTop(run,f,4)*.25f;
            float idleTop=SteadyArtworkBuild.MeasureTop(idle,0,1);
            ui.giraffeRunHeightOffset=1f-idle.height/(float)run.height+idleTop*idle.height/run.height-mean;
            if(Mathf.Abs(ui.giraffeRunHeightOffset)>.25f) throw new Exception("Giraffe anchor correction too large");
            Debug.Log("GIRAFFE_RUN_HEIGHT_OFFSET="+ui.giraffeRunHeightOffset);
        } finally { UnityEngine.Object.DestroyImmediate(run); UnityEngine.Object.DestroyImmediate(idle); }
    }
    private static Texture2D PrepareSheet(string animal,string kind,int rows)
    {
        var image=Read("Assets/Resources/SmoothedArtwork/"+animal+"_"+kind+".png");
        try {
            RemoveShadows(image,rows==1?1:2,rows);
            string path="Assets/Art/GroundedRun/"+animal+"_"+kind+"_grounded.png";
            File.WriteAllBytes(path,image.EncodeToPNG());
            AssetDatabase.ImportAsset(path,ImportAssetOptions.ForceSynchronousImport);
            var importer=(TextureImporter)AssetImporter.GetAtPath(path);
            importer.textureType=TextureImporterType.Default; importer.alphaIsTransparency=true;
            importer.npotScale=TextureImporterNPOTScale.None; importer.mipmapEnabled=false;
            importer.filterMode=FilterMode.Bilinear; importer.wrapMode=TextureWrapMode.Clamp;
            importer.textureCompression=TextureImporterCompression.Uncompressed;
            importer.maxTextureSize=4096; importer.isReadable=true; importer.SaveAndReimport();
            return AssetDatabase.LoadAssetAtPath<Texture2D>(path);
        } finally { UnityEngine.Object.DestroyImmediate(image); }
    }
}
