package com.local.machineledger;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;
import java.util.ArrayList;
import java.util.List;

public final class LedgerStore extends SQLiteOpenHelper {
    private final Context context;
    public LedgerStore(Context context) { this(context,"ledger.db"); }
    public LedgerStore(Context context,String name) { super(context,safeName(name),null,2);this.context=context.getApplicationContext(); setWriteAheadLoggingEnabled(true); }
    private static String safeName(String name) {
        if(!name.matches("[a-z0-9_]+\\.db"))throw new IllegalArgumentException("无效的数据库名称");return name;
    }
    @Override public void onConfigure(SQLiteDatabase db) { db.setForeignKeyConstraintsEnabled(true); }
    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE games(id TEXT PRIMARY KEY,name TEXT NOT NULL,decoder TEXT NOT NULL)");
        db.execSQL("CREATE TABLE machines(game TEXT NOT NULL,number TEXT NOT NULL,name TEXT NOT NULL,PRIMARY KEY(game,number),FOREIGN KEY(game) REFERENCES games(id))");
        db.execSQL("CREATE TABLE reports(id TEXT PRIMARY KEY,game TEXT NOT NULL,number TEXT NOT NULL,mode TEXT NOT NULL,minutes TEXT NOT NULL,total TEXT NOT NULL,current TEXT NOT NULL,count TEXT NOT NULL,check_value TEXT NOT NULL,decoder TEXT NOT NULL,code TEXT NOT NULL,created TEXT NOT NULL,confirmed INTEGER NOT NULL DEFAULT 0,FOREIGN KEY(game,number) REFERENCES machines(game,number))");
        db.execSQL("CREATE INDEX report_machine ON reports(game,number,mode,created)");
        db.execSQL("INSERT INTO games VALUES('animalrace','动物竞技','animal-report-v2')");
        db.execSQL("INSERT INTO games VALUES('joker','烟花庆典','fireworks-h-v1')");
        createRules(db);
    }
    @Override public void onUpgrade(SQLiteDatabase db,int oldVersion,int newVersion) {
        if(oldVersion==1 && newVersion==2){
            createRules(db);
            db.execSQL("UPDATE games SET name='烟花庆典' WHERE id='joker' AND name='元气小丑'");
            db.execSQL("UPDATE games SET decoder='fireworks-h-v1' WHERE id='joker' AND decoder='unconfigured'");
        }else throw new IllegalStateException("不支持的数据库版本");
    }
    private void createRules(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE rules(id TEXT PRIMARY KEY,definition TEXT NOT NULL)");
        db.execSQL("ALTER TABLE reports ADD COLUMN data TEXT NOT NULL DEFAULT ''");
        try {
            java.io.InputStream in=context.getAssets().open("fireworks-rule.json");
            JSONObject data;try{data=Transfer.readJson(in,65536);}finally{in.close();}
            RuleTemplate rule=new RuleTemplate(data);ContentValues v=new ContentValues();v.put("id",rule.id());v.put("definition",rule.json.toString());db.insertOrThrow("rules",null,v);
        }catch(Exception e){throw new IllegalStateException("内置烟花庆典规则无效",e);}
    }
    public RuleTemplate rule(String id) {
        JSONObject r=one(rows("SELECT * FROM rules WHERE id=?",id));
        try{return r==null?null:new RuleTemplate(new JSONObject(r.getString("definition")));}catch(Exception e){throw new IllegalStateException(e);}
    }
    public String unit(String decoder){RuleTemplate r=rule(decoder);return r==null?"币":r.unit();}
    public synchronized void renameGame(String id,String name){text(name,40,"游戏名称");ContentValues v=new ContentValues();v.put("name",name.trim());getWritableDatabase().update("games",v,"id=?",new String[]{id});}
    public synchronized void deleteReport(String id){getWritableDatabase().delete("reports","id=?",new String[]{id});}
    public synchronized void deleteMachine(String game,String number){
        SQLiteDatabase db=getWritableDatabase();db.beginTransaction();try{
            db.delete("reports","game=? AND number=?",new String[]{game,number});db.delete("machines","game=? AND number=?",new String[]{game,number});db.setTransactionSuccessful();
        }finally{db.endTransaction();}
    }
    public synchronized void deleteGame(String id){
        SQLiteDatabase db=getWritableDatabase();db.beginTransaction();try{
            db.delete("reports","game=?",new String[]{id});db.delete("machines","game=?",new String[]{id});db.delete("games","id=?",new String[]{id});db.setTransactionSuccessful();
        }finally{db.endTransaction();}
    }
    public synchronized void importRule(JSONObject envelope) throws Exception {
        RuleTemplate r=Transfer.validateRuleFile(envelope);JSONObject g=envelope.getJSONObject("game");SQLiteDatabase db=getWritableDatabase();
        db.beginTransaction();try{
            RuleTemplate old=rule(r.id());if(old!=null && !RuleTemplate.canonical(old.json).equals(RuleTemplate.canonical(r.json)))throw new IllegalArgumentException("相同规则标识内容不同，请使用新的规则标识");
            if(old==null){ContentValues v=new ContentValues();v.put("id",r.id());v.put("definition",r.json.toString());db.insertOrThrow("rules",null,v);}
            JSONObject existing=game(g.getString("id"));
            ContentValues v=new ContentValues();v.put("decoder",r.id());
            if(existing==null){v.put("id",g.getString("id"));v.put("name",g.getString("name"));db.insertOrThrow("games",null,v);}
            else db.update("games",v,"id=?",new String[]{g.getString("id")});
            db.setTransactionSuccessful();
        }finally{db.endTransaction();}
    }
    public synchronized List<JSONObject> rows(String sql,String... args) {
        List<JSONObject> result=new ArrayList<JSONObject>();
        Cursor c=getReadableDatabase().rawQuery(sql,args);
        try { while(c.moveToNext()) { JSONObject row=new JSONObject();
            for(int i=0;i<c.getColumnCount();i++) row.put(c.getColumnName(i),c.isNull(i)?"":c.getString(i));
            result.add(row);
        }} catch(JSONException error) { throw new IllegalStateException(error); } finally { c.close(); }
        return result;
    }
    public List<JSONObject> games() { return rows("SELECT * FROM games ORDER BY CASE id WHEN 'animalrace' THEN 0 ELSE 1 END,name"); }
    public List<JSONObject> machines(String game) { return rows("SELECT * FROM machines WHERE game=? ORDER BY number",game); }
    public JSONObject game(String id) { return one(rows("SELECT * FROM games WHERE id=?",id)); }
    public JSONObject machine(String game,String number) { return one(rows("SELECT * FROM machines WHERE game=? AND number=?",game,number)); }
    private static JSONObject one(List<JSONObject> rows) { return rows.isEmpty()?null:rows.get(0); }
    public List<JSONObject> reports(String game,String number,String mode) {
        return rows("SELECT * FROM reports WHERE game=? AND number=? AND mode=? ORDER BY CAST(minutes AS INTEGER) DESC,CAST(count AS INTEGER) DESC,CAST(created AS INTEGER) DESC,id",game,number,mode);
    }
    public synchronized void addGame(String id,String name) {
        if(!id.matches("[a-z][a-z0-9_-]{0,31}")) throw new IllegalArgumentException("游戏标识用小写字母、数字或下划线，最多32位");
        text(name,40,"游戏名称"); ContentValues v=new ContentValues(); v.put("id",id);v.put("name",name.trim());v.put("decoder","unconfigured");
        getWritableDatabase().insertOrThrow("games",null,v);
    }
    public synchronized void addMachine(String game,String number,String name) {
        number=DecodeRules.number(number); text(name,60,"机台备注");
        ContentValues v=new ContentValues();v.put("game",game);v.put("number",number);v.put("name",name.trim());
        getWritableDatabase().insertOrThrow("machines",null,v);
    }
    public synchronized JSONObject saveReport(String game,String number,String mode,DecodeRules.Input p) {
        if(!DecodeRules.number(number).equals(p.number))throw new IllegalArgumentException("机台号不匹配");
        checkMode(mode);
        JSONObject g=game(game); if(g==null || machine(game,number)==null) throw new IllegalArgumentException("机台不存在");
        String decoder=g.optString("decoder"),code=DecodeRules.decoder(decoder).code(p),id=p.identity(game,mode,decoder);
        JSONObject existing=one(rows("SELECT * FROM reports WHERE id=?",id)); if(existing!=null) return existing;
        ContentValues v=new ContentValues(); v.put("id",id);v.put("game",game);v.put("number",number);v.put("mode",mode);
        v.put("minutes",Long.toString(p.minutes));v.put("total",Long.toString(p.total));v.put("current",Long.toString(p.current));
        v.put("count",Long.toString(p.count));v.put("check_value",String.format(java.util.Locale.US,"%08d",p.check));
        v.put("decoder",decoder);v.put("code",code);v.put("created",Long.toString(System.currentTimeMillis()));v.put("confirmed",0);
        getWritableDatabase().insertOrThrow("reports",null,v);return one(rows("SELECT * FROM reports WHERE id=?",id));
    }
    private static void checkMode(String mode){if(!"single".equals(mode) && !"linked".equals(mode))throw new IllegalArgumentException("账目模式错误");}
    public synchronized JSONObject saveCustom(String game,String number,String mode,String decoder,JSONObject data,String editId) throws Exception {
        checkMode(mode);number=DecodeRules.number(number);
        JSONObject g=game(game);if(g==null || machine(game,number)==null)throw new IllegalArgumentException("机台不存在");
        if(editId==null && !g.getString("decoder").equals(decoder))throw new IllegalArgumentException("游戏规则已变化，请重新打开输入页");
        RuleTemplate rule=rule(decoder);if(rule==null)throw new IllegalArgumentException("规则不存在");
        JSONObject normalized=rule.normalize(data);String id=rule.identity(game,number,mode,normalized),code=rule.code(number,normalized);
        ContentValues v=new ContentValues();v.put("id",id);v.put("game",game);v.put("number",number);v.put("mode",mode);v.put("decoder",decoder);v.put("code",code);v.put("data",normalized.toString());
        for(String key:new String[]{"minutes","total","current","count"})v.put(key,rule.summary(normalized,key));
        v.put("check_value",rule.summary(normalized,"check"));v.put("confirmed",0);v.put("created",Long.toString(System.currentTimeMillis()));
        return writeReport(v,editId);
    }
    public synchronized JSONObject editAnimal(String editId,DecodeRules.Input p) throws Exception {
        JSONObject old=one(rows("SELECT * FROM reports WHERE id=?",editId));if(old==null || !DecodeRules.ANIMAL_V2.equals(old.getString("decoder")))throw new IllegalArgumentException("原记录不存在或规则不匹配");
        if(!old.getString("number").equals(p.number))throw new IllegalArgumentException("机台号不可修改");
        ContentValues v=new ContentValues();String game=old.getString("game"),mode=old.getString("mode");
        v.put("id",p.identity(game,mode,DecodeRules.ANIMAL_V2));v.put("game",game);v.put("number",p.number);v.put("mode",mode);
        v.put("minutes",Long.toString(p.minutes));v.put("total",Long.toString(p.total));v.put("current",Long.toString(p.current));v.put("count",Long.toString(p.count));
        v.put("check_value",String.format(java.util.Locale.US,"%08d",p.check));v.put("decoder",DecodeRules.ANIMAL_V2);v.put("code",DecodeRules.decoder(DecodeRules.ANIMAL_V2).code(p));v.put("data","");v.put("confirmed",0);
        return writeReport(v,editId);
    }
    private JSONObject writeReport(ContentValues v,String editId) throws Exception {
        SQLiteDatabase db=getWritableDatabase();db.beginTransaction();try{
            String id=v.getAsString("id");JSONObject old=editId==null?null:one(rows("SELECT * FROM reports WHERE id=?",editId));
            if(editId!=null){
                if(old==null || !old.getString("game").equals(v.getAsString("game")) || !old.getString("number").equals(v.getAsString("number")) || !old.getString("mode").equals(v.getAsString("mode")) || !old.getString("decoder").equals(v.getAsString("decoder")))throw new IllegalArgumentException("原记录归属或规则不匹配");
                if(!id.equals(editId) && !rows("SELECT id FROM reports WHERE id=?",id).isEmpty())throw new IllegalArgumentException("修改后的记录已存在，未更改原记录");
                v.put("created",old.getString("created"));db.delete("reports","id=?",new String[]{editId});
            }else if(!rows("SELECT id FROM reports WHERE id=?",id).isEmpty())return one(rows("SELECT * FROM reports WHERE id=?",id));
            db.insertOrThrow("reports",null,v);db.setTransactionSuccessful();return one(rows("SELECT * FROM reports WHERE id=?",id));
        }finally{db.endTransaction();}
    }
    public synchronized void confirm(String id) {
        ContentValues v=new ContentValues();v.put("confirmed",1);getWritableDatabase().update("reports",v,"id=?",new String[]{id});
    }
    public synchronized void rename(String game,String number,String name) {
        text(name,60,"机台备注");ContentValues v=new ContentValues();v.put("name",name.trim());getWritableDatabase().update("machines",v,"game=? AND number=?",new String[]{game,number});
    }
    static void text(String value,int max,String label) {
        if(value==null || value.trim().length()==0 || value.length()>max || value.indexOf('\u0000')>=0)
            throw new IllegalArgumentException(label+"不能为空且最多"+max+"字");
    }
    public synchronized JSONObject snapshot(String game,String machine) throws JSONException {
        JSONObject out=new JSONObject();JSONArray games=new JSONArray(),machines=new JSONArray(),reports=new JSONArray();
        for(JSONObject g:games()) if(game==null || game.equals(g.optString("id"))) {
            games.put(g);
            for(JSONObject m:machines(g.optString("id"))) if(machine==null || machine.equals(m.optString("number"))) {
                machines.put(m);
                for(JSONObject r:rows("SELECT * FROM reports WHERE game=? AND number=? ORDER BY id",g.optString("id"),m.optString("number"))) reports.put(r);
            }
        }
        JSONArray rules=new JSONArray();java.util.Set<String> ids=new java.util.HashSet<String>();
        for(int i=0;i<games.length();i++)ids.add(games.getJSONObject(i).getString("decoder"));
        for(int i=0;i<reports.length();i++)ids.add(reports.getJSONObject(i).getString("decoder"));
        for(String id:ids){RuleTemplate r=rule(id);if(r!=null)rules.put(r.json);}
        out.put("games",games);out.put("machines",machines);out.put("reports",reports);out.put("rules",rules);return out;
    }
    public static DecodeRules.Input input(JSONObject r) {
        return new DecodeRules.Input(r.optString("number"),r.optString("minutes"),DecodeRules.money(Long.parseLong(r.optString("total"))),
            DecodeRules.money(Long.parseLong(r.optString("current"))),r.optString("count"),r.optString("check_value"));
    }
    public static String key(String g,String n) { return g+"/"+n; }
    public synchronized String merge(JSONObject payload) throws Exception {
        Transfer.validate(payload);
        SQLiteDatabase db=getWritableDatabase();db.beginTransaction();
        int inserted=0,duplicates=0,conflicts=0,confirmed=0;
        try {
            JSONArray games=payload.getJSONArray("games"),machines=payload.getJSONArray("machines"),reports=payload.getJSONArray("reports");
            JSONArray definitions=payload.optJSONArray("rules");if(definitions!=null)for(int i=0;i<definitions.length();i++){
                RuleTemplate r=new RuleTemplate(definitions.getJSONObject(i)),old=rule(r.id());
                if(old!=null && !RuleTemplate.canonical(old.json).equals(RuleTemplate.canonical(r.json)))throw new IllegalArgumentException("规则定义冲突："+r.id());
                if(old==null){ContentValues v=new ContentValues();v.put("id",r.id());v.put("definition",r.json.toString());db.insertOrThrow("rules",null,v);}
            }
            for(int i=0;i<games.length();i++) {
                JSONObject g=games.getJSONObject(i),old=game(g.getString("id"));
                if(old!=null) {
                    boolean legacyJoker="joker".equals(g.getString("id")) && "unconfigured".equals(g.getString("decoder"));
                    if(!old.optString("decoder").equals(g.getString("decoder")) && !legacyJoker) throw new IllegalArgumentException("游戏规则冲突："+g.getString("name"));
                    if(!old.optString("name").equals(g.getString("name"))) conflicts++;
                } else insert(db,"games",g,new String[]{"id","name","decoder"});
            }
            for(int i=0;i<machines.length();i++) {
                JSONObject m=machines.getJSONObject(i),old=machine(m.getString("game"),m.getString("number"));
                if(old==null) insert(db,"machines",m,new String[]{"game","number","name"});
                else if(!old.optString("name").equals(m.getString("name"))) conflicts++;
            }
            for(int i=0;i<reports.length();i++) {
                JSONObject r=reports.getJSONObject(i),old=one(rows("SELECT * FROM reports WHERE id=?",r.getString("id")));
                if(old==null) {
                    if(!r.has("data"))r.put("data","");
                    insert(db,"reports",r,new String[]{"id","game","number","mode","minutes","total","current","count","check_value","decoder","code","created","confirmed","data"});inserted++;
                } else {
                    duplicates++;
                    if(r.getInt("confirmed")==1 && old.optInt("confirmed")==0) {confirm(r.getString("id"));confirmed++;}
                }
            }
            db.setTransactionSuccessful();
        } finally { db.endTransaction(); }
        return "新增报账 "+inserted+" 笔\n重复跳过 "+duplicates+" 笔\n更新确认状态 "+confirmed+" 笔\n名称冲突 "+conflicts+" 项（保留本机）";
    }
    private static void insert(SQLiteDatabase db,String table,JSONObject data,String[] names) throws JSONException {
        ContentValues v=new ContentValues();for(String name:names) v.put(name,data.getString(name));db.insertOrThrow(table,null,v);
    }
}
