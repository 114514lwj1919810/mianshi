package com.example.animalrace.updater;

import android.app.Service;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileWriter;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.atomic.AtomicBoolean;

public final class UpgradeService extends Service {
    public static final String EXTRA_TRIGGER = "trigger";

    private static final String GAME_PACKAGE = "com.example.animalrace";
    private static final String GAME_ACTIVITY =
        "com.example.animalrace/com.unity3d.player.UnityPlayerActivity";
    private static final String USB_ROOT = "/mnt/usb_storage";
    private static final String PREFS = "updater";
    private static final String LAST_HASH = "last_success_sha256";
    private static final AtomicBoolean RUNNING = new AtomicBoolean(false);

    private Handler mainHandler;
    private boolean combined;
    private int gdPercent,apkPercent;

    @Override
    public void onCreate() {
        super.onCreate();
        mainHandler = new Handler(Looper.getMainLooper());
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        final String trigger = intent == null ? "UNKNOWN" :
            intent.getStringExtra(EXTRA_TRIGGER);
        if (RUNNING.compareAndSet(false, true)) {
            new Thread(new Runnable() {
                @Override public void run() {
                    try {
                        Thread.sleep(1800L);
                        process(trigger == null ? "UNKNOWN" : trigger);
                    } catch (Throwable error) {
                        log(null, "UNEXPECTED " + error.toString());
                        launchGame();
                    } finally {
                        RUNNING.set(false);
                        stopSelf();
                    }
                }
            }, "AnimalRaceUpdater").start();
        }
        return START_STICKY;
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    private void process(String trigger) {
        PowerManager.WakeLock wakeLock = null;
        final File card=findUartCard();
        final File source=newerApk(findUpgradeApk(card));
        final FutureTask<Void> apkTask=new FutureTask<Void>(new Callable<Void>() {
            @Override public Void call() throws Exception { installGameApk(source); return null; }
        });
        final AtomicBoolean apkStarted=new AtomicBoolean(false);
        try {
            restoreGameEntry();
            PowerManager power = (PowerManager)getSystemService(Context.POWER_SERVICE);
            wakeLock = power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,
                "AnimalRaceUpdater:upgrade");
            wakeLock.acquire(600000L);

            UartFirmware firmware=card==null?null:new UartFirmware(card);
            if(firmware!=null && firmware.release()==gameRelease()) {
                log(null,"SKIP_GD_SAME release="+firmware.release());
                firmware=null;
            }
            combined=firmware!=null && source!=null;
            gdPercent=apkPercent=0;
            if(firmware!=null) {
                lockGameEntry();
                boolean complete=false;
                for(String port:UartFirmware.PORTS) {
                    String options=" stty -F "+port+" 115200 raw -echo -ixon -ixoff min 1 time 0";
                    CommandResult configured=root("/system/bin/busybox"+options+" || /system/xbin/busybox"+options+
                            " || /system/bin/stty -F "+port+" 115200 raw -echo -ixon -ixoff min 1 time 0");
                    if(configured.exitCode!=0) {log(null,"UART_CONFIG_FAILED "+port+" "+oneLine(configured.output));continue;}
                    if(!new File(port).canRead() || !new File(port).canWrite()) {log(null,"UART_ACCESS_FAILED "+port);continue;}
                    log(null,"UART_PROBE "+port);
                    UpgradeProgressActivity.resetPrompt=false;
                    reportGd("等待连接",2);
                    if(firmware.run(port,new UartFirmware.Progress(){
                        @Override public void show(String stage,int percent){beginProgress();reportGd(stage,percent);}
                        @Override public void resetPrompt(boolean needed){
                            if(needed) beginProgress();
                            UpgradeProgressActivity.resetPrompt=needed;
                        }
                        @Override public void trace(String event){
                            log(null,event);
                            if(source!=null && event.startsWith("UART_WRITE_SLOT "))
                                startApk(apkTask,apkStarted);
                        }
                    })) {complete=true;break;}
                    log(null,"UART_NO_HANDSHAKE "+port);
                }
                if(!complete) throw new IllegalStateException("No compatible GD32 on game UART");
                reportGd("GD32 已确认",100);
                log(null,"UART GD32_CONFIRMED");
            }

            if (source == null) {
                log(null, "NO_APK trigger=" + trigger);
                if(firmware!=null) {
                    if(UpgradeProgressActivity.visible) completeProgress();
                    else launchGame();
                }
                else if (!Intent.ACTION_MEDIA_MOUNTED.equals(trigger) &&
                    !Intent.ACTION_MEDIA_CHECKING.equals(trigger)) launchGame();
                return;
            }
            if(firmware==null) lockGameEntry();
            beginProgress();
            startApk(apkTask,apkStarted);
            apkTask.get();
            completeProgress();
        } catch (Throwable error) {
            if(apkStarted.get()) {
                try { apkTask.get(); }
                catch(Exception apkError) { log(null,"APK_FAILED "+apkError.toString()); }
            }
            toast("升级未全部完成，请检查升级日志");
            log(null, "FAILED " + error.toString());
            launchGame();
        } finally {
            UpgradeProgressActivity.visible=false;
            try { restoreGameEntry(); }
            catch(Exception error) { log(null,"GAME_ENTRY_RESTORE_PENDING "+error.toString()); }
            if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        }
    }

