package com.example.animalrace.updater;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

public final class UpgradeReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        Intent service = new Intent(context, UpgradeService.class);
        service.putExtra(UpgradeService.EXTRA_TRIGGER,
            intent == null ? "UNKNOWN" : intent.getAction());
        context.startService(service);
    }
}

