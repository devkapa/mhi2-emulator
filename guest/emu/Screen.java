package emu;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.HashMap;
import java.util.Hashtable;
import java.util.StringTokenizer;
import java.util.Vector;
import java.nio.IntBuffer;
import de.vw.mib.graphics.display.spi.DisplaySPI;
import javax.media.opengl.AbstractGraphicsConfiguration;
import javax.media.opengl.AbstractGraphicsDevice;
import javax.media.opengl.GL;
import javax.media.opengl.GLCapabilities;
import javax.media.opengl.GLCapabilitiesChooser;
import javax.media.opengl.GLContext;
import javax.media.opengl.GLDrawable;
import javax.media.opengl.GLDrawableFactory;
import javax.media.opengl.GLPbuffer;
import org.osgi.framework.BundleActivator;
import org.osgi.framework.BundleContext;

/**
 * A screen without a graphics chip. It is the HMI's display bundle and its OpenGL factory
 * (-Dopengl.factory.class.name=emu.Screen): every OpenGL call succeeds and is written to the emulator's output partition,
 * from which glreplay draws the pictures on the Mac.
 */
public final class Screen extends GLDrawableFactory implements BundleActivator {
    static volatile boolean drawn;   // there has been a picture
    static final int W = Integer.getInteger("emu.width", 1280).intValue(), H = Integer.getInteger("emu.height", 640).intValue();

    public Screen() { }

    // ---- display bundle
    public void start(BundleContext c) {
        Object o = Proxy.newProxyInstance(Screen.class.getClassLoader(), new Class[] { DisplaySPI.class }, new InvocationHandler() {
            public Object invoke(Object self, Method m, Object[] a) {
                String n = m.getName();
                if (m.getDeclaringClass() == Object.class) return "hashCode".equals(n) ? (Object) new Integer(1) : "equals".equals(n) ? (Object) new Boolean(self == a[0]) : "display";
                return "getNativeDisplayableHandle".equals(n) ? a[0] : Car.deflt(m.getReturnType(), null);
            }
        });
        c.registerService(DisplaySPI.class.getName(), o, new Hashtable());
        Car.say("screen " + W + "x" + H);
    }

    public void stop(BundleContext c) { }

    // ---- OpenGL factory
    public AbstractGraphicsConfiguration chooseGraphicsConfiguration(GLCapabilities c, GLCapabilitiesChooser h, AbstractGraphicsDevice d) { return null; }
    public GLDrawable getGLDrawable(Object window, GLCapabilities c, GLCapabilitiesChooser h) { return new Surface(window, c, W, H); }
    public boolean canCreateGLPbuffer() { return true; }
    public GLPbuffer createGLPbuffer(GLCapabilities c, GLCapabilitiesChooser h, int w, int ht, GLContext s) { return new Surface("pbuffer", c, w, ht); }
    public GLContext createExternalGLContext() { return null; }
    public boolean canCreateExternalGLDrawable() { return false; }
    public GLDrawable createExternalGLDrawable() { return null; }

    static int ids; static final long T0 = System.currentTimeMillis();

    static final class Surface implements GLPbuffer {
        final Object window; final GLCapabilities caps; int w, h; Context ctx; long frames; final int id;
        Surface(Object o, GLCapabilities c, int w, int h) { window = o; caps = c; this.w = w; this.h = h; synchronized (Screen.class) { id = ++ids; } Tape.call("emuSurface", new Object[] { new Integer(id), new Integer(w), new Integer(h) }, 0); Car.say("surface " + id + " = window " + o + " " + w + "x" + h); }
        public GLContext createContext(GLContext share) { return ctx = new Context(this); }
        public void setRealized(boolean b) { }
        public void setSize(int a, int b) { w = a; h = b; }
        public int getWidth() { return w; }
        public int getHeight() { return h; }
        public void swapBuffers() { frames++; drawn = true; if (frames < 4 || frames % 100 == 0) Car.say("frame " + frames + " on surface " + id); Tape.call("emuSwap", new Object[] { new Integer(id), new Integer((int) (System.currentTimeMillis() - T0)) }, 1); }
        public GLCapabilities getChosenGLCapabilities() { return caps; }
        public GLContext getContext() { return ctx; }
        public void bindTexture() { }
        public void releaseTexture() { }
        public void destroy() { }
        public int getFloatingPointMode() { return 0; }
    }

