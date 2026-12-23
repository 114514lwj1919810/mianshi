package com.local.machineledger;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.DialogInterface;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import org.json.JSONObject;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;

public final class MainActivity extends Activity {
    private static final int GREEN=0xFF197A60,INK=0xFF202B28,MUTED=0xFF66736E,LINE=0xFFE3E9E6,PALE=0xFFF3F7F5,AMBER=0xFF975D00;
    private static final int EXPORT=71,IMPORT=72,RULE_IMPORT=73;
    private LedgerStore store;
    private String page="games",gameId,number,mode="single",recordId;
    private LinearLayout root,body,toolbar;
    private EditText[] fields;
    private String[] restoredFields;
    private boolean busy;
    private boolean editing;
    private RuleTemplate formRule;
    private String formDecoder;
    private int displayLimit=50;
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);store=new LedgerStore(this);
        if(state!=null) {
            page=state.getString("page","games");gameId=state.getString("game");number=state.getString("number");
            mode=state.getString("mode","single");recordId=state.getString("record");restoredFields=state.getStringArray("fields");
            editing=state.getBoolean("editing",false);
        }
        render();
    }
    @Override public void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);out.putString("page",page);out.putString("game",gameId);out.putString("number",number);out.putString("mode",mode);out.putString("record",recordId);
        out.putBoolean("editing",editing);
        if(fields!=null) {String[] text=new String[fields.length];for(int i=0;i<text.length;i++) text[i]=fields[i].getText().toString();out.putStringArray("fields",text);}
    }
    private int dp(float value) {return Math.round(value*getResources().getDisplayMetrics().density);}
    private LinearLayout column() {LinearLayout v=new LinearLayout(this);v.setOrientation(LinearLayout.VERTICAL);return v;}
    private LinearLayout row() {LinearLayout v=new LinearLayout(this);v.setOrientation(LinearLayout.HORIZONTAL);v.setGravity(Gravity.CENTER_VERTICAL);return v;}
    private TextView text(String value,int size,int color) {TextView t=new TextView(this);t.setText(value);t.setTextSize(size);t.setTextColor(color);t.setGravity(Gravity.CENTER_VERTICAL);return t;}
    private void pad(View v,int l,int t,int r,int b) {v.setPadding(dp(l),dp(t),dp(r),dp(b));}
    private void line(LinearLayout parent) {View v=new View(this);v.setBackgroundColor(LINE);parent.addView(v,new LinearLayout.LayoutParams(-1,dp(1)));}
    private void space(LinearLayout parent,int height) {parent.addView(new View(this),new LinearLayout.LayoutParams(1,dp(height)));}
    private GradientDrawable background(int fill,int stroke) {GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(dp(5));if(stroke!=0)d.setStroke(dp(1),stroke);return d;}
    private TextView section(String label) {TextView t=text(label,13,MUTED);pad(t,20,16,20,8);body.addView(t);return t;}
    private Button command(String name,int drawable,View.OnClickListener action) {
        Button b=new Button(this);b.setText(name);b.setTextSize(15);b.setAllCaps(false);b.setTextColor(GREEN);b.setGravity(Gravity.CENTER);
        b.setCompoundDrawablesWithIntrinsicBounds(drawable,0,0,0);b.setCompoundDrawablePadding(dp(10));pad(b,14,8,14,8);b.setOnClickListener(action);return b;
    }
    private void fullCommand(String name,int drawable,View.OnClickListener action) {
        Button b=command(name,drawable,action);LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,dp(50));lp.setMargins(dp(18),dp(10),dp(18),dp(6));body.addView(b,lp);
    }
    private void icon(int drawable,String label,View.OnClickListener action) {
        ImageButton b=new ImageButton(this);b.setImageResource(drawable);b.setColorFilter(Color.WHITE);b.setBackgroundColor(Color.TRANSPARENT);b.setContentDescription(label);b.setOnClickListener(action);
        final String tooltip=label;b.setOnLongClickListener(new View.OnLongClickListener(){public boolean onLongClick(View v){toast(tooltip);return true;}});toolbar.addView(b,new LinearLayout.LayoutParams(dp(44),dp(52)));
    }
    private void shell(String title,String sub) {
        fields=null;root=column();root.setBackgroundColor(Color.WHITE);setContentView(root);
        toolbar=row();toolbar.setBackgroundColor(GREEN);root.addView(toolbar,new LinearLayout.LayoutParams(-1,dp(60)));
        if(!page.equals("games")) icon(android.R.drawable.ic_media_previous,"返回",new View.OnClickListener(){public void onClick(View v){onBackPressed();}});
        LinearLayout headings=column();pad(headings,page.equals("games")?20:4,5,4,5);TextView h=text(title,20,Color.WHITE);h.setTypeface(null,Typeface.BOLD);headings.addView(h);
        if(sub!=null && sub.length()>0) headings.addView(text(sub,11,0xFFD4EADF));toolbar.addView(headings,new LinearLayout.LayoutParams(0,-1,1));
        icon(android.R.drawable.ic_menu_save,"导出账目",new View.OnClickListener(){public void onClick(View v){chooseExport();}});
        icon(android.R.drawable.ic_menu_upload,"导入账目",new View.OnClickListener(){public void onClick(View v){chooseImport();}});
        ScrollView scroll=new ScrollView(this);scroll.setFillViewport(true);root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));body=column();scroll.addView(body,new ScrollView.LayoutParams(-1,-2));
    }
    private void render() {
        try {
            if(page.equals("machines")) showMachines();else if(page.equals("machine")) showMachine();else if(page.equals("form")) showForm();else if(page.equals("record")) showRecord();else showGames();
        } catch(Exception e) {page="games";showGames();error(e);}
    }
    private void navigate(String target) {page=target;restoredFields=null;displayLimit=50;render();}
    @Override public void onBackPressed() {
        if(busy) {toast("正在处理文件");return;}
        if(page.equals("form")) {
            new AlertDialog.Builder(this).setTitle("放弃本次输入？").setNegativeButton("继续填写",null).setPositiveButton("返回",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){navigate("machine");}}).show();return;
        }
        if(page.equals("record")) navigate("machine");else if(page.equals("machine")) navigate("machines");else if(page.equals("machines")) navigate("games");else super.onBackPressed();
    }
    private void showGames() {
        page="games";shell("机台账本","本地账本 · 12140001");section("游戏");
        for(final JSONObject game:store.games()) {
            String id=game.optString("id");int machines=store.machines(id).size();
            entry(game.optString("name"),machines+" 台机台   ·   "+ruleName(game.optString("decoder")),android.R.drawable.ic_menu_manage,new View.OnClickListener(){public void onClick(View v){gameId=game.optString("id");navigate("machines");}});
        }
        fullCommand("新增游戏",android.R.drawable.ic_input_add,new View.OnClickListener(){public void onClick(View v){addGame();}});
        fullCommand("导入游戏规则",android.R.drawable.ic_menu_upload,new View.OnClickListener(){public void onClick(View v){chooseRuleImport();}});
        fullCommand("导出规则模板",android.R.drawable.ic_menu_save,new View.OnClickListener(){public void onClick(View v){exportTemplate();}});
    }
    private String ruleName(String decoder){RuleTemplate r=store.rule(decoder);return r!=null?r.json.optString("name"):DecodeRules.ANIMAL_V2.equals(decoder)?"跑马报账 V2":"解码规则待配置";}
    private void entry(String title,String subtitle,int drawable,View.OnClickListener action) {
        LinearLayout r=row();pad(r,20,16,16,16);
        android.widget.ImageView image=new android.widget.ImageView(this);image.setImageResource(drawable);image.setColorFilter(GREEN);r.addView(image,new LinearLayout.LayoutParams(dp(28),dp(28)));
        LinearLayout labels=column();pad(labels,14,0,8,0);labels.addView(text(title,18,INK));space(labels,4);labels.addView(text(subtitle,12,MUTED));r.addView(labels,new LinearLayout.LayoutParams(0,-2,1));
        android.widget.ImageView arrow=new android.widget.ImageView(this);arrow.setImageResource(android.R.drawable.ic_media_next);arrow.setColorFilter(MUTED);r.addView(arrow,new LinearLayout.LayoutParams(dp(18),dp(18)));r.setOnClickListener(action);body.addView(r);line(body);
    }
    private void showMachines() {
        JSONObject g=store.game(gameId);if(g==null)throw new IllegalArgumentException("游戏不存在");shell(g.optString("name"),"机台列表");
        final List<JSONObject> machines=store.machines(gameId);final LinearLayout list=column();
        EditText search=new EditText(this);search.setSingleLine(true);search.setTextSize(15);search.setHint("搜索机台号 / 备注");pad(search,20,10,20,10);body.addView(search);
        body.addView(list);fillMachines(list,machines,"");
        search.addTextChangedListener(new TextWatcher(){public void beforeTextChanged(CharSequence s,int st,int count,int after){}public void onTextChanged(CharSequence s,int st,int before,int count){fillMachines(list,machines,s.toString().trim());}public void afterTextChanged(Editable e){}});
        fullCommand("新增机台",android.R.drawable.ic_input_add,new View.OnClickListener(){public void onClick(View v){addMachine();}});
        fullCommand("修改游戏名称",android.R.drawable.ic_menu_edit,new View.OnClickListener(){public void onClick(View v){renameGame();}});
        fullCommand("删除游戏",android.R.drawable.ic_menu_delete,new View.OnClickListener(){public void onClick(View v){confirmDelete("删除游戏及其全部机台和报账记录？",new Runnable(){public void run(){store.deleteGame(gameId);gameId=null;number=null;navigate("games");}});}});
    }
    private void fillMachines(LinearLayout list,List<JSONObject> machines,String filter) {
        list.removeAllViews();LinearLayout old=body;body=list;
        int count=0;
        for(final JSONObject m:machines) if((m.optString("number")+m.optString("name")).contains(filter)) {
            count++;if(count<=displayLimit) entry(m.optString("number"),m.optString("name"),android.R.drawable.ic_menu_agenda,new View.OnClickListener(){public void onClick(View v){number=m.optString("number");navigate("machine");}});
        }
        if(count>displayLimit) {
            final LinearLayout target=list;final List<JSONObject> source=machines;final String criteria=filter;
            fullCommand("再显示50台",android.R.drawable.ic_menu_more,new View.OnClickListener(){public void onClick(View v){displayLimit+=50;fillMachines(target,source,criteria);}});
        }
        if(list.getChildCount()==0) {TextView empty=text("暂无机台",16,MUTED);pad(empty,20,24,20,24);list.addView(empty);}body=old;
    }
    private void modes() {
        android.widget.RadioGroup group=new android.widget.RadioGroup(this);group.setOrientation(LinearLayout.HORIZONTAL);pad(group,20,8,20,8);
        String[] labels={"单机账目","联机账目"};for(int i=0;i<2;i++) {android.widget.RadioButton b=new android.widget.RadioButton(this);b.setId(401+i);b.setText(labels[i]);b.setTextSize(14);group.addView(b,new LinearLayout.LayoutParams(0,dp(44),1));}
        group.check(mode.equals("single")?401:402);group.setOnCheckedChangeListener(new android.widget.RadioGroup.OnCheckedChangeListener(){public void onCheckedChanged(android.widget.RadioGroup g,int id){mode=id==401?"single":"linked";render();}});body.addView(group);line(body);
    }
    private JSONObject latest(List<JSONObject> reports) {for(JSONObject r:reports)if(r.optInt("confirmed")==1)return r;return null;}
    private void metric(String name,String value,int color) {
        LinearLayout r=row();pad(r,20,7,20,7);r.addView(text(name,13,MUTED),new LinearLayout.LayoutParams(0,-2,1));
        TextView t=new TextView(this) {
            @Override protected void onSizeChanged(int w,int h,int oldw,int oldh) {
                super.onSizeChanged(w,h,oldw,oldh);int size=19;setTextSize(size);
                while(size>10 && getPaint().measureText(getText().toString())>w-getPaddingLeft()-getPaddingRight())setTextSize(--size);
            }
        };
        t.setText(value);t.setSingleLine(true);t.setTextColor(color);t.setGravity(Gravity.END|Gravity.CENTER_VERTICAL);r.addView(t,new LinearLayout.LayoutParams(0,dp(36),1.7f));body.addView(r);
    }
    private void showMachine() {
        JSONObject m=store.machine(gameId,number);if(m==null)throw new IllegalArgumentException("机台不存在");shell(number,m.optString("name"));modes();
        List<JSONObject> reports=store.reports(gameId,number,mode);JSONObject last=latest(reports);section("最近已确认上报");
        String decoder=last==null?store.game(gameId).optString("decoder"):last.optString("decoder"),unit=store.unit(decoder);
        RuleTemplate summaryRule=store.rule(decoder);boolean oneProfit=summaryRule!=null && summaryRule.json.optJSONObject("summary").optString("total").equals(summaryRule.json.optJSONObject("summary").optString("current"));
        metric(oneProfit?"上报利润":"总账",last==null?"—":DecodeRules.money(Long.parseLong(last.optString("total")))+" "+unit,GREEN);
        if(!oneProfit)metric("当期账",last==null?"—":DecodeRules.money(Long.parseLong(last.optString("current")))+" "+unit,INK);
        metric("已确认设备次数",last==null?"—":Long.toString(Long.parseLong(last.optString("count"))+1),INK);
        fullCommand("报账解码",android.R.drawable.ic_lock_lock,new View.OnClickListener(){public void onClick(View v){editing=false;navigate("form");}});
        fullCommand("修改机台备注",android.R.drawable.ic_menu_edit,new View.OnClickListener(){public void onClick(View v){renameMachine();}});
        fullCommand("删除机台",android.R.drawable.ic_menu_delete,new View.OnClickListener(){public void onClick(View v){confirmDelete("删除机台 "+number+" 及其单机、联机全部报账记录？",new Runnable(){public void run(){store.deleteMachine(gameId,number);number=null;navigate("machines");}});}});
        section("报账记录  ·  "+reports.size()+" 笔");
        if(reports.isEmpty()) {TextView empty=text("暂无报账记录",15,MUTED);pad(empty,20,16,20,16);body.addView(empty);}
        int shown=0;
        for(final JSONObject r:reports) {
            if(shown++>=displayLimit)break;
            String label=new SimpleDateFormat("yyyy-MM-dd HH:mm",Locale.CHINA).format(new Date(Long.parseLong(r.optString("created"))));
            entry(label+"  ·  "+(r.optInt("confirmed")==1?"已确认":"待机台确认"),"上报 "+DecodeRules.money(Long.parseLong(r.optString("current")))+" "+store.unit(r.optString("decoder"))+"   /   次数 "+r.optString("count"),android.R.drawable.ic_menu_recent_history,new View.OnClickListener(){public void onClick(View v){recordId=r.optString("id");navigate("record");}});
        }
        if(reports.size()>displayLimit) fullCommand("再显示50笔",android.R.drawable.ic_menu_more,new View.OnClickListener(){public void onClick(View v){displayLimit+=50;render();}});
    }
    private EditText input(LinearLayout parent,String label,String hint,int type) {
        TextView title=text(label,13,MUTED);parent.addView(title);EditText input=new EditText(this);input.setTextSize(18);input.setSingleLine(true);input.setHint(hint);input.setInputType(type);parent.addView(input,new LinearLayout.LayoutParams(-1,dp(48)));space(parent,12);return input;
    }
    private void showForm() throws Exception {
        shell("报账解码",store.game(gameId).optString("name")+" / "+number+" / "+(mode.equals("single")?"单机":"联机"));
        JSONObject original=editing?record():null;
        formDecoder=original==null?store.game(gameId).optString("decoder"):original.getString("decoder");formRule=store.rule(formDecoder);
        if(formRule!=null){showCustomForm(original);return;}
        if(!DecodeRules.ANIMAL_V2.equals(formDecoder)) {section("此游戏尚未配置解码规则");return;}
        TextView compatibility=text("跑马报账 V2 · 需机台版本 12070001 或更新",13,AMBER);pad(compatibility,20,14,20,10);body.addView(compatibility);
        LinearLayout form=column();pad(form,20,8,20,8);body.addView(form);fields=new EditText[5];
        fields[0]=input(form,"时间（分钟）","0",InputType.TYPE_CLASS_NUMBER);
        fields[1]=input(form,"总账（币，可为负数）","0.00",InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_DECIMAL|InputType.TYPE_NUMBER_FLAG_SIGNED);
        fields[2]=input(form,"当期账（币，可为负数）","0.00",InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_DECIMAL|InputType.TYPE_NUMBER_FLAG_SIGNED);
        fields[3]=input(form,"报账次数","0",InputType.TYPE_CLASS_NUMBER);
        fields[4]=input(form,"校验码（8位）","00000000",InputType.TYPE_CLASS_NUMBER);
        if(original!=null && restoredFields==null)restoredFields=new String[]{original.getString("minutes"),DecodeRules.money(Long.parseLong(original.getString("total"))),DecodeRules.money(Long.parseLong(original.getString("current"))),original.getString("count"),original.getString("check_value")};
        for(int i=0;i<fields.length;i++){fields[i].setId(501+i);if(restoredFields!=null && i<restoredFields.length)fields[i].setText(restoredFields[i]);}
        restoredFields=null;
        fullCommand("核对并生成解码值",android.R.drawable.ic_lock_lock,new View.OnClickListener(){public void onClick(View v){generate();}});
    }
    private void generate() {
        try {
            final DecodeRules.Input p=new DecodeRules.Input(number,fields[0].getText().toString().trim(),fields[1].getText().toString().trim(),fields[2].getText().toString().trim(),fields[3].getText().toString().trim(),fields[4].getText().toString().trim());
            if(p.count==4294967295L)throw new IllegalArgumentException("设备报账次数已达上限，请联系维护人员");
            final String summary="机台号："+p.number+"\n时间："+p.minutes+" 分钟\n总账："+DecodeRules.money(p.total)+" 币\n当期账："+DecodeRules.money(p.current)+" 币\n报账次数："+p.count+"\n校验码："+String.format(Locale.US,"%08d",p.check);
            new AlertDialog.Builder(this).setTitle("核对上报数据").setMessage(summary+(editing?"\n修改后重新生成解码值并重置确认状态。":"")).setNegativeButton("返回修改",null).setPositiveButton("生成",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){try {recordId=(editing?store.editAnimal(recordId,p):store.saveReport(gameId,number,mode,p)).getString("id");editing=false;navigate("record");}catch(Exception e){error(e);}}}).show();
        } catch(Exception e) {error(e);}
    }
    private JSONObject record() {List<JSONObject> rows=store.rows("SELECT * FROM reports WHERE id=?",recordId);if(rows.isEmpty())throw new IllegalArgumentException("记录不存在");return rows.get(0);}
    private void showRecord() {
        final JSONObject r=record();shell("解码记录",number+" / "+(r.optString("mode").equals("single")?"单机":"联机"));
        section(r.optInt("confirmed")==1?"已确认报账":"待机台确认");
        TextView code=text(r.optString("code"),36,GREEN);code.setTypeface(Typeface.MONOSPACE,Typeface.BOLD);code.setGravity(Gravity.CENTER);pad(code,12,18,12,18);body.addView(code);
        fullCommand("复制解码值",android.R.drawable.ic_menu_set_as,new View.OnClickListener(){public void onClick(View v){((ClipboardManager)getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(ClipData.newPlainText("解码值",r.optString("code")));toast("已复制");}});
        if(r.optInt("confirmed")==0) fullCommand("标记机台已接受",android.R.drawable.checkbox_on_background,new View.OnClickListener(){public void onClick(View v){new AlertDialog.Builder(MainActivity.this).setTitle("确认机器已接受解码？").setMessage("仅在机台提示报账成功后确认。手机无法自动读取机台结果。").setNegativeButton("尚未接受",null).setPositiveButton("已接受",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){store.confirm(recordId);render();}}).show();}});
        section("原始上报数据");metric("机台号",number,INK);
        if(r.optString("data").length()>0){try{
            RuleTemplate rule=store.rule(r.getString("decoder"));JSONObject values=new JSONObject(r.getString("data"));
            for(int i=0;i<rule.fields().length();i++){JSONObject f=rule.fields().getJSONObject(i);metric(f.getString("label"),values.getString(f.getString("key")),INK);}
        }catch(Exception e){error(e);}}
        else{metric("时间",r.optString("minutes")+" 分钟",INK);metric("总账",DecodeRules.money(Long.parseLong(r.optString("total")))+" 币",GREEN);
        metric("当期账",DecodeRules.money(Long.parseLong(r.optString("current")))+" 币",INK);metric("报账次数",r.optString("count"),INK);metric("校验码",r.optString("check_value"),INK);}
        fullCommand("修改这次报账数据",android.R.drawable.ic_menu_edit,new View.OnClickListener(){public void onClick(View v){editing=true;mode=r.optString("mode");navigate("form");}});
        fullCommand("删除这次报账记录",android.R.drawable.ic_menu_delete,new View.OnClickListener(){public void onClick(View v){confirmDelete("删除这次报账记录？",new Runnable(){public void run(){store.deleteReport(recordId);recordId=null;navigate("machine");}});}});
    }
    private void showCustomForm(JSONObject original) throws Exception {
        section(formRule.json.getString("name"));LinearLayout form=column();pad(form,20,8,20,8);body.addView(form);
        fields=new EditText[formRule.fields().length()];JSONObject values=original==null?null:new JSONObject(original.getString("data"));
        for(int i=0;i<fields.length;i++){
            JSONObject f=formRule.fields().getJSONObject(i);int type=InputType.TYPE_CLASS_NUMBER;
            if(f.getInt("scale")>0)type|=InputType.TYPE_NUMBER_FLAG_DECIMAL;
            if(f.getString("min").startsWith("-"))type|=InputType.TYPE_NUMBER_FLAG_SIGNED;
            fields[i]=input(form,f.getString("label"),f.optInt("digits")>0?"保留前导0":"0",type);fields[i].setId(501+i);
            if(restoredFields!=null && i<restoredFields.length)fields[i].setText(restoredFields[i]);
            else if(values!=null)fields[i].setText(values.getString(f.getString("key")));
        }
        restoredFields=null;fullCommand("核对并生成解码值",android.R.drawable.ic_lock_lock,new View.OnClickListener(){public void onClick(View v){generateCustom();}});
    }
    private void generateCustom(){try{
        JSONObject input=new JSONObject();StringBuilder summary=new StringBuilder("机台号："+number+"\n");
        for(int i=0;i<fields.length;i++){JSONObject f=formRule.fields().getJSONObject(i);input.put(f.getString("key"),fields[i].getText().toString().trim());}
        final JSONObject data=formRule.normalize(input);formRule.code(number,data);
        for(int i=0;i<fields.length;i++){JSONObject f=formRule.fields().getJSONObject(i);summary.append(f.getString("label")).append("：").append(data.getString(f.getString("key"))).append('\n');}
        if(editing)summary.append("修改后重新生成解码值并重置确认状态。");
        new AlertDialog.Builder(this).setTitle("核对上报数据").setMessage(summary).setNegativeButton("返回修改",null).setPositiveButton("生成",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){try{
            recordId=store.saveCustom(gameId,number,mode,formDecoder,data,editing?recordId:null).getString("id");editing=false;navigate("record");
        }catch(Exception e){error(e);}}}).show();
    }catch(Exception e){error(e);}}
    private void confirmDelete(String title,final Runnable action){
        new AlertDialog.Builder(this).setTitle(title).setMessage("只删除本手机的账本数据，不会操作实体机器，也不能撤销。建议先导出备份；旧备份再次导入会恢复其中的记录。").setNegativeButton("取消",null).setPositiveButton("删除",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){try{action.run();}catch(Exception e){error(e);}}}).show();
    }
    private void renameGame(){
        final EditText name=new EditText(this);name.setText(store.game(gameId).optString("name"));
        final AlertDialog dialog=new AlertDialog.Builder(this).setTitle("游戏名称").setView(name).setNegativeButton("取消",null).setPositiveButton("保存",null).create();
        dialog.setOnShowListener(new DialogInterface.OnShowListener(){public void onShow(DialogInterface d){dialog.getButton(-1).setOnClickListener(new View.OnClickListener(){public void onClick(View v){try{store.renameGame(gameId,name.getText().toString());dialog.dismiss();render();}catch(Exception e){error(e);}}});}});dialog.show();
    }
    private void addGame() {
        LinearLayout content=column();pad(content,24,10,24,0);final EditText name=input(content,"游戏名称","例如：新游戏",InputType.TYPE_CLASS_TEXT),id=input(content,"固定游戏标识","例如：newgame",InputType.TYPE_CLASS_TEXT);
        final AlertDialog dialog=new AlertDialog.Builder(this).setTitle("新增游戏").setView(content).setNegativeButton("取消",null).setPositiveButton("新增",null).create();dialog.setOnShowListener(new DialogInterface.OnShowListener(){public void onShow(DialogInterface d){dialog.getButton(-1).setOnClickListener(new View.OnClickListener(){public void onClick(View v){try{store.addGame(id.getText().toString().trim(),name.getText().toString().trim());dialog.dismiss();render();}catch(Exception e){error(e);}}});}});dialog.show();
    }
    private void addMachine() {
        LinearLayout content=column();pad(content,24,10,24,0);final EditText n=input(content,"机台号码","143-003",InputType.TYPE_CLASS_TEXT),label=input(content,"机台备注","例如：门店 / 摆放位置",InputType.TYPE_CLASS_TEXT);
        final AlertDialog dialog=new AlertDialog.Builder(this).setTitle("新增机台").setView(content).setNegativeButton("取消",null).setPositiveButton("新增",null).create();dialog.setOnShowListener(new DialogInterface.OnShowListener(){public void onShow(DialogInterface d){dialog.getButton(-1).setOnClickListener(new View.OnClickListener(){public void onClick(View v){try{String num=DecodeRules.number(n.getText().toString());String alias=label.getText().toString().trim();store.addMachine(gameId,num,alias.length()==0?num:alias);dialog.dismiss();render();}catch(Exception e){error(e);}}});}});dialog.show();
    }
    private void renameMachine() {
        final EditText name=new EditText(this);name.setText(store.machine(gameId,number).optString("name"));
        final AlertDialog dialog=new AlertDialog.Builder(this).setTitle("机台备注").setView(name).setNegativeButton("取消",null).setPositiveButton("保存",null).create();dialog.setOnShowListener(new DialogInterface.OnShowListener(){public void onShow(DialogInterface d){dialog.getButton(-1).setOnClickListener(new View.OnClickListener(){public void onClick(View v){try{store.rename(gameId,number,name.getText().toString());dialog.dismiss();render();}catch(Exception e){error(e);}}});}});dialog.show();
    }
    private void chooseExport() {
        if(busy)return;final String[] g={null},m={null};
        java.util.ArrayList<String> options=new java.util.ArrayList<String>();options.add("全部游戏");
        if(gameId!=null && !page.equals("games")) options.add("当前游戏："+store.game(gameId).optString("name"));
        if(number!=null && (page.equals("machine") || page.equals("form") || page.equals("record"))) options.add("当前机台："+number);
        new AlertDialog.Builder(this).setTitle("导出范围").setItems(options.toArray(new String[0]),new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int which){if(which>=1)g[0]=gameId;if(which==2)m[0]=number;exportFormat(g[0],m[0]);}}).show();
    }
    private void exportFormat(final String game,final String machine) {
        new AlertDialog.Builder(this).setTitle("导出格式").setItems(new String[]{"互传账本（JSON，可导入合并）","账目表格（CSV）"},new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,final int which){
            runTask("正在准备导出",new Work(){public String run() throws Exception {
                JSONObject snapshot=store.snapshot(game,machine);Transfer.validate(snapshot);
                String data=which==0?Transfer.encode(snapshot):Transfer.csv(snapshot);
                byte[] bytes=data.getBytes("UTF-8");if(bytes.length>Transfer.LIMIT)throw new IllegalArgumentException("导出超过10MB，请缩小范围");
                OutputStream out=new FileOutputStream(new File(getCacheDir(),"export.pending"));try{out.write(bytes);}finally{out.close();}return Integer.toString(which);
            }},new Done(){public void accept(String value){
                Intent intent=new Intent(Intent.ACTION_CREATE_DOCUMENT);intent.addCategory(Intent.CATEGORY_OPENABLE);intent.setType(which==0?"application/json":"text/csv");
                intent.putExtra(Intent.EXTRA_TITLE,"机台账本_"+(machine!=null?machine:game!=null?game:"全部")+"_"+new SimpleDateFormat("yyyyMMdd_HHmmss",Locale.US).format(new Date())+(which==0?".json":".csv"));
                try{startActivityForResult(intent,EXPORT);}catch(Exception e){error(e);}
            }});
        }}).show();
    }
    private void chooseImport() {
        if(busy)return;Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT);intent.addCategory(Intent.CATEGORY_OPENABLE);intent.setType("*/*");
        try{startActivityForResult(intent,IMPORT);}catch(Exception e){error(e);}
    }
    private void chooseRuleImport(){
        if(busy)return;Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT);intent.addCategory(Intent.CATEGORY_OPENABLE);intent.setType("*/*");
        try{startActivityForResult(intent,RULE_IMPORT);}catch(Exception e){error(e);}
    }
    private void exportTemplate(){
        runTask("正在准备模板",new Work(){public String run() throws Exception{
            InputStream in=getAssets().open("new-game-template.json");JSONObject template;try{template=Transfer.readJson(in,65536);}finally{in.close();}
            Transfer.validateRuleFile(template);OutputStream out=new FileOutputStream(new File(getCacheDir(),"export.pending"));
            try{out.write(template.toString(2).getBytes("UTF-8"));}finally{out.close();}return "";
        }},new Done(){public void accept(String ignored){
            Intent intent=new Intent(Intent.ACTION_CREATE_DOCUMENT);intent.addCategory(Intent.CATEGORY_OPENABLE);intent.setType("application/json");intent.putExtra(Intent.EXTRA_TITLE,"新游戏打码规则模板.json");
            try{startActivityForResult(intent,EXPORT);}catch(Exception e){error(e);}
        }});
    }
    @Override public void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);if(result!=RESULT_OK || data==null || data.getData()==null)return;final Uri uri=data.getData();
        if(request==EXPORT) runTask("正在写入文件",new Work(){public String run() throws Exception {
            InputStream input=new FileInputStream(new File(getCacheDir(),"export.pending"));OutputStream output=getContentResolver().openOutputStream(uri,"wt");
            if(output==null){input.close();throw new IllegalStateException("无法写入所选位置");}
            try{byte[] buf=new byte[8192];int n;while((n=input.read(buf))!=-1)output.write(buf,0,n);output.flush();}finally{input.close();output.close();}return "导出成功";
        }},new Done(){public void accept(String value){toast(value);}});
        else if(request==RULE_IMPORT)runTask("正在校验规则与测试样例",new Work(){public String run() throws Exception{
            InputStream in=getContentResolver().openInputStream(uri);if(in==null)throw new IllegalStateException("无法读取文件");
            JSONObject file;try{file=Transfer.readJson(in,65536);}finally{in.close();}Transfer.validateRuleFile(file);return file.toString();
        }},new Done(){public void accept(String value){try{
            final JSONObject file=new JSONObject(value);RuleTemplate rule=Transfer.validateRuleFile(file);JSONObject g=file.getJSONObject("game");JSONObject old=store.game(g.getString("id"));
            new AlertDialog.Builder(MainActivity.this).setTitle("导入游戏规则？").setMessage(g.getString("name")+"\n"+rule.json.getString("name")+"\n规则："+rule.id()+" / 版本 "+rule.json.getInt("version")+"\n字段 "+rule.fields().length()+" 项，测试样例全部通过。\n"+(old==null?"将新建游戏。":"将为现有游戏选择此规则，保留名称及历史记录。")+"\n测试通过不代表规则与机器匹配，请先核对固件。")
                .setNegativeButton("取消",null).setPositiveButton("导入",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){try{store.importRule(file);gameId=file.getJSONObject("game").getString("id");number=null;navigate("machines");toast("规则已导入");}catch(Exception e){error(e);}}}).show();
        }catch(Exception e){error(e);}}});
        else if(request==IMPORT) runTask("正在校验文件",new Work(){public String run() throws Exception {
            InputStream input=getContentResolver().openInputStream(uri);if(input==null)throw new IllegalStateException("无法读取文件");
            try{return Transfer.decode(input).toString();}finally{input.close();}
        }},new Done(){public void accept(String value){try {
            final JSONObject payload=new JSONObject(value);
            new AlertDialog.Builder(MainActivity.this).setTitle("合并到本机账本？").setMessage("游戏 "+payload.getJSONArray("games").length()+" 类，机台 "+payload.getJSONArray("machines").length()+" 台，报账 "+payload.getJSONArray("reports").length()+" 笔。\n重复记录不重复计入，名称冲突保留本机。")
                .setNegativeButton("取消",null).setPositiveButton("合并",new DialogInterface.OnClickListener(){public void onClick(DialogInterface d,int w){runTask("正在合并账本",new Work(){public String run() throws Exception{return store.merge(payload);}},new Done(){public void accept(String summary){render();new AlertDialog.Builder(MainActivity.this).setTitle("合并完成").setMessage(summary).setPositiveButton("确定",null).show();}});}}).show();
        }catch(Exception e){error(e);}}});
    }
    private interface Work {String run() throws Exception;}
    private interface Done {void accept(String result);}
    private void runTask(String message,final Work work,final Done done) {
        if(busy)return;busy=true;toast(message);
        new Thread(new Runnable(){public void run(){try{final String result=work.run();runOnUiThread(new Runnable(){public void run(){busy=false;if(!isFinishing() && !isDestroyed())done.accept(result);}});}catch(final Exception e){runOnUiThread(new Runnable(){public void run(){busy=false;if(!isFinishing() && !isDestroyed())error(e);}});}}},"ledger-files").start();
    }
    private void toast(String value) {Toast.makeText(this,value,Toast.LENGTH_SHORT).show();}
    private void error(Exception e) {String message=e instanceof android.database.sqlite.SQLiteConstraintException?"该号码已存在，请核对游戏和机台号":e.getMessage();new AlertDialog.Builder(this).setTitle("未完成").setMessage(message==null?"操作失败，请重试":message).setPositiveButton("确定",null).show();}
}
