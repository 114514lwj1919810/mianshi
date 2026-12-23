package com.local.machineledger;

import android.app.Instrumentation;
import android.app.Activity;
import android.content.Context;
import android.os.Bundle;
import org.json.JSONObject;
import java.io.ByteArrayInputStream;

public final class LedgerIntegrationTest extends Instrumentation {
    @Override public void onCreate(Bundle args) {super.onCreate(args);start();}
    @Override public void onStart() {
        Bundle result=new Bundle();
        try {testTwoPhoneMergeAndIsolation();testCrudRulesAndMigration();result.putString("stream","PHONE_DATABASE_INTEGRATION_PASS CRUD, rollback, rules, migration and offline merge");finish(Activity.RESULT_OK,result);}
        catch(Throwable e){result.putString("stream",android.util.Log.getStackTraceString(e));finish(Activity.RESULT_CANCELED,result);}
    }
    private static void assertEquals(Object expected,Object actual){if(!expected.equals(actual))throw new AssertionError(expected+" != "+actual);}
    private static void assertTrue(boolean value){if(!value)throw new AssertionError("condition failed");}
    public void testTwoPhoneMergeAndIsolation() throws Exception {
        Context context=getTargetContext();context.deleteDatabase("qa_one.db");context.deleteDatabase("qa_two.db");
        LedgerStore first=new LedgerStore(context,"qa_one.db"),second=new LedgerStore(context,"qa_two.db");
        try {
            first.addMachine("animalrace","143-003","一号门店");second.addMachine("animalrace","143003","二号手机备注");
            DecodeRules.Input p=new DecodeRules.Input("143003","100000","1234.56","-10.50","7","00001234");
            JSONObject report=first.saveReport("animalrace","143003","single",p);
            assertEquals(report.getString("id"),first.saveReport("animalrace","143003","single",p).getString("id"));
            assertEquals(1,first.reports("animalrace","143003","single").size());
            first.confirm(report.getString("id"));first.saveReport("animalrace","143003","linked",p);
            String file=Transfer.encode(first.snapshot(null,null));JSONObject imported=Transfer.decode(new ByteArrayInputStream(file.getBytes("UTF-8")));
            second.merge(imported);second.merge(imported);
            assertEquals(1,second.reports("animalrace","143003","single").size());
            assertEquals(1,second.reports("animalrace","143003","linked").size());
            assertEquals("1",second.reports("animalrace","143003","single").get(0).getString("confirmed"));
            assertEquals("二号手机备注",second.machine("animalrace","143003").getString("name"));
            assertEquals("-1050",second.reports("animalrace","143003","single").get(0).getString("current"));
            JSONObject bad=new JSONObject(file);bad.put("payload",bad.getString("payload")+" ");boolean rejected=false;
            try{Transfer.decode(new ByteArrayInputStream(bad.toString().getBytes("UTF-8")));}catch(Exception e){rejected=true;}
            assertTrue(rejected);assertEquals(1,second.reports("animalrace","143003","single").size());
        } finally {first.close();second.close();context.deleteDatabase("qa_one.db");context.deleteDatabase("qa_two.db");}
    }
    private JSONObject template() throws Exception {
        java.io.InputStream in=getTargetContext().getAssets().open("new-game-template.json");try{return Transfer.readJson(in,65536);}finally{in.close();}
    }
    public void testCrudRulesAndMigration() throws Exception {
        Context c=getTargetContext();c.deleteDatabase("qa_crud.db");c.deleteDatabase("qa_copy.db");c.deleteDatabase("qa_migrate.db");
        LedgerStore db=new LedgerStore(c,"qa_crud.db"),copy=new LedgerStore(c,"qa_copy.db");
        try{
            assertEquals("烟花庆典",db.game("joker").getString("name"));
            db.addGame("custom","自建游戏");db.renameGame("custom","改名游戏");assertEquals("改名游戏",db.game("custom").getString("name"));
            JSONObject f=template();db.importRule(f);RuleTemplate r=db.rule("example-linear-v1");
            db.addMachine("examplegame","143-003","原备注");db.rename("examplegame","143003","新备注");assertEquals("新备注",db.machine("examplegame","143003").getString("name"));
            JSONObject values=f.getJSONObject("rule").getJSONArray("tests").getJSONObject(0).getJSONObject("values");
            JSONObject first=db.saveCustom("examplegame","143003","single",r.id(),values,null);db.confirm(first.getString("id"));
            assertEquals(first.getString("id"),db.saveCustom("examplegame","143003","single",r.id(),values,null).getString("id"));
            JSONObject changed=new JSONObject(values.toString()).put("minutes","1");
            JSONObject edited=db.saveCustom("examplegame","143003","single",r.id(),changed,first.getString("id"));assertEquals("0",edited.getString("confirmed"));assertEquals(first.getString("created"),edited.getString("created"));
            assertEquals(1,db.reports("examplegame","143003","single").size());
            JSONObject other=db.saveCustom("examplegame","143003","single",r.id(),values,null);
            boolean refused=false;try{db.saveCustom("examplegame","143003","single",r.id(),values,edited.getString("id"));}catch(Exception e){refused=true;}assertTrue(refused);assertEquals(2,db.reports("examplegame","143003","single").size());
            db.saveCustom("examplegame","143003","linked",r.id(),values,null);
            copy.merge(Transfer.decode(new ByteArrayInputStream(Transfer.encode(db.snapshot(null,null)).getBytes("UTF-8"))));assertEquals(2,copy.reports("examplegame","143003","single").size());assertTrue(copy.rule(r.id())!=null);
            JSONObject v2=new JSONObject(f.toString());v2.getJSONObject("game").put("decoder","example-linear-v2");v2.getJSONObject("rule").put("id","example-linear-v2").put("version",2);db.importRule(v2);
            Transfer.validate(db.snapshot(null,null));assertEquals(2,db.reports("examplegame","143003","single").size());
            JSONObject conflict=new JSONObject(f.toString());conflict.getJSONObject("rule").put("name","变更同一规则");refused=false;
            try{db.importRule(conflict);}catch(Exception e){refused=true;}assertTrue(refused);assertEquals("example-linear-v2",db.game("examplegame").getString("decoder"));
            db.deleteReport(other.getString("id"));assertEquals(1,db.reports("examplegame","143003","single").size());
            db.deleteMachine("examplegame","143003");assertTrue(db.machine("examplegame","143003")==null);assertEquals(0,db.reports("examplegame","143003","linked").size());
            db.addMachine("animalrace","1","跑马机");DecodeRules.Input a=new DecodeRules.Input("1","1","1.00","0.00","1","00000001");
            JSONObject ar=db.saveReport("animalrace","1","single",a);db.confirm(ar.getString("id"));
            JSONObject ae=db.editAnimal(ar.getString("id"),new DecodeRules.Input("1","2","1.00","0.00","1","00000001"));assertEquals("0",ae.getString("confirmed"));
            db.deleteGame("animalrace");assertTrue(db.game("animalrace")==null);assertEquals(0,db.rows("SELECT * FROM reports WHERE game=?","animalrace").size());
            db.deleteGame("joker");db.close();db=new LedgerStore(c,"qa_crud.db");assertTrue(db.game("joker")==null);
            android.database.sqlite.SQLiteDatabase old=c.openOrCreateDatabase("qa_migrate.db",0,null);
            old.execSQL("CREATE TABLE games(id TEXT PRIMARY KEY,name TEXT NOT NULL,decoder TEXT NOT NULL)");
            old.execSQL("CREATE TABLE machines(game TEXT NOT NULL,number TEXT NOT NULL,name TEXT NOT NULL,PRIMARY KEY(game,number),FOREIGN KEY(game) REFERENCES games(id))");
            old.execSQL("CREATE TABLE reports(id TEXT PRIMARY KEY,game TEXT NOT NULL,number TEXT NOT NULL,mode TEXT NOT NULL,minutes TEXT NOT NULL,total TEXT NOT NULL,current TEXT NOT NULL,count TEXT NOT NULL,check_value TEXT NOT NULL,decoder TEXT NOT NULL,code TEXT NOT NULL,created TEXT NOT NULL,confirmed INTEGER NOT NULL DEFAULT 0,FOREIGN KEY(game,number) REFERENCES machines(game,number))");
            old.execSQL("INSERT INTO games VALUES('joker','元气小丑','unconfigured')");old.execSQL("INSERT INTO games VALUES('animalrace','动物竞技','animal-report-v2')");
            old.execSQL("INSERT INTO machines VALUES('animalrace','1','迁移保留')");
            android.content.ContentValues row=new android.content.ContentValues();
            for(java.util.Iterator<String> it=ar.keys();it.hasNext();){String k=it.next();if(!k.equals("data"))row.put(k,ar.getString(k));}old.insertOrThrow("reports",null,row);
            old.setVersion(1);old.close();LedgerStore migrated=new LedgerStore(c,"qa_migrate.db");
            try{assertEquals("烟花庆典",migrated.game("joker").getString("name"));assertEquals("fireworks-h-v1",migrated.game("joker").getString("decoder"));assertEquals(1,migrated.reports("animalrace","1","single").size());Transfer.validate(migrated.snapshot(null,null));}finally{migrated.close();}
        }finally{db.close();copy.close();c.deleteDatabase("qa_crud.db");c.deleteDatabase("qa_copy.db");c.deleteDatabase("qa_migrate.db");}
    }
}