    static final class Context extends GLContext {
        final Surface s; GL gl; final int id; final int[] state = new int[4];
        Context(Surface s) {
            this.s = s; synchronized (Screen.class) { id = ++ids; }
            gl = (GL) Proxy.newProxyInstance(Screen.class.getClassLoader(), new Class[] { GL.class }, new Calls(this));
        }
        public GLDrawable getGLDrawable() { return s; }
        public int makeCurrent() { setCurrent(this); return CONTEXT_CURRENT; }
        public void release() { setCurrent(null); }
        public void copy(GLContext c, int m) { }
        public void destroy() { }
        public boolean isSynchronized() { return false; }
        public void setSynchronized(boolean b) { }
        public GL getGL() { return gl; }
        public void setGL(GL g) { gl = g; }
    }

    /** What a program declares: the HMI asks for it after linking. */
    static final class Program {
        final Vector shaders = new Vector(); final HashMap bound = new HashMap();
        final Vector[] vars = { new Vector(), new Vector() }; // attributes, uniforms: { name, type, count, location }

        Object[] find(int kind, String n) { for (int i = 0; i < vars[kind].size(); i++) if (((Object[]) vars[kind].get(i))[0].equals(n)) return (Object[]) vars[kind].get(i); return null; }

        void link(HashMap sources) {
            vars[0].clear(); vars[1].clear();
            for (int s = 0; s < shaders.size(); s++) scan((String) sources.get(shaders.get(s)));
        }

        /** Follows #ifdef/#ifndef/#else/#endif and finds "attribute|uniform [precision] type name[count];". */
        private void scan(String src) {
            if (src == null) return;
            HashMap def = new HashMap(); Vector on = new Vector(); StringBuffer code = new StringBuffer(); boolean live = true;
            StringTokenizer l = new StringTokenizer(src, "\r\n");
            while (l.hasMoreTokens()) {
                String s = l.nextToken().trim(); int c = s.indexOf("//"); if (c >= 0) s = s.substring(0, c);
                if (s.startsWith("#")) {
                    StringTokenizer t = new StringTokenizer(s.substring(1)); if (!t.hasMoreTokens()) continue;
                    String op = t.nextToken(), n = t.hasMoreTokens() ? t.nextToken() : "";
                    if (op.startsWith("if")) { on.add(new Boolean(live)); boolean v = "ifdef".equals(op) ? def.containsKey(n) : "ifndef".equals(op) ? !def.containsKey(n) : cond(s.substring(s.indexOf("if") + 2), def); live = live && v; on.add(new Boolean(v)); }
                    else if (op.startsWith("el") && on.size() > 1) { boolean v = ((Boolean) on.get(on.size() - 1)).booleanValue(), up = ((Boolean) on.get(on.size() - 2)).booleanValue(); live = up && !v; if (live) on.set(on.size() - 1, Boolean.TRUE); }
                    else if (op.startsWith("endif") && on.size() > 1) { on.remove(on.size() - 1); live = ((Boolean) on.remove(on.size() - 1)).booleanValue(); }
                    else if ("define".equals(op) && live) def.put(n, last(t));
                    else if ("undef".equals(op) && live) def.remove(n);
                    continue;
                }
                if (live) code.append(s).append(' ');
            }
            StringTokenizer t = new StringTokenizer(code.toString(), ";{}");
            while (t.hasMoreTokens()) {
                StringTokenizer w = new StringTokenizer(t.nextToken().replace('[', ' ').replace(']', ' ').replace(',', ' ')); if (!w.hasMoreTokens()) continue;
                String q = w.nextToken(); int kind = "attribute".equals(q) ? 0 : "uniform".equals(q) ? 1 : -1; if (kind < 0 || !w.hasMoreTokens()) continue;
                String ty = null;
                while (w.hasMoreTokens()) { ty = w.nextToken(); for (int k = 0; k < 4 && def.get(ty) != null; k++) ty = (String) def.get(ty); if (ty.length() > 0 && !ty.endsWith("p")) break; }
                Object[] last = null;
                while (w.hasMoreTokens()) {
                    String n = w.nextToken(), v = n; for (int k = 0; k < 4 && def.get(v) instanceof String && ((String) def.get(v)).length() > 0; k++) v = (String) def.get(v);
                    if (v.length() > 0 && Character.isDigit(v.charAt(0))) { if (last != null) last[2] = new Integer(v); continue; }
                    if (find(kind, n) != null) continue;
                    Integer loc = new Integer(vars[kind].size()); if (kind == 0 && bound.get(n) != null) loc = (Integer) bound.get(n);
                    vars[kind].add(last = new Object[] { n, new Integer(type(ty)), new Integer(1), loc });
                }
            }
        }

