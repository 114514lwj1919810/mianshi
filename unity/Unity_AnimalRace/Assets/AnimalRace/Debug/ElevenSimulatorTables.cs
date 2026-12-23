public static class ElevenSimulatorTables
{
    public static readonly string[] Frames=Build();
    private static string[] Build()
    {
        uint[] weights={0,30000,100000,150000,350000,360000,2000,2000,2000,2000,2000};
        var frames=new string[9];
        for(int id=90;id<=98;id++) frames[id-90]="Q:v=1,id="+id+",ver=3,crc="+
            ElevenOutcomeTable.ComputeCrc(id,3,weights)+",w="+string.Join("|",weights);
        return frames;
    }
}