    private long gameRelease() {
        try {
            CommandResult result=root("for f in /data/data/"+GAME_PACKAGE+"/shared_prefs/*.xml; do "+
                "[ -f \"$f\" ] && (/system/bin/busybox grep 'name=\"AnimalRace.Upgrade' \"$f\" 2>/dev/null || "+
                "/system/xbin/busybox grep 'name=\"AnimalRace.Upgrade' \"$f\" 2>/dev/null || grep 'name=\"AnimalRace.Upgrade' \"$f\"); done");
            return UpdateVersions.confirmedRelease(result.output);
        } catch(Exception error) {
            log(null,"GD_VERSION_UNKNOWN "+error);
            return 0;
        }
    }

    private File newerApk(File source) {
        if(source==null) return null;
        try {
            PackageManager manager=getPackageManager();
            PackageInfo info=manager.getPackageArchiveInfo(source.getAbsolutePath(),0);
            int installed=manager.getPackageInfo(GAME_PACKAGE,0).versionCode;
            if(info!=null && GAME_PACKAGE.equals(info.packageName) &&
                    !UpdateVersions.needsApk(info.versionCode,installed)) {
                log(null,"SKIP_APK card="+info.versionCode+" installed="+installed);
                return null;
            }
        } catch(Exception error) { log(null,"APK_VERSION_UNKNOWN "+error); }
        return source;
    }

    private void startApk(FutureTask<Void> task,AtomicBoolean started) {
        if(started.compareAndSet(false,true)) new Thread(task,"AnimalRaceApkInstall").start();
    }