        /** "#define vector_t highp vec4" -> vec4 */
        private static String last(StringTokenizer t) { String s = ""; while (t.hasMoreTokens()) s = t.nextToken(); return s; }

        private static boolean cond(String s, HashMap def) { int i = s.indexOf("defined"); if (i < 0) return !"0".equals(s.trim()); String n = s.substring(i + 7).replace('(', ' ').replace(')', ' ').trim(); if (n.indexOf(' ') > 0) n = n.substring(0, n.indexOf(' ')); return def.containsKey(n) != (s.lastIndexOf('!', i) >= 0); }

        private static int type(String t) {
            String[] n = { "float", "vec2", "vec3", "vec4", "int", "ivec2", "ivec3", "ivec4", "bool", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4", "sampler2D", "samplerCube" };
            int[] v = { 0x1406, 0x8B50, 0x8B51, 0x8B52, 0x1404, 0x8B53, 0x8B54, 0x8B55, 0x8B56, 0x8B57, 0x8B58, 0x8B59, 0x8B5A, 0x8B5B, 0x8B5C, 0x8B5E, 0x8B60 };
            for (int i = 0; i < n.length; i++) if (n[i].equals(t)) return v[i];
            Car.say("shader type? " + t); return 0x1406;
        }
    }

    /** The OpenGL functions themselves. */
    static final class Calls implements InvocationHandler {
        private static int next = 1; private static final HashMap programs = new HashMap(), sources = new HashMap();
        private final Context ctx;
        Calls(Context c) { ctx = c; }

        private static int i(Object o) { return ((Integer) o).intValue(); }
        private static Object n(int v) { return new Integer(v); }

        public Object invoke(Object self, Method m, Object[] a) {
            String f = m.getName();
            if (m.getDeclaringClass() == Object.class) return "toString".equals(f) ? (Object) "gl" : "hashCode".equals(f) ? n(1) : new Boolean(self == a[0]);
            synchronized (Calls.class) {
                if (f.startsWith("glGen") && a.length > 1) { // names are made here; the replay takes them over
                    for (int k = 0; k < i(a[0]); k++) { if (a[1] instanceof int[]) ((int[]) a[1])[(a.length > 2 ? i(a[2]) : 0) + k] = next++; else ((IntBuffer) a[1]).put(((IntBuffer) a[1]).position() + k, next++); }
                    return null;
                }
                if (f.startsWith("glGet") || f.startsWith("glCheck") || f.startsWith("is")) return ask(f, m, a);
                Object r = Car.deflt(m.getReturnType(), null); Object[] out = a;
                if (f.startsWith("glCreate")) { r = n(next++); out = a == null ? new Object[] { r } : new Object[] { a[0], r }; if (a == null) programs.put(r, new Program()); }
                else if ("glShaderSource".equals(f)) { StringBuffer b = new StringBuffer(); String[] s = (String[]) a[2]; for (int k = 0; k < i(a[1]); k++) b.append(s[k]).append('\n'); sources.put(a[0], b.toString()); out = new Object[] { a[0], b.toString() }; }
                else if ("glAttachShader".equals(f)) ((Program) programs.get(a[0])).shaders.add(a[1]);
                else if ("glBindAttribLocation".equals(f)) ((Program) programs.get(a[0])).bound.put(a[2], a[1]);
                else if ("glLinkProgram".equals(f)) {
                    Program p = (Program) programs.get(a[0]); p.link(sources);
                    for (int k = 0; k < 2; k++) for (int j = 0; j < p.vars[k].size(); j++) { Object[] v = (Object[]) p.vars[k].get(j); Tape.call(k == 0 ? "emuAttrib" : "emuUniform", new Object[] { a[0], v[0], v[3] }, ctx.id); }
                }
                else if ("glBindFramebufferEXT".equals(f)) ctx.state[0] = i(a[1]);
                else if ("glBindRenderbufferEXT".equals(f)) ctx.state[1] = i(a[1]);
                if (f.startsWith("gl")) Tape.call(f, out == null ? new Object[0] : out, ctx.id);
                return r;
            }
        }

