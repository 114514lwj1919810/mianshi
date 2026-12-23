import com.local.machineledger.DecodeRules;
import java.math.BigInteger;
import java.util.Random;

public final class DecodeRulesTest {
    private static void check(boolean ok,String why) {if(!ok)throw new AssertionError(why);}
    public static void main(String[] args) {
        check(DecodeRules.number("143-003").equals("143003"),"registration number");
        check(DecodeRules.number("000-021").equals("000021"),"leading zeros");
        check(DecodeRules.cents("-10.50")==-1050,"signed cents");
        check(DecodeRules.cents("92233720368547758.07")==Long.MAX_VALUE,"max cents");
        check(DecodeRules.cents("-92233720368547758.08")==Long.MIN_VALUE,"min cents");
        for(String bad:new String[]{"0.001","1e3","NaN","92233720368547758.08","+1",""}) {
            boolean rejected=false;try{DecodeRules.cents(bad);}catch(Exception e){rejected=true;}check(rejected,"invalid amount "+bad);
        }
        DecodeRules.Input first=new DecodeRules.Input("143003","100000","1234.56","-10.50","7","00001234");
        String code=DecodeRules.decoder(DecodeRules.ANIMAL_V2).code(first);
        check(code.matches("[0-9]{8}"),"eight digits");
        check(!first.identity("animalrace","single",DecodeRules.ANIMAL_V2).equals(first.identity("animalrace","linked",DecodeRules.ANIMAL_V2)),"account isolation");
        Random r=new Random(12070001L);int[] weights={37,17,29,13,97,7};
        for(int i=0;i<10000;i++) {
            long time=r.nextInt()&0xFFFFFFFFL,count=r.nextInt()&0xFFFFFFFFL,nonce=r.nextInt(100000000),total=r.nextLong(),current=r.nextLong();
            DecodeRules.Input p=new DecodeRules.Input("143003",Long.toString(time),DecodeRules.money(total),DecodeRules.money(current),Long.toString(count),String.format(java.util.Locale.US,"%08d",nonce));
            BigInteger expected=BigInteger.valueOf(31415926L);long[] values={time,143003,total,current,count,nonce};
            for(int j=0;j<values.length;j++)expected=expected.add(BigInteger.valueOf(values[j]).multiply(BigInteger.valueOf(weights[j])));
            expected=expected.mod(BigInteger.valueOf(100000000));
            check(Long.parseLong(DecodeRules.decoder(DecodeRules.ANIMAL_V2).code(p))==expected.longValue(),"oracle case "+i);
        }
        System.out.println("PHONE_CORE_PASS 10000 signed-extreme cases, ID normalization, bounds and mode isolation; vector="+code);
    }
}