    private void installGameApk(File source) throws Exception {
        reportApk("正在检查安卓 APK",2);
        String hash = sha256(source);
        Validation validation = validate(source);
        if (!validation.valid) {
            log(source,"INVALID reason="+validation.reason+" sha256="+hash);
            throw new IllegalStateException("APK rejected: "+validation.reason);
        }
        if (!UpdateVersions.needsApk(validation.versionCode,getPackageManager().getPackageInfo(GAME_PACKAGE,0).versionCode)
                || hash.equalsIgnoreCase(installedGameHash())) {
            log(source,"SKIP_SAME sha256="+hash);
            reportApk("安卓 APK 已是当前版本",100);
            return;
        }
        SharedPreferences preferences = getSharedPreferences(PREFS, MODE_PRIVATE);
            log(source, "FOUND version=" + validation.versionCode + " sha256=" + hash);

            File staged = new File(getFilesDir(), "pending/AnimalRace.apk");
            copy(source, staged, 5, 84);
            reportApk("正在校验安卓 APK",85);
            String stagedHash = sha256(staged);
            if (!hash.equalsIgnoreCase(stagedHash)) {
                throw new IllegalStateException("staged SHA256 mismatch");
            }

            String command = "cp " + staged.getAbsolutePath() +
                " /data/local/tmp/AnimalRaceUpdater.apk && chmod 644 " +
                "/data/local/tmp/AnimalRaceUpdater.apk && pm install -r " +
                "/data/local/tmp/AnimalRaceUpdater.apk";
            reportApk("正在安装安卓 APK",90);
            CommandResult result = root(command);
            if (result.exitCode != 0 || result.output.indexOf("Success") < 0) {
                log(source, "INSTALL_FAILED exit=" + result.exitCode +
                    " output=" + oneLine(result.output));
                throw new IllegalStateException("APK install failed");
            }

            reportApk("正在确认安卓 APK",99);
            if(!hash.equalsIgnoreCase(installedGameHash()))
                throw new IllegalStateException("Installed APK could not be confirmed");
            preferences.edit().putString(LAST_HASH, hash)
                .putLong("last_success_time", System.currentTimeMillis())
                .putString("last_source", source.getAbsolutePath()).commit();
            markProcessed(source, hash, validation.versionCode);
            log(source, "SUCCESS version=" + validation.versionCode + " sha256=" + hash);
            root("rm -f /data/local/tmp/AnimalRaceUpdater.apk");
            reportApk("安卓 APK 已确认",100);
    }

    // Persist before disabling so boot or service restart can always restore the launcher.
    private static final String GAME_ENTRY_LOCK="upgrade_game_entry_locked";

    private int gameEntryState() {
        return getPackageManager().getComponentEnabledSetting(ComponentName.unflattenFromString(GAME_ACTIVITY));
    }

    private void lockGameEntry() throws Exception {
        int state=gameEntryState();
        if(state!=PackageManager.COMPONENT_ENABLED_STATE_DEFAULT &&
                state!=PackageManager.COMPONENT_ENABLED_STATE_ENABLED)
            throw new IllegalStateException("Game entry already disabled");
        SharedPreferences preferences=getSharedPreferences(PREFS, MODE_PRIVATE);
        if(!preferences.edit().putBoolean(GAME_ENTRY_LOCK,true).commit())
            throw new IllegalStateException("Cannot persist game entry lock");
        CommandResult disabled=root("pm disable "+GAME_ACTIVITY);
        if(disabled.exitCode!=0 || gameEntryState()!=PackageManager.COMPONENT_ENABLED_STATE_DISABLED)
            throw new IllegalStateException("Cannot block game auto-start");
        CommandResult stopped=root("am force-stop "+GAME_PACKAGE);
        if(stopped.exitCode!=0) throw new IllegalStateException("Cannot release game UART");
        log(null,"GAME_ENTRY_LOCKED");
    }

    private void restoreGameEntry() throws Exception {
        SharedPreferences preferences=getSharedPreferences(PREFS, MODE_PRIVATE);
        if(!preferences.getBoolean(GAME_ENTRY_LOCK,false)) return;
        CommandResult restored=root("pm enable "+GAME_ACTIVITY);
        if(restored.exitCode!=0 || gameEntryState()!=PackageManager.COMPONENT_ENABLED_STATE_ENABLED)
            throw new IllegalStateException("Cannot restore game entry");
        if(!preferences.edit().remove(GAME_ENTRY_LOCK).commit())
            throw new IllegalStateException("Cannot clear game entry lock");
        log(null,"GAME_ENTRY_RESTORED");
    }

