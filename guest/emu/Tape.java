package emu;

import java.io.RandomAccessFile;
import java.nio.Buffer;
import java.nio.ByteBuffer;
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.nio.ShortBuffer;
import java.util.HashMap;

/**
 * Writes calls to the emulator's output partition (-Demu.tape=/dev/...). Little endian. Record: u16 function number,
 * i32 context, then the arguments. A function's first use is announced by u16 0xffff, its name and one letter per argument:
 * i int, f float, d double, z boolean, l long, s text, I int[], F float[], B bytes, n null. Arrays and texts: i32 length first.
 */
final class Tape {
    private static final HashMap known = new HashMap();
    private static RandomAccessFile out; private static boolean off;
    private static byte[] buf = new byte[65536]; private static int n; private static long total;
    /** Drawn while it runs: every picture is pushed to the partition and its end told on the console. */
    private static final boolean LIVE = System.getProperty("emu.live") != null;
    private static final long MAX = 0x10000000L - 0x100000L;

    static synchronized void call(String f, Object[] a, int ctx) {
        if (off) return;
        try {
            if (out == null) { String p = System.getProperty("emu.tape"); if (p == null) { off = true; return; } out = new RandomAccessFile(p, "rw"); n = 0; u32(0x45504154); }
            StringBuffer t = new StringBuffer(); for (int i = 0; i < a.length; i++) t.append(kind(a[i]));
            String key = f + ' ' + t; Integer id = (Integer) known.get(key);
            if (id == null) { known.put(key, id = new Integer(known.size() + 1)); u16(0xffff); u16(id.intValue()); text(f); text(t.toString()); }
            u16(id.intValue()); u32(ctx);
            for (int i = 0; i < a.length; i++) {
                Object o = a[i];
                switch (t.charAt(i)) {
                case 'i': case 'z': u32(o instanceof Integer ? ((Integer) o).intValue() : ((Boolean) o).booleanValue() ? 1 : 0); break;
                case 'f': u32(Float.floatToIntBits(((Float) o).floatValue())); break;
                case 'd': { long v = Double.doubleToLongBits(((Double) o).doubleValue()); u32((int) v); u32((int) (v >>> 32)); break; }
                case 'l': { long v = ((Long) o).longValue(); u32((int) v); u32((int) (v >>> 32)); break; }
                case 's': text((String) o); break;
                case 'I': { int[] v = (int[]) o; int s = from(a, i, v.length); u32(v.length - s); for (int k = s; k < v.length; k++) u32(v[k]); break; }
                case 'F': { float[] v = (float[]) o; int s = from(a, i, v.length); u32(v.length - s); for (int k = s; k < v.length; k++) u32(Float.floatToIntBits(v[k])); break; }
                case 'B': bytes((Buffer) o); break;
                }
            }
            if ("emuSwap".equals(f)) { flush(); if (LIVE) { out.getFD().sync(); System.out.println("[tape " + total + "]"); } }
        } catch (Throwable e) { off = true; Car.say("tape stopped after " + total + ": " + e); }
    }


    private static int from(Object[] a, int i, int len) { return i + 1 < a.length && a[i + 1] instanceof Integer ? Math.min(((Integer) a[i + 1]).intValue(), len) : 0; }

    private static char kind(Object o) {
        return o == null ? 'n' : o instanceof Integer ? 'i' : o instanceof Float ? 'f' : o instanceof Double ? 'd' : o instanceof Boolean ? 'z' : o instanceof Long ? 'l' : o instanceof String ? 's' : o instanceof int[] ? 'I' : o instanceof float[] ? 'F' : o instanceof Buffer ? 'B' : 'n';
    }

    private static void bytes(Buffer b) throws Exception {
        int at = b.position(); // the unit's class library has no duplicate(): read, then put the position back
        if (b instanceof ByteBuffer) { ByteBuffer d = (ByteBuffer) b; int l = d.remaining(); u32(l); while (l > 0) { if (n == buf.length) flush(); int c = Math.min(l, buf.length - n); d.get(buf, n, c); n += c; l -= c; } b.position(at); }
        else if (b instanceof FloatBuffer) { FloatBuffer d = (FloatBuffer) b; u32(d.remaining() * 4); while (d.hasRemaining()) u32(Float.floatToIntBits(d.get())); b.position(at); }
        else if (b instanceof IntBuffer) { IntBuffer d = (IntBuffer) b; u32(d.remaining() * 4); while (d.hasRemaining()) u32(d.get()); b.position(at); }
        else if (b instanceof ShortBuffer) { ShortBuffer d = (ShortBuffer) b; u32(d.remaining() * 2); while (d.hasRemaining()) u16(d.get() & 0xffff); b.position(at); }
        else { u32(0); Car.say("tape: " + b.getClass()); }
    }

    private static void text(String s) throws Exception { byte[] b = s.getBytes("ISO8859_1"); u32(b.length); for (int i = 0; i < b.length; i++) u8(b[i]); }
    private static void u32(int v) throws Exception { u8(v); u8(v >> 8); u8(v >> 16); u8(v >> 24); }
    private static void u16(int v) throws Exception { u8(v); u8(v >> 8); }
    private static void u8(int v) throws Exception { if (n == buf.length) flush(); buf[n++] = (byte) v; }

    /** The end of the tape is a zero function number, overwritten by the next flush. */
    private static void flush() throws Exception {
        if (total + n > MAX) throw new Exception("full");
        out.seek(total); out.write(buf, 0, n); total += n; n = 0;
    }
}
