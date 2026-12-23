package com.local.machineledger;

import org.json.JSONArray;
import org.json.JSONObject;
import org.json.JSONException;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

public final class Transfer {
    public static final int LIMIT=10*1024*1024;
    private Transfer() { }
    public static String encode(JSONObject payload) throws JSONException {
        String body=payload.toString();JSONObject envelope=new JSONObject();
        envelope.put("format","machine-ledger-offline");envelope.put("schema",payload.has("rules")?2:1);
        envelope.put("exported_at",Long.toString(System.currentTimeMillis()));
        envelope.put("payload",body);envelope.put("sha256",DecodeRules.hash(body));
        return envelope.toString(2);
    }
    public static JSONObject decode(InputStream input) throws Exception {
        JSONObject envelope=readJson(input,LIMIT);
        if(!"machine-ledger-offline".equals(envelope.optString("format")) || (envelope.optInt("schema")!=1 && envelope.optInt("schema")!=2))
            throw new IllegalArgumentException("不是受支持的账本互传文件");
        String body=envelope.getString("payload");
        if(!DecodeRules.hash(body).equals(envelope.getString("sha256"))) throw new IllegalArgumentException("文件校验失败，内容可能损坏");
        JSONObject payload=new JSONObject(body);validate(payload);return payload;
    }
    public static JSONObject readJson(InputStream input,int limit) throws Exception {
        ByteArrayOutputStream output=new ByteArrayOutputStream();byte[] buffer=new byte[8192];int size;
        while((size=input.read(buffer))!=-1) {
            if(output.size()+size>limit) throw new IllegalArgumentException("文件超过允许大小，请缩小范围");
            output.write(buffer,0,size);
        }
        String text=new String(output.toByteArray(),"UTF-8");if(text.startsWith("\ufeff"))text=text.substring(1);
        return new JSONObject(text);
    }
    public static RuleTemplate validateRuleFile(JSONObject file) throws Exception {
        if(!"machine-game-rule".equals(file.getString("format")) || file.getInt("schema")!=1)throw new IllegalArgumentException("不是游戏规则导入文件");
        JSONObject g=file.getJSONObject("game");String id=g.getString("id");
        if(!id.matches("[a-z][a-z0-9_-]{0,31}"))throw new IllegalArgumentException("无效游戏标识");
        LedgerStore.text(g.getString("name"),40,"游戏名称");
        RuleTemplate r=new RuleTemplate(file.getJSONObject("rule"));
        if(DecodeRules.ANIMAL_V2.equals(r.id()) || "unconfigured".equals(r.id()) || !r.id().equals(g.getString("decoder")))throw new IllegalArgumentException("规则标识保留或不匹配");
        return r;
    }
    public static void validate(JSONObject payload) throws JSONException {
        JSONArray games=payload.getJSONArray("games"),machines=payload.getJSONArray("machines"),reports=payload.getJSONArray("reports");
        if(games.length()>200 || machines.length()>10000 || reports.length()>10000) throw new IllegalArgumentException("文件记录过多，请分批导出");
        Map<String,String> rules=new HashMap<String,String>();Set<String> ms=new HashSet<String>(),ids=new HashSet<String>();
        Map<String,RuleTemplate> templates=new HashMap<String,RuleTemplate>();
        JSONArray definitions=payload.optJSONArray("rules");
        if(definitions!=null){
            if(definitions.length()>400)throw new IllegalArgumentException("规则数量过多");
            try{for(int i=0;i<definitions.length();i++){
                RuleTemplate t=new RuleTemplate(definitions.getJSONObject(i));
                if(templates.containsKey(t.id()) || DecodeRules.ANIMAL_V2.equals(t.id()) || "unconfigured".equals(t.id()))throw new IllegalArgumentException("规则重复或使用保留标识");templates.put(t.id(),t);
            }}catch(JSONException e){throw e;}catch(Exception e){throw new IllegalArgumentException(e.getMessage(),e);}
        }
        for(int i=0;i<games.length();i++) {
            JSONObject g=games.getJSONObject(i);String id=g.getString("id"),rule=g.getString("decoder");
            if(!id.matches("[a-z][a-z0-9_-]{0,31}") || rules.containsKey(id)) throw new IllegalArgumentException("游戏标识无效或重复");
            LedgerStore.text(g.getString("name"),40,"游戏名称");
            if(!rule.equals("unconfigured") && !rule.equals(DecodeRules.ANIMAL_V2) && !templates.containsKey(rule)) throw new IllegalArgumentException("缺少游戏解码规则");
            rules.put(id,rule);
        }
        for(int i=0;i<machines.length();i++) {
            JSONObject m=machines.getJSONObject(i);String g=m.getString("game"),n=m.getString("number");
            if(!rules.containsKey(g) || !DecodeRules.number(n).equals(n) || !ms.add(LedgerStore.key(g,n))) throw new IllegalArgumentException("机台数据无效或重复");
            LedgerStore.text(m.getString("name"),60,"机台备注");
        }
        for(int i=0;i<reports.length();i++) {
            JSONObject r=reports.getJSONObject(i);String g=r.getString("game"),n=r.getString("number"),mode=r.getString("mode"),rule=r.getString("decoder");
            if(!ms.contains(LedgerStore.key(g,n)) || !(mode.equals("single") || mode.equals("linked")))
                throw new IllegalArgumentException("报账归属或解码规则不匹配");
            String identity,code;
            if(DecodeRules.ANIMAL_V2.equals(rule)) {
                if(r.optString("data").length()>0)throw new IllegalArgumentException("跑马旧版记录不能带自定义数据");
                DecodeRules.Input p=LedgerStore.input(r);identity=p.identity(g,mode,rule);code=DecodeRules.decoder(rule).code(p);
            }else {
                RuleTemplate t=templates.get(rule);if(t==null)throw new IllegalArgumentException("缺少记录的历史解码规则");
                try{
                    JSONObject values=t.normalize(new JSONObject(r.getString("data")));identity=t.identity(g,n,mode,values);code=t.code(n,values);
                    for(String k:new String[]{"minutes","total","current","count"})if(!t.summary(values,k).equals(r.getString(k)))throw new IllegalArgumentException("报账摘要与原始数据不匹配");
                    if(!t.summary(values,"check").equals(r.getString("check_value")))throw new IllegalArgumentException("校验码摘要不匹配");
                }catch(JSONException e){throw e;}catch(Exception e){throw new IllegalArgumentException(e.getMessage(),e);}
            }
            if(!identity.equals(r.getString("id")) || !ids.add(identity) || !code.equals(r.getString("code")))
                throw new IllegalArgumentException("报账记录指纹或解码值不匹配");
            String created=r.getString("created");
            if(!created.matches("[0-9]{1,16}") || Long.parseLong(created)<0 || (r.getInt("confirmed")!=0 && r.getInt("confirmed")!=1))
                throw new IllegalArgumentException("记录时间或确认状态不正确");
        }
    }
    public static String csv(JSONObject payload) throws JSONException {
        StringBuilder out=new StringBuilder("\ufeff游戏,机台号,机台备注,模式,时间(分钟),总账或利润,当期账或利润,设备报账次数,校验码,解码值,状态,录入时间(毫秒),单位,规则,原始数据\r\n");
        JSONArray games=payload.getJSONArray("games"),machines=payload.getJSONArray("machines"),reports=payload.getJSONArray("reports");
        Map<String,String> names=new HashMap<String,String>(),labels=new HashMap<String,String>();
        for(int i=0;i<games.length();i++) {JSONObject g=games.getJSONObject(i);names.put(g.getString("id"),g.getString("name"));}
        for(int i=0;i<machines.length();i++) {JSONObject m=machines.getJSONObject(i);labels.put(LedgerStore.key(m.getString("game"),m.getString("number")),m.getString("name"));}
        for(int i=0;i<reports.length();i++) {
            JSONObject r=reports.getJSONObject(i);String unit="币";JSONArray rs=payload.optJSONArray("rules");
            if(rs!=null)for(int j=0;j<rs.length();j++)if(rs.getJSONObject(j).getString("id").equals(r.getString("decoder")))unit=rs.getJSONObject(j).getString("unit");
            String[] cells={names.get(r.getString("game")),"'"+r.getString("number"),labels.get(LedgerStore.key(r.getString("game"),r.getString("number"))),
                r.getString("mode").equals("single")?"单机":"联机",r.getString("minutes"),DecodeRules.money(Long.parseLong(r.getString("total"))),DecodeRules.money(Long.parseLong(r.getString("current"))),r.getString("count"),
                "'"+r.getString("check_value"),"'"+r.getString("code"),r.getInt("confirmed")==1?"已确认":"待确认",r.getString("created"),unit,r.getString("decoder"),r.optString("data")};
            for(int j=0;j<cells.length;j++) {
                if(j>0) out.append(',');String cell=cells[j]==null?"":cells[j];
                if((j==0 || j==2 || j>=12) && (cell.matches("(?s)^[\\s\\uFEFF]*[=+@\\-].*") || cell.startsWith("\t") || cell.startsWith("\r") || cell.startsWith("\n"))) cell="'"+cell;
                out.append('"').append(cell.replace("\"","\"\"")).append('"');
            }
            out.append("\r\n");
        }
        return out.toString();
    }
}