    private void beginProgress() {
        if(UpgradeProgressActivity.visible) return;
        UpgradeProgressActivity.percent=0;
        UpgradeProgressActivity.resetPrompt=false;
        UpgradeProgressActivity.visible=true;
        mainHandler.post(new Runnable(){@Override public void run(){
            if(UpgradeProgressActivity.visible) startActivity(new Intent(UpgradeService.this,UpgradeProgressActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_SINGLE_TOP));
        }});
    }
    private static void setProgress(int percent) {
        if(percent<UpgradeProgressActivity.percent) return;
        UpgradeProgressActivity.percent=percent;
    }
    private synchronized void reportGd(String stage,int percent) {
        gdPercent=Math.max(gdPercent,percent);
        reportProgress(gdPercent);
    }
    private synchronized void reportApk(String stage,int percent) {
        apkPercent=Math.max(apkPercent,percent);
        reportProgress(apkPercent);
    }
    private void reportProgress(int single) {
        if(combined)
            setProgress(Math.min(99,(80*gdPercent+20*apkPercent)/100));
        else setProgress(Math.min(99,single));
    }
    private void completeProgress() {
        setProgress(100);
        SystemClock.sleep(750L);
        launchGame();
    }
    private File findUartCard() {
        for(File mount:mountPoints()) if(UartFirmware.requested(mount)) return mount;
        return null;
    }
    private List<File> mountPoints() {
        File root = new File(USB_ROOT);
        File[] disks = root.listFiles();
        List<File> mountPoints = new ArrayList<File>();
        if (disks == null) return mountPoints;
        for (File disk : disks) {
            if (!disk.isDirectory()) continue;
            File[] children = disk.listFiles();
            if (children == null || children.length == 0) mountPoints.add(disk);
            else for (File child : children) if (child.isDirectory()) mountPoints.add(child);
        }
        return mountPoints;
    }
    private File findUpgradeApk(File card) {
        for (File mount : card==null?mountPoints():Arrays.asList(card)) {
            File[] candidates = new File[] {
                new File(mount, "IAP/AnimalRace.apk"),
                new File(mount, "IAP/AnimalRace_GD32_V32.apk"),
                new File(mount, "AnimalRace.apk"),
                new File(mount, "AnimalRace_GD32_V32.apk")
            };
            for (File candidate : candidates)
                if (candidate.isFile() && candidate.canRead() && candidate.length() > 0L)
                    return candidate;
        }
        return null;
    }

    private Validation validate(File apk) {
        try {
            PackageManager manager = getPackageManager();
            PackageInfo archive = manager.getPackageArchiveInfo(apk.getAbsolutePath(),
                PackageManager.GET_SIGNATURES);
            if (archive == null) return Validation.fail("not an APK");
            if (!GAME_PACKAGE.equals(archive.packageName))
                return Validation.fail("package=" + archive.packageName);
            PackageInfo installed = manager.getPackageInfo(GAME_PACKAGE,
                PackageManager.GET_SIGNATURES);
            if (!sameSignatures(archive.signatures, installed.signatures))
                return Validation.fail("signature mismatch");
            return Validation.ok(archive.versionCode);
        } catch (Throwable error) {
            return Validation.fail(error.toString());
        }
    }

    private static boolean sameSignatures(Signature[] left, Signature[] right) {
        if (left == null || right == null || left.length != right.length) return false;
        byte[][] a = new byte[left.length][];
        byte[][] b = new byte[right.length][];
        for (int i = 0; i < left.length; i++) a[i] = left[i].toByteArray();
        for (int i = 0; i < right.length; i++) b[i] = right[i].toByteArray();
        Arrays.sort(a, BYTE_ARRAY_COMPARATOR);
        Arrays.sort(b, BYTE_ARRAY_COMPARATOR);
        for (int i = 0; i < a.length; i++) if (!Arrays.equals(a[i], b[i])) return false;
        return true;
    }

    private static final java.util.Comparator<byte[]> BYTE_ARRAY_COMPARATOR =
        new java.util.Comparator<byte[]>() {
            @Override public int compare(byte[] a, byte[] b) {
                int length = Math.min(a.length, b.length);
                for (int i = 0; i < length; i++) {
                    int difference = (a[i] & 255) - (b[i] & 255);
                    if (difference != 0) return difference;
                }
                return a.length - b.length;
            }
        };

    private String installedGameHash() {
        try {
            PackageInfo installed = getPackageManager().getPackageInfo(GAME_PACKAGE, 0);
            return sha256(new File(installed.applicationInfo.sourceDir));
        } catch (Throwable ignored) {
            return "";
        }
    }

