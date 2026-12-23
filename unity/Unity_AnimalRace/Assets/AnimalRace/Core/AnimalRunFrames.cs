using UnityEngine;

public static class AnimalRunFrames
{
    public const int Count=4;
    public const int IdleSourceRow=0;
    public static int AtStep(int step) { return (step%Count+Count)%Count; }
    public static int SourceRow(int frame) { return AtStep(frame)+1; }
    public static int Sample(float frameClock) { return AtStep(Mathf.FloorToInt(frameClock)); }
}
