using System;
using System.Collections.Generic;
using System.Globalization;
using UnityEngine;

public sealed class AttractPresentationState
{
    private readonly Func<float> now;
    private uint sequence;
    private bool received;
    private float deadline;
    public int Phase { get; private set; }
    public int Scene { get; private set; }
    public int Animal { get; private set; }
    public int ContinueSeconds { get { return Mathf.Clamp(Mathf.CeilToInt(deadline-now()),1,10); } }
    public AttractPresentationState(Func<float> clock=null) { now=clock??(()=>Time.unscaledTime); }
    public void Reset() { received=false; sequence=0; Phase=Scene=Animal=0; deadline=0; }
    public bool AcceptsDemo(uint seq) { return Phase==0 && (!received || unchecked((int)(seq-sequence))>=0); }
    public static bool DemoPromptVisible(float seconds) { return ((int)Mathf.Floor(seconds)&1)==0; }
    public bool Process(string raw)
    {
        try {
            if(raw==null || !raw.StartsWith("ATTRACT:",StringComparison.Ordinal)) return false;
            var values=new Dictionary<string,string>();
            foreach(string field in raw.Substring(8).Split(',')) {
                string[] pair=field.Split('='); if(pair.Length!=2 || values.ContainsKey(pair[0])) return false;
                values.Add(pair[0],pair[1]);
            }
            Func<string,int> n=k=>int.Parse(values[k],CultureInfo.InvariantCulture);
            uint seq=uint.Parse(values["s"],CultureInfo.InvariantCulture);
            int phase=n("p"),left=n("left"),scene=n("scene"),animal=n("animal");
            if(values.Count!=6 || n("v")!=1 || seq==0 || phase<0 || phase>2 || left<0 || left>10000 || scene<0 || scene>2) return false;
            if(phase==2 ? animal<1 || animal>6 : scene!=0 || animal!=0 || (phase==0 && left!=0)) return false;
            if(received && unchecked((int)(seq-sequence))<0) return false;
            float expires=now()+left/1000f;
            if(received && seq==sequence) {
                if(phase!=Phase || scene!=Scene || animal!=Animal) return false;
                expires=Mathf.Min(expires,deadline);
            }
            sequence=seq; received=true; Phase=phase; Scene=scene; Animal=animal; deadline=expires;
            return true;
        } catch(FormatException) { return false; }
        catch(OverflowException) { return false; }
        catch(KeyNotFoundException) { return false; }
    }
}
