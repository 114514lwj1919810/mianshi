package com.local.machineledger;

import java.math.BigDecimal;
import java.math.BigInteger;
import java.security.MessageDigest;
import java.util.Locale;

public final class DecodeRules {
    public static final String ANIMAL_V2="animal-report-v2";
    private static final BigInteger MOD=BigInteger.valueOf(100000000L);
    private DecodeRules() { }

    public interface Decoder { String code(Input input); }
    public static Decoder decoder(String id) {
        if(!ANIMAL_V2.equals(id)) throw new IllegalArgumentException("此游戏尚未配置解码规则");
        return new Decoder() {
            public String code(Input p) {
                long[] values={p.minutes,Long.parseLong(p.number),p.total,p.current,p.count,p.check};
                int[] multipliers={37,17,29,13,97,7};
                BigInteger value=BigInteger.valueOf(31415926L);
                for(int i=0;i<values.length;i++) value=value.add(BigInteger.valueOf(values[i]).multiply(BigInteger.valueOf(multipliers[i])));
                return String.format(Locale.US,"%08d",value.mod(MOD).longValue());
            }
        };
    }
    public static String number(String value) {
        String result=value.trim().replace("-", "");
        if(!result.matches("[0-9]{1,8}")) throw new IllegalArgumentException("机台号须为1～8位数字，可包含连字符");
        if(Long.parseLong(result)==0) throw new IllegalArgumentException("机台号不能全为0");
        return result;
    }
    public static long unsigned(String value,String label) {
        if(!value.matches("[0-9]{1,10}")) throw new IllegalArgumentException(label+"须为非负整数");
        long result=Long.parseLong(value);
        if(result>4294967295L) throw new IllegalArgumentException(label+"超出设备范围");
        return result;
    }
    public static long cents(String text) {
        if(!text.matches("-?[0-9]{1,17}(\\.[0-9]{1,2})?")) throw new IllegalArgumentException("账目须为数字，最多两位小数");
        try {
            BigInteger value=new BigDecimal(text).movePointRight(2).toBigIntegerExact();
            if(value.compareTo(BigInteger.valueOf(Long.MIN_VALUE))<0 || value.compareTo(BigInteger.valueOf(Long.MAX_VALUE))>0)
                throw new ArithmeticException();
            return value.longValue();
        }
        catch(ArithmeticException error) { throw new IllegalArgumentException("账目数值超出范围"); }
    }
    public static String money(long cents) { return BigDecimal.valueOf(cents,2).toPlainString(); }
    public static String hash(String text) {
        try {
            byte[] digest=MessageDigest.getInstance("SHA-256").digest(text.getBytes("UTF-8"));
            StringBuilder out=new StringBuilder();
            for(byte b:digest) out.append(String.format(Locale.US,"%02x",b&255));
            return out.toString();
        } catch(Exception error) { throw new IllegalStateException(error); }
    }
    public static final class Input {
        public final String number;
        public final long minutes,total,current,count,check;
        public Input(String n,String t,String a,String c,String r,String k) {
            number=DecodeRules.number(n); minutes=unsigned(t,"时间"); total=cents(a); current=cents(c); count=unsigned(r,"报账次数");
            if(!k.matches("[0-9]{8}")) throw new IllegalArgumentException("校验码须为8位数字，保留前导0");
            check=Long.parseLong(k);
        }
        public String identity(String game,String mode,String algorithm) {
            return hash(game+"\n"+number+"\n"+mode+"\n"+algorithm+"\n"+minutes+"\n"+total+"\n"+current+"\n"+count+"\n"+check);
        }
    }
}
