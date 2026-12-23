public static class RunBodyAlignment
{
    public static float Offset(float[] tops,int animalId,int frame)
    {
        int start=(animalId-1)*4;
        if(tops==null || start<0 || start+3>=tops.Length) return 0f;
        float mean=(tops[start]+tops[start+1]+tops[start+2]+tops[start+3])*.25f;
        return mean-tops[start+((frame%4+4)%4)];
    }
}