        private Object ask(String f, Method m, Object[] a) {
            if ("glGetString".equals(f)) { int w = i(a[0]); return w == 0x1F00 ? "emu" : w == 0x1F01 ? "tape" : w == 0x1F02 ? "OpenGL ES 2.0" : "GL_EXT_framebuffer_object GL_OES_rgb8_rgba8 GL_OES_element_index_uint GL_EXT_texture_compression_s3tc"; }
            if (f.startsWith("glCheckFramebufferStatus")) return n(0x8CD5);
            if ("glGetAttribLocation".equals(f) || "glGetUniformLocation".equals(f)) { Object[] v = ((Program) programs.get(a[0])).find("glGetAttribLocation".equals(f) ? 0 : 1, (String) a[1]); return v == null ? n(-1) : v[3]; }
            if ("glGetActiveAttrib".equals(f) || "glGetActiveUniform".equals(f)) {
                Object[] v = (Object[]) ((Program) programs.get(a[0])).vars["glGetActiveAttrib".equals(f) ? 0 : 1].get(i(a[1]));
                if (!(a[3] instanceof int[])) return null;
                byte[] b = ((String) v[0]).getBytes(); System.arraycopy(b, 0, (byte[]) a[9], i(a[10]), b.length);
                ((int[]) a[3])[i(a[4])] = b.length; ((int[]) a[5])[i(a[6])] = i(v[2]); ((int[]) a[7])[i(a[8])] = i(v[1]); return null;
            }
            if ("glGetProgramiv".equals(f) && a[2] instanceof int[]) {
                Program p = (Program) programs.get(a[0]); int w = i(a[1]);
                ((int[]) a[2])[i(a[3])] = w == 35721 ? p.vars[0].size() : w == 35718 ? p.vars[1].size() : w == 35722 || w == 35719 ? 96 : w == 35716 ? 0 : 1; return null;
            }
            if ("glGetShaderiv".equals(f) && a[2] instanceof int[]) { ((int[]) a[2])[i(a[3])] = i(a[1]) == 35716 ? 0 : 1; return null; }
            if ("glGetIntegerv".equals(f) && a[1] instanceof int[]) {
                int[] r = (int[]) a[1]; int o = i(a[2]);
                switch (i(a[0])) {
                case 0x8CA6: r[o] = ctx.state[0]; break;
                case 0x8CA7: r[o] = ctx.state[1]; break;
                case 0x0D33: case 0x84E8: case 0x851C: r[o] = 2048; break;
                case 0x0D3A: r[o] = 2048; if (r.length > o + 1) r[o + 1] = 2048; break;
                case 0x86A2: r[o] = 4; break;
                case 0x86A3: for (int k = 0; k < 4 && o + k < r.length; k++) r[o + k] = 0x83F0 + k; break;
                case 0x8DFB: case 0x8DFD: r[o] = 256; break;
                default: r[o] = 16;
                }
                return null;
            }
            return m.getReturnType() == Boolean.TYPE ? Boolean.TRUE : Car.deflt(m.getReturnType(), null);
        }
    }
}
