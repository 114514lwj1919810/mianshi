package com.local.machineledger;

import org.json.JSONArray;
import org.json.JSONObject;
import java.math.BigDecimal;
import java.math.BigInteger;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;

/** A bounded declarative integer formula, never executable code. */
public final class RuleTemplate {
    public static final String JOKER="fireworks-h-v1";
    public final JSONObject json;
    public RuleTemplate(JSONObject source) throws Exception {
        json=new JSONObject(source.toString());validate();
    }
    public String id(){return json.optString("id");}
    public JSONArray fields(){return json.optJSONArray("fields");}
    public String unit(){return json.optString("unit");}
    private static void require(boolean ok,String text){if(!ok)throw new IllegalArgumentException(text);}
    private static boolean identifier(String s){return s.matches("[a-z][a-z0-9_-]{0,63}");}
    private static BigInteger integer(String s){require(s.matches("-?[0-9]{1,30}"),"规则整数格式或长度错误");return new BigInteger(s);}
    private static void keys(JSONObject o,String allowed) {
        Iterator<String> it=o.keys();while(it.hasNext()){String k=it.next();require(("|"+allowed+"|").contains("|"+k+"|"),"未知规则字段："+k);}
    }
    private void validate() throws Exception {
        keys(json,"format|schema|id|version|name|unit|fields|formula|summary|tests");
        require("machine-decoder-rule".equals(json.getString("format")) && json.getInt("schema")==1,"不支持的规则模板版本");
        require(identifier(id()) && json.getInt("version")>=1,"规则标识或版本错误");
        LedgerStore.text(json.getString("name"),40,"规则名称");LedgerStore.text(json.getString("unit"),8,"账目单位");
        JSONArray fs=json.getJSONArray("fields");require(fs.length()>=1 && fs.length()<=12,"字段数量应为1～12");
        java.util.HashSet<String> names=new java.util.HashSet<String>();
        for(int i=0;i<fs.length();i++) {
            JSONObject f=fs.getJSONObject(i);keys(f,"key|label|scale|min|max|digits");String k=f.getString("key");
            require(identifier(k) && !"number".equals(k) && names.add(k),"字段名无效或重复");
            LedgerStore.text(f.getString("label"),40,"字段标签");int scale=f.getInt("scale"),digits=f.optInt("digits");
            require(scale>=0 && scale<=2 && digits>=0 && digits<=10 && (digits==0 || scale==0),"字段小数位或长度无效");
            BigInteger min=integer(f.getString("min")),max=integer(f.getString("max"));
            require(min.compareTo(max)<=0 && min.compareTo(BigInteger.valueOf(Long.MIN_VALUE))>=0 && max.compareTo(BigInteger.valueOf(Long.MAX_VALUE))<=0,"字段范围超限");
        }
        JSONObject form=json.getJSONObject("formula");keys(form,"finish|modulus|digits|selector|branches");
        require(form.getInt("digits")>=1 && form.getInt("digits")<=10,"解码长度无效");
        BigInteger mod=integer(form.getString("modulus"));
        require(mod.equals(BigInteger.TEN.pow(form.getInt("digits"))),"模数必须等于10的解码长度次方");
        String finish=form.getString("finish");require("modulo".equals(finish)||"trim_right".equals(finish),"不支持的公式收尾方式");
        JSONArray branches=form.getJSONArray("branches");require(branches.length()>=1 && branches.length()<=8,"公式分支数量无效");
        if(form.has("selector")) {
            JSONObject sel=form.getJSONObject("selector");keys(sel,"field|divisor");require(names.contains(sel.getString("field")),"分支字段不存在");
            require(integer(sel.getString("divisor")).signum()>0,"分支除数必须大于0");
        } else require(branches.length()==1,"多分支必须定义选择器");
        java.util.HashSet<String> cases=new java.util.HashSet<String>();
        for(int i=0;i<branches.length();i++) {
            JSONObject b=branches.getJSONObject(i);keys(b,"case|constant|terms");integer(b.getString("constant"));
            if(b.has("case"))require(cases.add(integer(b.getString("case")).toString()),"重复公式分支");
            else require(branches.length()==1,"多分支必须声明case");
            JSONArray terms=b.getJSONArray("terms");require(terms.length()>=1 && terms.length()<=24,"公式项数量无效");
            for(int j=0;j<terms.length();j++) {
                JSONObject t=terms.getJSONObject(j);keys(t,"field|factor|modulus");
                require(names.contains(t.getString("field")) || "number".equals(t.getString("field")),"公式引用不存在的字段");
                integer(t.getString("factor"));if(t.has("modulus"))require(integer(t.getString("modulus")).signum()>0,"项模数必须大于0");
            }
        }
        JSONObject summary=json.getJSONObject("summary");keys(summary,"minutes|total|current|count|check");
        String[] sums={"minutes","total","current","count","check"};
        for(String s:sums){String key=summary.getString(s);require(key.length()==0 || names.contains(key),"账目映射字段不存在");}
        for(String s:new String[]{"total","current"}) {
            JSONObject f=field(summary.getString(s));if(f!=null){
                BigInteger multiplier=BigInteger.TEN.pow(2-f.getInt("scale"));
                require(integer(f.getString("min")).multiply(multiplier).compareTo(BigInteger.valueOf(Long.MIN_VALUE))>=0 && integer(f.getString("max")).multiply(multiplier).compareTo(BigInteger.valueOf(Long.MAX_VALUE))<=0,"账目映射范围超出存储容量");
            }
        }
        for(String s:new String[]{"minutes","count","check"}) {
            JSONObject f=field(summary.getString(s));if(f!=null)require(f.getInt("scale")==0 && integer(f.getString("min")).signum()>=0 && integer(f.getString("max")).compareTo(BigInteger.valueOf(4294967295L))<=0,"时间、次数、校验码映射须为32位非负整数");
        }
        JSONArray tests=json.getJSONArray("tests");require(tests.length()>=2 && tests.length()<=32,"规则至少需要2个测试样例");
        for(int i=0;i<tests.length();i++) {
            JSONObject test=tests.getJSONObject(i);keys(test,"number|values|code");
            require(code(test.getString("number"),test.getJSONObject("values")).equals(test.getString("code")),"规则测试样例未通过："+(i+1));
        }
    }
    public JSONObject field(String key) throws Exception {
        for(int i=0;i<fields().length();i++){JSONObject f=fields().getJSONObject(i);if(f.getString("key").equals(key))return f;}return null;
    }
    public JSONObject normalize(JSONObject input) throws Exception {
        require(input.length()==fields().length(),"上报字段数量不匹配");JSONObject out=new JSONObject();
        for(int i=0;i<fields().length();i++) {
            JSONObject f=fields().getJSONObject(i);String key=f.getString("key"),text=input.getString(key);int scale=f.getInt("scale"),digits=f.optInt("digits");
            require(text.matches("-?[0-9]{1,19}"+(scale==0?"":"(\\.[0-9]{1,"+scale+"})?")),f.getString("label")+"数字格式错误");
            if(digits>0)require(text.matches("[0-9]{"+digits+"}"),f.getString("label")+"须为"+digits+"位数字");
            BigInteger value=new BigDecimal(text).movePointRight(scale).toBigIntegerExact();
            require(value.compareTo(integer(f.getString("min")))>=0 && value.compareTo(integer(f.getString("max")))<=0,f.getString("label")+"超出范围");
            out.put(key,digits>0?text:new BigDecimal(value,scale).toPlainString());
        }return out;
    }
    private BigInteger value(JSONObject values,String field) throws Exception {
        JSONObject f=field(field);return new BigDecimal(values.getString(field)).movePointRight(f.getInt("scale")).toBigIntegerExact();
    }
    public String code(String number,JSONObject input) throws Exception {
        number=DecodeRules.number(number);JSONObject values=normalize(input),form=json.getJSONObject("formula"),chosen=null;
        JSONArray bs=form.getJSONArray("branches");
        if(form.has("selector")) {
            JSONObject sel=form.getJSONObject("selector");BigInteger key=value(values,sel.getString("field")).divide(integer(sel.getString("divisor")));
            for(int i=0;i<bs.length();i++)if(key.equals(integer(bs.getJSONObject(i).getString("case"))))chosen=bs.getJSONObject(i);
            require(chosen!=null,"校验码未匹配任何公式分支");
        } else chosen=bs.getJSONObject(0);
        BigInteger result=integer(chosen.getString("constant"));JSONArray terms=chosen.getJSONArray("terms");
        for(int i=0;i<terms.length();i++) {
            JSONObject t=terms.getJSONObject(i);String k=t.getString("field");BigInteger v="number".equals(k)?new BigInteger(number):value(values,k);
            if(t.has("modulus"))v=v.mod(integer(t.getString("modulus")));
            result=result.add(v.multiply(integer(t.getString("factor"))));
        }
        BigInteger mod=integer(form.getString("modulus"));
        if("modulo".equals(form.getString("finish")))result=result.mod(mod);
        else {require(result.signum()>=0,"公式结果为负，不能截位");while(result.compareTo(mod)>=0)result=result.divide(BigInteger.TEN);}
        return String.format(Locale.US,"%0"+form.getInt("digits")+"d",result);
    }
    public String identity(String game,String number,String mode,JSONObject data) throws Exception {
        return DecodeRules.hash(game+"\n"+DecodeRules.number(number)+"\n"+mode+"\n"+id()+"\n"+canonical(normalize(data)));
    }
    public String summary(JSONObject data,String name) throws Exception {
        String key=json.getJSONObject("summary").getString(name);if(key.length()==0)return "0";
        if("total".equals(name)||"current".equals(name))return Long.toString(DecodeRules.cents(data.getString(key)));
        return value(data,key).toString();
    }
    public static String canonical(Object value) throws Exception {
        if(value instanceof JSONObject) {
            JSONObject obj=(JSONObject)value;List<String> ks=new ArrayList<String>();Iterator<String> it=obj.keys();while(it.hasNext())ks.add(it.next());Collections.sort(ks);
            StringBuilder out=new StringBuilder("{");for(String k:ks){if(out.length()>1)out.append(',');out.append(JSONObject.quote(k)).append(':').append(canonical(obj.get(k)));}return out.append('}').toString();
        }
        if(value instanceof JSONArray){JSONArray a=(JSONArray)value;StringBuilder out=new StringBuilder("[");for(int i=0;i<a.length();i++){if(i>0)out.append(',');out.append(canonical(a.get(i)));}return out.append(']').toString();}
        return value instanceof String?JSONObject.quote((String)value):String.valueOf(value);
    }
}
