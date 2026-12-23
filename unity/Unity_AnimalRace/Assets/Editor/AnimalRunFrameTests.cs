using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using UnityEngine;

public static class AnimalRunFrameTests
{
    static void Check(bool ok,string reason) { if(!ok) throw new Exception("Run frames: "+reason); }
    static object Call(string method,params object[] args)
    { return typeof(RecoveredOriginalAssetProcessor).GetMethod(method,BindingFlags.NonPublic|BindingFlags.Static).Invoke(null,args); }
    static int Field(object bounds,string name) { return (int)bounds.GetType().GetField(name).GetValue(bounds); }
    public static void Run()
    {
        for(int step=0;step<100;step++) {
            int frame=AnimalRunFrames.Sample(step+.25f);
            Check(frame==step%4 && AnimalRunFrames.SourceRow(frame)==1+step%4,"2-3-4-5-2 forward cycle");
            Check(AnimalRunFrames.SourceRow(frame)!=AnimalRunFrames.IdleSourceRow,"Idle is never in the run cycle");
        }
        foreach(string name in new[]{"lion","elephant","gorilla","zebra","giraffe","camel"}) VerifyAnimal(name);
        Debug.Log("ANIMAL_RUN_FRAME_TESTS_PASSED six source sheets: idle row 1, running rows 2-3-4-5, forward wrap, exact pixels");
    }
    static void VerifyAnimal(string name)
    {
        string root="Assets/Art/RecoveredOriginal/";
        var source=new Texture2D(2,2,TextureFormat.RGBA32,false);
        try {
            Check(source.LoadImage(File.ReadAllBytes(root+"Source/animal_"+name+"_sheet.png")),name+" source");
            Color32[] pixels=source.GetPixels32();
            Call("RemoveConnectedBlackBackground",pixels,source.width,source.height);
            Call("RemoveEnclosedBlackRegions",pixels,source.width,source.height);
            var left=new List<object>();
            foreach(object bounds in (IEnumerable)Call("FindComponents",pixels,source.width,source.height))
                if((Field(bounds,"MinX")+Field(bounds,"MaxX"))*.5f<source.width*.5f) left.Add(bounds);
            left.Sort((a,b)=>Field(b,"MaxY").CompareTo(Field(a,"MaxY")));
            Check(left.Count==5,name+" five left-column poses");
            var running=new List<object>(); for(int f=0;f<4;f++) running.Add(left[AnimalRunFrames.SourceRow(f)]);
            VerifyStrip(root+"Processed/Animals/"+name+"_run.png",pixels,source.width,running);
            VerifyStrip(root+"Processed/Animals/"+name+"_idle.png",pixels,source.width,new List<object>{left[0]});
        } finally { UnityEngine.Object.DestroyImmediate(source); }
    }
    static void VerifyStrip(string path,Color32[] source,int sourceWidth,List<object> poses)
    {
        int width=1,height=1;
        foreach(object p in poses) { width=Math.Max(width,Field(p,"MaxX")-Field(p,"MinX")+13); height=Math.Max(height,Field(p,"MaxY")-Field(p,"MinY")+13); }
        var image=new Texture2D(2,2,TextureFormat.RGBA32,false);
        try {
            Check(image.LoadImage(File.ReadAllBytes(path)) && image.width==width*poses.Count && image.height==height,path+" dimensions");
            Color32[] actual=image.GetPixels32(),expected=new Color32[actual.Length];
            for(int f=0;f<poses.Count;f++) {
                object p=poses[f]; int minX=Field(p,"MinX"),minY=Field(p,"MinY"),maxX=Field(p,"MaxX"),maxY=Field(p,"MaxY");
                int ox=f*width+(width-(maxX-minX+1))/2;
                for(int y=minY;y<=maxY;y++) for(int x=minX;x<=maxX;x++)
                    expected[(6+y-minY)*image.width+ox+x-minX]=source[y*sourceWidth+x];
            }
            for(int i=0;i<actual.Length;i++) Check(actual[i].a==expected[i].a && (actual[i].a==0 || actual[i].Equals(expected[i])),path+" pixel "+i);
        } finally { UnityEngine.Object.DestroyImmediate(image); }
    }
}
