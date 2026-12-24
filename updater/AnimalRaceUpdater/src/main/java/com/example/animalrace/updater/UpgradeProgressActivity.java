package com.example.animalrace.updater;

import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.graphics.Color;
import android.graphics.drawable.ClipDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.*;

public final class UpgradeProgressActivity extends Activity {
    static volatile int percent;
    static volatile boolean visible;
    static volatile boolean resetPrompt;
    private final Handler handler=new Handler();
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        LinearLayout layout=new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(Color.rgb(16,25,39));
        final TextView title=new TextView(this);title.setTextColor(Color.WHITE);title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        final TextView hint=new TextView(this);
        hint.setGravity(Gravity.CENTER);hint.setTextColor(Color.WHITE);hint.setTextSize(18);
        final ProgressBar bar=new ProgressBar(this,null,android.R.attr.progressBarStyleHorizontal);
        bar.setMax(100);
        bar.setIndeterminate(false);
        LayerDrawable track=new LayerDrawable(new Drawable[]{
            rounded(Color.rgb(48,64,70)),
            new ClipDrawable(rounded(Color.rgb(52,211,103)),Gravity.LEFT,ClipDrawable.HORIZONTAL)
        });
        track.setId(0,android.R.id.background);
        track.setId(1,android.R.id.progress);
        bar.setProgressDrawable(track);
        int width=getResources().getDisplayMetrics().widthPixels*2/3;
        layout.addView(title,new LinearLayout.LayoutParams(width,100));
        layout.addView(bar,new LinearLayout.LayoutParams(width,24));
        layout.addView(hint,new LinearLayout.LayoutParams(width,56));
        setContentView(layout);
        handler.post(new Runnable(){public void run(){
            if(!visible){finish();return;}
            title.setText("正在升级中 "+percent+"%");bar.setProgress(percent);
            hint.setText(resetPrompt?"请按一下复位键":"");
            handler.postDelayed(this,150);
        }});
    }
    private GradientDrawable rounded(int color) {
        GradientDrawable shape=new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(5*getResources().getDisplayMetrics().density);
        return shape;
    }
    @Override public void onBackPressed() { }
    @Override protected void onDestroy(){handler.removeCallbacksAndMessages(null);super.onDestroy();}
}
