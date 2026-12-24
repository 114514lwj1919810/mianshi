package com.example.animalrace.updater;

import android.os.SystemClock;
import java.io.*;
import java.nio.charset.Charset;
import java.util.zip.CRC32;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class UartFirmware {
    interface Progress {
        void show(String stage,int percent);
        void trace(String event);
        void resetPrompt(boolean needed);
    }
    static final String[] NAMES={"UPDATE.SEC","DEVICES.SEC","APP_A.ENC","APP_B.ENC"};
    static final String[] PORTS={"/dev/ttyS2","/dev/ttyS0"};
    private static final Charset ASCII=Charset.forName("US-ASCII");
    private static final int LIMIT=0x20000;
    private static final Pattern READ=Pattern.compile("IU:([0-3]):([0-9]{1,10}):([0-9]{1,3})");
    private final byte[][] files=new byte[4][];
    private final long release;
    long release() { return release; }

    static boolean requested(File mount) { return new File(mount,"IAP/UART.EN").isFile(); }
    UartFirmware(File mount) throws IOException {
        for(int i=0;i<files.length;i++) {
            File f=new File(new File(mount,"IAP"),NAMES[i]);
            long size=f.length();
            if(size<=0 || size>LIMIT) throw new IOException("Invalid "+NAMES[i]);
            files[i]=new byte[(int)size];
            try(DataInputStream in=new DataInputStream(new FileInputStream(f))){
                in.readFully(files[i]);
                if(in.read()!=-1) throw new IOException("Changed "+NAMES[i]);
            }
        }
        if(files[0].length!=188) throw new IOException("Invalid manifest size");
        release=le32(files[0],12);
        if(release==0 || le32(files[0],20)!=files[2].length || le32(files[0],28)!=files[3].length)
            throw new IOException("Manifest sizes do not match");
    }
    private static long le32(byte[] b,int p) {
        return (b[p]&255L)|((b[p+1]&255L)<<8)|((b[p+2]&255L)<<16)|((b[p+3]&255L)<<24);
    }
    private static void put(byte[] b,int p,long v,int n) {
        for(int i=0;i<n;i++) b[p+i]=(byte)(v>>(8*i));
    }
    static byte[] frame(int id,long offset,byte[] data,int start,int count) {
        CRC32 crc=new CRC32(); crc.update(data,start,count);
        byte[] packet=new byte[12+count];
        packet[0]=(byte)0xa6;packet[1]=(byte)id;
        put(packet,2,offset,4);put(packet,6,count,2);put(packet,8,crc.getValue(),4);
        System.arraycopy(data,start,packet,12,count);
        return packet;
    }
    private static void send(OutputStream out,String text) throws IOException {
        out.write(("\n"+text+"\n").getBytes(ASCII));out.flush();
    }

    private static void sendFrame(OutputStream out,byte[] packet) throws IOException {
        for(int offset=0;offset<packet.length;offset+=64) {
            if(offset!=0) SystemClock.sleep(2);
            out.write(packet,offset,Math.min(64,packet.length-offset));
        }
        out.flush();
    }

    static long[] parseRead(String message) {
        Matcher m=READ.matcher(message);
        if(!m.matches()) return null;
        long offset=Long.parseLong(m.group(2));
        int count=Integer.parseInt(m.group(3));
        if(offset>0xffffffffL || count<1 || count>512) return null;
        return new long[]{Integer.parseInt(m.group(1)),offset,count};
    }

    boolean run(String port,Progress progress) throws IOException {
        try(InputStream in=new FileInputStream(port);OutputStream out=new FileOutputStream(port)){
            long probeStarted=SystemClock.elapsedRealtime();
            long probeUntil=probeStarted+("/dev/ttyS2".equals(port)?30000L:4000L);
            long deadline=probeUntil,next=0;
            boolean found=false,started=false,trial=false;
            int selected=-1,checks=0,programmed=0,badFrames=0;
            long lastRequest=0;
            int[] verified=new int[4];
            StringBuilder line=new StringBuilder();
            while(SystemClock.elapsedRealtime()<deadline) {
                long now=SystemClock.elapsedRealtime();
                if(!found && now-probeStarted>=4000L) progress.resetPrompt(true);
                boolean queryApp=trial || (selected>=2 && programmed==files[selected].length &&
                        lastRequest!=0 && now-lastRequest>=5000L);
                if(now>=next && (!started || queryApp)) {
                    if(queryApp) send(out,"IAP_STATUS");
                    else if(!found) {send(out,"IAP_ENTER:"+release);send(out,"IAP_BOOT");}
                    else send(out,"IAP_BOOT");
                    next=now+180;
                }
                if(in.available()==0) {SystemClock.sleep(4);continue;}
                int value=in.read();
                if(value<0) throw new IOException("UART closed");
                if(value=='\r') continue;
                if(value!='\n') {
                    if(line.length()<1024) line.append((char)value);
                    else line.setLength(0);
                    continue;
                }
                String msg=line.toString();line.setLength(0);
                if(msg.equals("IAP_RESET")) {
                    progress.resetPrompt(false);
                    progress.trace("UART_RESET_ACK");
                    if(!found) deadline=now+120000L;
                    found=true;continue;
                }
                if(msg.equals("IAP_BUSY")) throw new IOException("GD32 busy or balance is not zero");
                if(msg.equals("IAP_OLDER")) throw new IOException("GD32 refuses older release");
                if(msg.equals("IAP_SAME")) {
                    progress.resetPrompt(false);
                    progress.trace("UART_SAME_RELEASE");
                    deadline=now+120000L;found=started=trial=true;continue;
                }
                if(msg.equals("IAP_BEGIN")) {
                    progress.resetPrompt(false);
                    progress.trace("UART_BOOT_HANDSHAKE");
                    deadline=now+300000L;
                    found=started=true;progress.show("正在验证 GD32 升级包",5);continue;
                }
                if(msg.startsWith("IAP_WRITE:")) {
                    if(!msg.equals("IAP_WRITE:2") && !msg.equals("IAP_WRITE:3")) continue;
                    selected=msg.charAt(10)-'0';
                    progress.trace("UART_WRITE_SLOT "+(selected==2?"A":"B"));
                    progress.show("正在写入 GD32",60);continue;
                }
                if(msg.equals("IAP_FAILED")) throw new IOException("GD32 rejected or could not write the package");
                if(msg.startsWith("UART_READ_FAIL:")) progress.trace(msg);
                if(msg.equals("IAP_TRIAL")) {
                    progress.trace("UART_TRIAL");
                    trial=true;progress.show("等待启动确认和清账",95);continue;
                }
                if(found && msg.equals("IAP_APP:"+release+":1")) return true;
                if(!trial && msg.startsWith("IU:")) {
                    long[] request=parseRead(msg);
                    if(request==null) {
                        if(++badFrames<=8) progress.trace("UART_BAD_REQUEST "+msg.replaceAll("[^ -~]","?").substring(0,Math.min(64,msg.length())));
                        continue;
                    }
                    int id=(int)request[0],n=(int)request[2];
                    long offset=request[1];
                    byte[] data=files[id];
                    if(offset==0xffffffffL ? n!=4 : offset>data.length-n) {
                        if(++badFrames<=8) progress.trace("UART_BAD_RANGE id="+id+" offset="+offset+" bytes="+n);
                        continue;
                    }
                    if(!started) {
                        progress.resetPrompt(false);
                        progress.trace("UART_BOOT_REQUEST_WITHOUT_BANNER");
                        deadline=now+300000L;found=started=true;
                        progress.show("正在验证 GD32 升级包",5);
                    }
                    lastRequest=now;
                    if(offset==0xffffffffL && n==4) {
                        progress.trace("UART_FILE "+NAMES[id]+" bytes="+data.length);
                        byte[] size=new byte[4];put(size,0,data.length,4);sendFrame(out,frame(id,offset,size,0,n));
                    } else {
                        sendFrame(out,frame(id,offset,data,(int)offset,n));
                        int end=(int)offset+n;
                        if(id==selected) {
                            programmed=Math.max(programmed,end);
                            progress.show("正在传输并写入 GD32",60+34*(int)offset/data.length);
                        } else if(id>=2) {
                            if(end>verified[id]) {checks+=end-verified[id];verified[id]=end;}
                            progress.show("正在验证 GD32 升级包",5+54*checks/(files[2].length+files[3].length));
                        }
                    }
                }
            }
            if(found) throw new IOException("GD32 timeout trial="+trial+" slot="+selected+
                    " verifiedBytes="+checks+" writtenBytes="+programmed+" badFrames="+badFrames+
                    " idleMs="+(lastRequest==0?-1:SystemClock.elapsedRealtime()-lastRequest));
            return false;
        }
    }
}
