using System.Globalization;

// Cosmetic only: never used to calculate locked BONUS or an award.
public static class BonusPreview
{
    private static uint Mix(uint value)
    {
        unchecked {
            value^=value>>16; value*=0x7feb352dU;
            value^=value>>15; value*=0x846ca68bU;
            return value^(value>>16);
        }
    }

    public static int Tick(uint round,int milliseconds)
    {
        int safe=System.Math.Max(0,milliseconds);
        int second=safe/1000;
        uint key=unchecked(round^(uint)second*0x9e3779b9U);
        int split=350+(int)(Mix(key)%301U);
        return second*2+(safe%1000>=split?1:0);
    }

    public static string Digits(uint round,int tick)
    {
        uint key=unchecked(round^(uint)tick*0x9e3779b9U^0xb07a5e13U);
        uint value=Mix(key);
        string prefix=Mix(value^0x61c88647U)%5U==0U?"01":"00";
        return prefix+(value%10000U).ToString("D4",CultureInfo.InvariantCulture);
    }

    public static string Sample(uint round,int milliseconds)
    {
        return Digits(round,Tick(round,milliseconds));
    }
}
