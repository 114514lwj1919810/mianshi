import com.local.machineledger.*;
import org.json.*;
import java.io.*;
import java.math.BigInteger;
import java.util.Random;

public final class RuleTemplateTest {
    private static void check(boolean ok,String why){if(!ok)throw new AssertionError(why);}
    private static JSONObject read(String path)throws Exception{InputStream in=new FileInputStream(path);try{return Transfer.readJson(in,65536);}finally{in.close();}}
    private static void reject(JSONObject rule){try{new RuleTemplate(rule);throw new AssertionError("accepted bad rule");}catch(IllegalArgumentException e){}catch(Exception e){}}
    public static void main(String[] args)throws Exception{
        JSONObject source=read(args[0]);RuleTemplate r=new RuleTemplate(source);
        Random random=new Random(12140001);
        for(int i=0;i<12000;i++){
            long minutes=random.nextInt(100000000),in=random.nextInt(100000000),out=random.nextInt(100000000),count=random.nextInt(100000000),profit=random.nextInt(109999999)-9999999;
            int branch=i%3;long check=(branch+1)*10000000L+random.nextInt(10000000);
            JSONObject values=new JSONObject().put("minutes",Long.toString(minutes)).put("coin_in",Long.toString(in)).put("coin_out",Long.toString(out)).put("profit",Long.toString(profit)).put("count",Long.toString(count)).put("check",Long.toString(check));
            long[] weights=branch==0?new long[]{37,17,29,13,97,7}:branch==1?new long[]{61,43,11,19,131,3}:new long[]{23,71,53,31,173,9};
            long expected=new long[]{31415926,27182818,16180339}[branch];long[] nums={minutes,in,out,(profit%100000000+100000000)%100000000,count,check};
            for(int j=0;j<6;j++)expected+=weights[j]*nums[j];while(expected>=100000000)expected/=10;
            check(r.code("143003",values).equals(String.format(java.util.Locale.US,"%08d",expected)),"firmware branch comparison");
        }
        JSONObject example=read(args[1]);Transfer.validateRuleFile(example);
        JSONObject bad=new JSONObject(source.toString());bad.getJSONObject("formula").put("finish","eval");reject(bad);
        bad=new JSONObject(source.toString());bad.put("script","alert(1)");reject(bad);
        bad=new JSONObject(source.toString());bad.getJSONArray("tests").getJSONObject(0).put("code","00000000");reject(bad);
        bad=new JSONObject(source.toString());bad.getJSONObject("formula").getJSONObject("selector").put("divisor","0");reject(bad);
        bad=new JSONObject(source.toString());bad.getJSONArray("fields").getJSONObject(0).put("min","-9223372036854775809");reject(bad);
        bad=new JSONObject(source.toString());bad.getJSONArray("fields").getJSONObject(1).put("key","minutes");reject(bad);
        check(RuleTemplate.canonical(source).equals(RuleTemplate.canonical(new JSONObject(source.toString()))),"canonical stability");
        RuleTemplate t=Transfer.validateRuleFile(example);JSONObject values=example.getJSONObject("rule").getJSONArray("tests").getJSONObject(1).getJSONObject("values");
        String g="examplegame",n="1",mode="single";JSONObject row=new JSONObject().put("id",t.identity(g,n,mode,values)).put("game",g).put("number",n).put("mode",mode).put("decoder",t.id()).put("data",values.toString()).put("code",t.code(n,values)).put("created","1800000000000").put("confirmed","0");
        for(String key:new String[]{"minutes","total","current","count"})row.put(key,t.summary(values,key));row.put("check_value",t.summary(values,"check"));
        JSONObject payload=new JSONObject().put("games",new JSONArray().put(example.getJSONObject("game"))).put("machines",new JSONArray().put(new JSONObject().put("game",g).put("number",n).put("name","测试机台"))).put("reports",new JSONArray().put(row)).put("rules",new JSONArray().put(t.json));
        Transfer.validate(payload);Transfer.decode(new ByteArrayInputStream(Transfer.encode(payload).getBytes("UTF-8")));
        check(Transfer.csv(payload).contains("example-linear-v1"),"custom CSV");
        row.put("total","123");boolean failed=false;try{Transfer.validate(payload);}catch(Exception e){failed=true;}check(failed,"tampered summary");
        System.out.println("PHONE_RULE_TEMPLATE_PASS: 12000 firmware comparisons, 3 branches, negative profit, template vectors, schema guards, custom transfer");
    }
}