    private void copy(File source, File target, int start, int end) throws Exception {
        File parent = target.getParentFile();
        if (!parent.isDirectory() && !parent.mkdirs())
            throw new IllegalStateException("cannot create staging directory");
        FileInputStream input = new FileInputStream(source);
        FileOutputStream output = new FileOutputStream(target, false);
        try {
            byte[] buffer = new byte[65536];
            int count;
            long total=source.length(),copied=0;
            while ((count = input.read(buffer)) > 0) {
                output.write(buffer, 0, count);
                copied+=count;
                reportApk("正在复制安卓 APK",start+(int)((end-start)*Math.min(copied,total)/Math.max(1,total)));
            }
            output.flush();
            output.getFD().sync();
        } finally {
            try { input.close(); } catch (Throwable ignored) {}
            try { output.close(); } catch (Throwable ignored) {}
        }
        target.setReadable(true, false);
    }

    private static String sha256(File file) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        FileInputStream input = new FileInputStream(file);
        try {
            byte[] buffer = new byte[65536];
            int count;
            while ((count = input.read(buffer)) > 0) digest.update(buffer, 0, count);
        } finally {
            input.close();
        }
        StringBuilder text = new StringBuilder(64);
        for (byte value : digest.digest()) text.append(String.format(Locale.US, "%02x", value & 255));
        return text.toString();
    }

    private CommandResult root(String command) throws Exception {
        Process process = new ProcessBuilder("/system/xbin/su", "-c", command)
            .redirectErrorStream(true).start();
        BufferedReader reader = new BufferedReader(new InputStreamReader(process.getInputStream()));
        StringBuilder output = new StringBuilder();
        String line;
        while ((line = reader.readLine()) != null) output.append(line).append('\n');
        int exitCode = process.waitFor();
        reader.close();
        return new CommandResult(exitCode, output.toString());
    }

    private void launchGame() {
        try {
            restoreGameEntry();
            Intent launch = getPackageManager().getLaunchIntentForPackage(GAME_PACKAGE);
            if (launch != null) {
                launch.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP |
                    Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
                startActivity(launch);
                return;
            }
            root("am start -n " + GAME_ACTIVITY);
        } catch (Throwable error) {
            log(null, "START_FAILED " + error.toString());
        }
    }

    private void markProcessed(File source, String hash, int versionCode) {
        File marker = new File(source.getParentFile(), source.getName() + ".processed");
        writeFile(marker, "sha256=" + hash + "\nversionCode=" + versionCode +
            "\ntime=" + timestamp() + "\n", false);
    }

    private synchronized void log(File source, String message) {
        String line = timestamp() + " " + message + "\n";
        writeFile(new File(getFilesDir(), "update.log"), line, true);
        if (source != null) writeFile(new File(source.getParentFile(), "AnimalRaceUpdater.log"), line, true);
    }

    private static void writeFile(File file, String text, boolean append) {
        try {
            FileWriter writer = new FileWriter(file, append);
            writer.write(text);
            writer.flush();
            writer.close();
        } catch (Throwable ignored) {}
    }

    private void toast(final String text) {
        mainHandler.post(new Runnable() {
            @Override public void run() {
                Toast.makeText(UpgradeService.this, text, Toast.LENGTH_LONG).show();
            }
        });
    }

    private static String timestamp() {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date());
    }

    private static String oneLine(String text) {
        return text == null ? "" : text.replace('\r', ' ').replace('\n', ' ').trim();
    }

    private static final class Validation {
        final boolean valid;
        final String reason;
        final int versionCode;
        private Validation(boolean valid, String reason, int versionCode) {
            this.valid = valid; this.reason = reason; this.versionCode = versionCode;
        }
        static Validation ok(int versionCode) { return new Validation(true, "", versionCode); }
        static Validation fail(String reason) { return new Validation(false, reason, 0); }
    }

    private static final class CommandResult {
        final int exitCode;
        final String output;
        CommandResult(int exitCode, String output) {
            this.exitCode = exitCode; this.output = output;
        }
    }
}
