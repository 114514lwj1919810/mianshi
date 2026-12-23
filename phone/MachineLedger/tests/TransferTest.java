import com.local.machineledger.*;
import org.json.*;
import java.io.*;

public final class TransferTest {
    private static void check(boolean ok,String why){if(!ok)throw new AssertionError(why);}
    private static JSONObject payload() throws Exception {
        DecodeRules.Input p=new DecodeRules.Input("000021","100000","1234.56","-10.50","7","00001234");
        JSONObject g=new JSONObject().put("id","animalrace").put("name","动物竞技").put("decoder",DecodeRules.ANIMAL_V2);
        JSONObject m=new JSONObject().put("game","animalrace").put("number",p.number).put("name","=恶意公式,\"备注\"");
        JSONObject r=new JSONObject().put("id",p.identity("animalrace","single",DecodeRules.ANIMAL_V2)).put("game","animalrace").put("number",p.number).put("mode","single")
            .put("minutes",Long.toString(p.minutes)).put("total",Long.toString(p.total)).put("current",Long.toString(p.current)).put("count",Long.toString(p.count)).put("check_value","00001234")
            .put("decoder",DecodeRules.ANIMAL_V2).put("code",DecodeRules.decoder(DecodeRules.ANIMAL_V2).code(p)).put("created","1800000000000").put("confirmed","0");
        return new JSONObject().put("games",new JSONArray().put(g)).put("machines",new JSONArray().put(m)).put("reports",new JSONArray().put(r));
    }
    private static boolean reject(JSONObject p){try{Transfer.validate(p);return false;}catch(Exception e){return true;}}
    public static void main(String[] args) throws Exception {
        JSONObject source=payload();Transfer.validate(source);
        String file=Transfer.encode(source);JSONObject roundtrip=Transfer.decode(new ByteArrayInputStream(file.getBytes("UTF-8")));
        check(roundtrip.getJSONArray("reports").getJSONObject(0).getString("current").equals("-1050"),"exact negative cents");
        check(roundtrip.getJSONArray("machines").getJSONObject(0).getString("number").equals("000021"),"leading zero transfer");
        JSONObject tampered=new JSONObject(file);tampered.put("payload",tampered.getString("payload")+" ");
        boolean failed=false;try{Transfer.decode(new ByteArrayInputStream(tampered.toString().getBytes("UTF-8")));}catch(Exception e){failed=true;}check(failed,"checksum mismatch rejected");
        JSONObject future=new JSONObject(file).put("schema",99);failed=false;
        try{Transfer.decode(new ByteArrayInputStream(future.toString().getBytes("UTF-8")));}catch(Exception e){failed=true;}check(failed,"future file version rejected");
        JSONObject wrong=payload();wrong.getJSONArray("reports").getJSONObject(0).put("code","00000000");check(reject(wrong),"forged code rejected even with new outer checksum");
        wrong=payload();wrong.getJSONArray("reports").put(wrong.getJSONArray("reports").getJSONObject(0));check(reject(wrong),"duplicate fingerprints rejected inside file");
        wrong=payload();wrong.getJSONArray("machines").getJSONObject(0).put("number","000022");check(reject(wrong),"orphan report rejected");
        wrong=payload();wrong.getJSONArray("reports").getJSONObject(0).put("confirmed","2");check(reject(wrong),"invalid confirmation state rejected");
        String csv=Transfer.csv(source);check(csv.startsWith("\ufeff") && csv.contains("\"'=恶意公式,\"\"备注\"\"\""),"CSV Unicode, quoting and formula protection");
        check(csv.contains("\"'000021\"") && csv.contains("\"-10.50\""),"CSV ID zeros and negative amount");
        System.out.println("PHONE_TRANSFER_PASS JSON roundtrip, signed cents, normalized IDs, tamper/orphan/duplicate/version guards and CSV injection protection");
    }
}
