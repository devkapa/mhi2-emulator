package emu;

import java.io.FileInputStream;
import java.io.InputStream;
import java.lang.reflect.Array;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Hashtable;
import java.util.List;
import java.util.Properties;
import org.dsi.ifc.base.ServiceAdmin;
import org.osgi.framework.BundleActivator;
import org.osgi.framework.BundleContext;
import org.osgi.framework.ServiceReference;

/**
 * Stand-in for everything the HMI talks to outside itself (radio processor, native services). Takes the place of the
 * HMI's own DSI adapter bundle: every DSI service the HMI asks for exists at once, tells its attributes as default values
 * and answers each request with the reply of the same name. Values that must not be the default are in car.properties.
 */
public final class Car implements BundleActivator, ServiceAdmin, Runnable {
    static final String PKG = "org.dsi.ifc.";
    private BundleContext ctx;
    private final Properties values = new Properties();
    private final HashMap started = new HashMap(), store = new HashMap();
    private final List queue = new ArrayList();
    private boolean trace;

    public void start(BundleContext c) throws Exception {
        ctx = c;
        String f = System.getProperty("emu.car", "/dev/shmem/car.properties");
        try { InputStream in = new FileInputStream(f); values.load(in); in.close(); } catch (Exception e) { say("no " + f); }
        dev = new Devices(this, values);
        trace = "true".equals(values.getProperty("trace"));
        Thread t = new Thread(this, "emu-car"); t.setDaemon(true); t.start();
        Hashtable p = new Hashtable();
        p.put("DEVICE_NAME", ServiceAdmin.class.getName()); p.put("DEVICE_INSTANCE", "0");
        c.registerService(ServiceAdmin.class.getName(), this, p);
        say("stand-in services ready");
        for (java.util.Iterator i = values.keySet().iterator(); i.hasNext();) {   // later.<seconds>=<action>
            final String k = (String) i.next(); if (!k.startsWith("later.")) continue;
            Thread d = new Thread("emu-later") { public void run() { try { Thread.sleep(Integer.parseInt(k.substring(6)) * 1000L); act(values.getProperty(k)); } catch (Throwable e) { say("later: " + e); } } }; d.setDaemon(true); d.start();
        }
        final String live = System.getProperty("emu.live");   // the serial port the window's commands arrive on, one action per line
        if (live != null) { Thread d = new Thread("emu-live") { public void run() { try {
            java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader(live)); String l; say("commands from " + live);
            while ((l = in.readLine()) != null) { l = l.trim(); if (l.length() > 0) try { act(l); } catch (Throwable e) { say("command: " + l + ": " + e); } }
        } catch (Exception e) { say("commands: " + e); } } }; d.setDaemon(true); d.start(); }
        final String play = System.getProperty("emu.play");
        if (play != null) { Thread d = new Thread("emu-driver") { public void run() { drive(play); } }; d.setDaemon(true); d.start(); }
    }

    public void stop(BundleContext c) { }

    /**
     * The driver's part, one action per line: "<seconds since start> <action>", where the action is one of
     *   tap x y | press x y | release x y | lift x y (ends a press as a tap) | drag x y dx dy | key id | key id state
     *   value i<n>|b<n> ... (writes values of the HMI's model to its messages)
     *   file path text (\\n for a new line; "-" removes it) | Service[/instance].method values
     */
    private void drive(String f) {
        long t0 = System.currentTimeMillis();
        try {
            java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader(f)); String l;
            while ((l = in.readLine()) != null) {
                l = l.trim(); if (l.length() == 0 || l.startsWith("#")) continue;
                int b = l.indexOf(' '); long at = t0 + (long) (Float.parseFloat(l.substring(0, b)) * 1000) - System.currentTimeMillis();
                if (at > 0) Thread.sleep(at);
                l = l.substring(b + 1).trim(); say("driver: " + l);
                try { act(l); } catch (Throwable e) { say("driver: " + e); }
            }
        } catch (Exception e) { say("driver: " + e); }
    }

    private void act(String l) throws Exception {
        int b = l.indexOf(' '); String w = b < 0 ? l : l.substring(0, b), r = b < 0 ? "" : l.substring(b + 1).trim();
        String xy = r.replace(' ', ',');
        // before its first picture the HMI is still being put together: a key then is lost at best, and asking its key code too early breaks its start
        if (!Screen.drawn && " tap press release lift drag key ".indexOf(" " + w + " ") >= 0) { say("not started yet: " + w); return; }
        if (dev.act(w, r)) return;
        if ("trace".equals(w)) trace = "on".equals(r.trim());   // every request and answer in the log
        else if ("tap".equals(w)) { gesture(4, xy); Thread.sleep(120); gesture(1, xy + ",1"); gesture(3, xy); }
        else if ("press".equals(w)) gesture(4, xy);
        else if ("release".equals(w)) gesture(3, xy);
        else if ("lift".equals(w)) { gesture(1, xy + ",1"); gesture(3, xy); }   // after "press" at the same place: a tap
        else if ("drag".equals(w)) gesture(5, xy);
        else if ("key".equals(w)) { if (r.indexOf(' ') > 0) key(xy); else { key(xy + ",1"); key(xy + ",0");   /* one after the other at once: on a busy computer a pause could count as holding the button */ } }
        else if ("turn".equals(w)) act("DSIKeyPanel.updateEncoder2 " + values.getProperty("keyboard", "1") + ",16," + -Integer.parseInt(r.trim()) + ",0,1");   // Audi's big knob: steps, plus = clockwise = down a list (the message counts the other way)
        else if ("value".equals(w)) {   // values of the HMI's own model, by number (i for a whole number, b for true/false)
            Object m = Class.forName("de.vw.mib.hmi.internal.ServiceManagerCommon").getField("modelDatapool").get(null);
            Class i = Class.forName("de.vw.mib.datapool.ModelDatapool"); String[] q = split(xy); String o = "";
            for (int k = 0; k < q.length; k++) o += " " + q[k] + "=" + i.getMethod(q[k].charAt(0) == 'b' ? "getBoolean" : "getInteger", new Class[] { Integer.TYPE }).invoke(m, new Object[] { new Integer(q[k].substring(1)) });
            say("values" + o);
        }
        else if ("file".equals(w)) {
            int c = r.indexOf(' '); String p = c < 0 ? r : r.substring(0, c), t = c < 0 ? "" : r.substring(c + 1);
            if ("-".equals(t)) { new java.io.File(p).delete(); return; }
            StringBuffer o = new StringBuffer(); for (int k = 0; k < t.length(); k++) if (t.charAt(k) == '\\' && k + 1 < t.length() && t.charAt(k + 1) == 'n') { o.append('\n'); k++; } else o.append(t.charAt(k));
            java.io.FileOutputStream out = new java.io.FileOutputStream(p); out.write(o.toString().getBytes("UTF-8")); out.close();
        } else {
            int d = w.indexOf('.'), i = w.indexOf('/'); String s = i > 0 ? w.substring(0, i) : w.substring(0, d); int n = i > 0 ? Integer.parseInt(w.substring(i + 1, d)) : 0;
            Service v; synchronized (started) { v = (Service) live.get(s + "/" + n); } if (v == null) { say("driver: no " + s + "/" + n); return; }
            v.say2(w.substring(d + 1), r, null);
        }
    }

    /** The panel counts coarser than the picture; the HMI multiplies by these two properties. Scripts give picture positions. */
    private static String panel(String v, String prop) { String f = System.getProperty("de.vw.mib.asl.keypanel.touch." + prop); return f == null ? v : String.valueOf(Math.round(Float.parseFloat(v) / Float.parseFloat(f))); }
    private void gesture(int g, String xy) throws Exception { String[] q = split(xy); q[0] = panel(q[0], "scaleX"); q[1] = panel(q[1], "scaleY"); xy = q[0]; for (int k = 1; k < q.length; k++) xy = xy + "," + q[k]; StringBuffer b = new StringBuffer(xy); for (int k = split(xy).length; k < 4; k++) b.append(",0"); act("DSIKeyPanel.updateGesture2 13," + g + ",0,false," + b + ",0,1"); }
    /** The HMI counts a button as held after 1.9 s. Building a page keeps this slower computer busy for up to 3 s, so a short press could become a long one
     *  (Menu: the service mode). Hold times from 1.5 s are three times as long here; "hold=1" in car.properties gives the unit's own. */
    private boolean slow;
    private void slowHold() {
        if (slow) return; slow = true; int f = Integer.parseInt(values.getProperty("hold", "3")); if (f <= 1) return;
        try {
            Object u = Class.forName("de.vw.mib.asl.internal.system.util.SystemKeyUtil").getMethod("getInstance", new Class[0]).invoke(null, new Object[0]);
            Field a = u.getClass().getDeclaredField("longpressTimes"); a.setAccessible(true); Object m = a.get(u); Class c = m.getClass(); Class i = Integer.TYPE;
            int[] k = (int[]) c.getMethod("keysToArray", new Class[0]).invoke(m, new Object[0]);
            for (int n = 0; n < k.length; n++) { int t = ((Integer) c.getMethod("get", new Class[] { i }).invoke(m, new Object[] { new Integer(k[n]) })).intValue(); if (t >= 1500 && t < 5000) c.getMethod("put", new Class[] { i, i }).invoke(m, new Object[] { new Integer(k[n]), new Integer(t * f) }); }
        } catch (Throwable t) { say("hold times stay the unit's: " + t); }
    }
    private void key(String k) throws Exception {   // 13 = the buttons at the screen, 4 = the steering wheel ("key 53@4")
        slowHold();
        String[] p = split(k); int a = p[0].indexOf('@'); String b = values.getProperty("keyboard", "13"); if (a > 0) { b = p[0].substring(a + 1); p[0] = p[0].substring(0, a); }
        act("DSIKeyPanel.updateKey2 " + b + "," + p[0] + "," + p[1] + ",0,1");
    }

    private final HashMap live = new HashMap();
    private Devices dev;
    Service live(String n) { synchronized (started) { return (Service) live.get(n); } }

    /** "emu.up" (seconds until the car starts to talk) is set for the Audi HMI, which has no ASLDatapool to wait for and redirects System.out. */
    private static final Integer UP = Integer.getInteger("emu.up");
    private static final java.io.PrintStream OUT = UP == null ? null : new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true);
    static void say(String s) { (OUT == null ? System.out : OUT).println("[car] " + s); }

    // ---- the services the HMI asks for
    public boolean startService(final String name, final int inst) {
        synchronized (started) { if (started.put(name + "#" + inst, name) != null) return true; }
        if ("off".equals(values.getProperty(simple(name)))) { say("left out: " + simple(name)); return true; }
        post(new Runnable() { public void run() {
            try {
                Class i = Class.forName(name);
                Service v = new Service(i, inst); synchronized (started) { live.put(simple(name) + "/" + inst, v); }
                Object o = Proxy.newProxyInstance(Car.class.getClassLoader(), new Class[] { i }, v);
                Hashtable p = new Hashtable(); p.put("DEVICE_NAME", name); p.put("DEVICE_INSTANCE", new Integer(inst));
                ctx.registerService(name, o, p);
                say("service " + simple(name) + "/" + inst);
            } catch (Throwable t) { say("service " + name + ": " + t); }
        } });
        return true;
    }

    public boolean stopService(String name, int inst) { return true; }

    static String simple(String n) { return n.substring(n.lastIndexOf('.') + 1); }

    // ---- one worker thread, as on the unit replies never come from inside the call
    void post(Runnable r) { synchronized (queue) { queue.add(r); queue.notify(); } }

    // the car's parts need seconds to start; answered at once, the HMI's cluster part would start before the HMI's own data store exists
    private volatile boolean up; private final List early = new ArrayList();
    void whenUp(Runnable r) {
        synchronized (early) { if (!up) { early.add(r); if (early.size() == 1) { Thread t = new Thread("emu-start") { public void run() {
            long t0 = System.currentTimeMillis();
            while (UP == null ? ctx.getServiceReference("de.vw.mib.datapool.ASLDatapool") == null && System.currentTimeMillis() - t0 < 90000 : System.currentTimeMillis() - t0 < UP.intValue() * 1000L) try { Thread.sleep(200); } catch (InterruptedException e) { return; }
            say("the car's parts are up after " + (System.currentTimeMillis() - t0) / 1000 + " s");
            synchronized (early) { up = true; for (int k = 0; k < early.size(); k++) post((Runnable) early.get(k)); early.clear(); }
        } }; t.setDaemon(true); t.start(); } return; } }
        post(r);
    }

    public void run() {
        for (;;) {
            Runnable r;
            synchronized (queue) {
                while (queue.isEmpty()) try { queue.wait(); } catch (InterruptedException e) { return; }
                r = (Runnable) queue.remove(0);
            }
            try { r.run(); } catch (Throwable t) { say("worker: " + t); }
        }
    }

    final class Service implements InvocationHandler {
        final Class ifc, lis; final int inst; final HashMap attrs = new HashMap(), subs = new HashMap();

        Service(Class i, int n) throws ClassNotFoundException {
            ifc = i; inst = n; settings = values.getProperty("car.full") != null && simple(i.getName()).startsWith("DSICar") && !simple(i.getName()).startsWith("DSICarpl");
            lis = Class.forName(i.getName() + "Listener");
            HashMap byName = new HashMap(); Method[] m = lis.getMethods();
            for (int k = 0; k < m.length; k++) if (m[k].getName().startsWith("update")) byName.put(m[k].getName().substring(6).toLowerCase(), m[k]);
            Field[] f = i.getFields();
            for (int k = 0; k < f.length; k++) if (f[k].getName().startsWith("ATTR_")) try {
                Object u = byName.get(f[k].getName().substring(5).toLowerCase());
                if (u != null) attrs.put(f[k].get(null), u);
            } catch (IllegalAccessException e) { }
        }

        public Object invoke(Object self, Method m, Object[] a) {
            String n = m.getName();
            if (m.getDeclaringClass() == Object.class)
                return "equals".equals(n) ? (Object) new Boolean(self == a[0]) : "hashCode".equals(n) ? (Object) new Integer(System.identityHashCode(self)) : "car:" + simple(ifc.getName());
            if ("setNotification".equals(n)) {
                final Object l = a[a.length - 1]; Object w = a.length > 1 ? a[0] : null;
                Object[] ids = w == null ? attrs.keySet().toArray() : w instanceof int[] ? box((int[]) w) : new Object[] { w };
                for (int k = 0; k < ids.length; k++) {
                    final Method u = (Method) attrs.get(ids[k]);
                    if (u != null) { synchronized (subs) { List s = (List) subs.get(u); if (s == null) subs.put(u, s = new ArrayList()); if (!s.contains(l)) s.add(l); } Runnable r = new Runnable() { public void run() { tell(l, u, null); } }; if (u.getName().startsWith("updateDomainStatus")) whenUp(r); else post(r); }
                }
            } else if (!"clearNotification".equals(n)) request(n, a == null ? new Object[0] : a);
            return deflt(m.getReturnType(), null);
        }

        /** "car.full" in the properties: the car's settings pages. The value is the state in which every menu entry is offered; what the driver sets is kept. */
        private final boolean settings;
        private final HashMap set = new HashMap();
        private boolean kept(String n, Object[] a) {
            final Method u = method(n); if (u == null) return false; Class[] t = u.getParameterTypes(); if (t.length != a.length + 1 || t[a.length] != Integer.TYPE) return false;
            for (int k = 0; k < a.length; k++) if (!fits(t[k], a[k])) return false;
            final Object[] o = new Object[t.length]; System.arraycopy(a, 0, o, 0, a.length); o[a.length] = new Integer(1); synchronized (set) { set.put(u.getName(), o); }
            post(new Runnable() { public void run() { all(u, o); } }); return true;
        }

        private void request(final String n, final Object[] a) {
            if (trace) say("-> " + simple(ifc.getName()) + "." + n + args(a));
            if (ifc.getName().endsWith(".DSIPersistence") && persist(n, a)) return;
            if (dev.request(this, simple(ifc.getName()), n, a)) return;
            if ("startDomain".equals(n) && a.length == 2) { domain(((Integer) a[0]).intValue(), a[1]); return; }
            String v = values.getProperty(simple(ifc.getName()) + "." + n + "()"); // e.g. switchContext()=activeContext($0,$1,1)
            if (v != null) { int b = v.indexOf('('); if (b > 0) say2(v.substring(0, b), v.substring(b + 1, v.lastIndexOf(')')), a); return; }
            if (settings && n.startsWith("set") && kept("update" + n.substring(3), a)) return;
            Method f = method(n);
            if (f == null) f = method(n + "Response"); if (f == null) f = method(n + "Result");
            if (f == null && n.startsWith("request")) f = method("response" + n.substring(7));
            if (f == null && n.startsWith("set")) f = method(n.substring(3) + "Response");
            final Method r = f;
            if (r != null) post(new Runnable() { public void run() { reply(r, a); } });
        }

        // a domain's state: 2 audible, 4 operable, 8 fully operable (the HMI wants exactly what it asked for), higher bits for its parts, which stay started
        private final HashMap ups = new HashMap();
        private int up(String n, int add) { synchronized (ups) { Integer v = (Integer) ups.get(n); int s = v == null && add == 0 ? 8 : (v == null ? 0 : v.intValue() & ~127) | (add == 0 ? v.intValue() & 127 : add); ups.put(n, new Integer(s)); return s; } }

        // the unit has no table from domain number to its update method, the names differ only in underscores
        private void domain(final int id, final Object state) {
            Field[] f = ifc.getFields();
            for (int k = 0; k < f.length; k++) try {
                String n = f[k].getName();
                if (!n.startsWith("DOMAINID_STARTUP_DOMAIN_") || f[k].getInt(null) != id) continue;
                StringBuffer b = new StringBuffer("updateDomainStatus"); n = n.substring(24);
                for (int q = 0; q < n.length(); q++) if (n.charAt(q) != '_') b.append(n.charAt(q));
                String want = b.toString(); if (want.endsWith("POST")) want += "Startup";
                final Method u = method(want);
                if (u != null) { final int now = up(u.getName(), ((Integer) state).intValue()); whenUp(new Runnable() { public void run() { all(u, new Object[] { new Integer(now), new Integer(1) }); } }); }
                else say("domain " + n + "?");
                return;
            } catch (IllegalAccessException e) { }
        }

        private boolean persist(final String n, final Object[] a) {
            if (a.length < 2 || !(a[1] instanceof Long)) return false;
            final String key = a[0] + "/" + a[1]; String base = n.endsWith("Timeout") ? n.substring(0, n.length() - 7) : n;
            final Method r = method(base); if (r == null) return false;
            final Object[] out;
            if (n.startsWith("write")) { synchronized (store) { store.put(key, a[2]); }
                if (a[2] instanceof byte[] && "true".equals(values.getProperty("memory"))) {   // emu.sh keeps these lines for the next run
                    byte[] b = (byte[]) a[2]; StringBuffer h = new StringBuffer();
                    for (int k = 0; k < b.length; k++) h.append(Character.forDigit(b[k] >> 4 & 15, 16)).append(Character.forDigit(b[k] & 15, 16));
                    say("memory " + key + "=" + h);
                }
                out = new Object[] { a[0], a[1], new Integer(0) }; }
            else {
                Object v; synchronized (store) { v = store.get(key); }
                String hex = v == null ? values.getProperty("persistence." + key) : null; // what a car's memory would hold, e.g. its coding
                if (hex != null) { byte[] b = new byte[hex.length() / 2]; for (int k = 0; k < b.length; k++) b[k] = (byte) Integer.parseInt(hex.substring(2 * k, 2 * k + 2), 16); v = b; }
                Class t = r.getParameterTypes()[2];
                boolean ok = v != null && (t == Integer.TYPE ? v instanceof Integer : t.isInstance(v));
                String miss = values.getProperty("persistence.missing", "1");
                out = new Object[] { a[0], a[1], ok ? v : deflt(t, null), new Integer(ok ? 0 : Integer.parseInt(miss)) };
            }
            post(new Runnable() { public void run() { all(r, out); } });
            return true;
        }

        /** Calls a listener method with values written as text; $n is the n-th value of the request. */
        void say2(String n, String text, Object[] a) {
            final Method r = method(n); if (r == null) { say(simple(ifc.getName()) + "." + n + "?"); return; }
            Class[] t = r.getParameterTypes(); String[] p = split(text); final Object[] o = new Object[t.length];
            for (int k = 0; k < t.length; k++)
                o[k] = k < p.length && p[k].startsWith("$") ? a[Integer.parseInt(p[k].substring(1))] : k < p.length ? make(ifc, t[k], p[k]) : k == t.length - 1 && t[k] == Integer.TYPE ? new Integer(1) : deflt(t[k], null);
            if (n.equals("activeContext")) say("context " + o[0]);   // 71 = the phone's picture lies under the HMI's
            post(new Runnable() { public void run() { all(r, o); } });
        }

        void bytes(String n, int a, int b, int c, byte[] d) { final Method r = method(n); final Object[] o = { new Integer(a), new Integer(b), new Integer(c), d }; if (r != null) post(new Runnable() { public void run() { all(r, o); } }); }

        /** Tells everyone an attribute's present value. */
        void now(String n) {
            final Method u = method(n); if (u == null) return;
            post(new Runnable() { public void run() { Object[] w; synchronized (subs) { List s = (List) subs.get(u); w = s == null ? new Object[0] : s.toArray(); } for (int k = 0; k < w.length; k++) tell(w[k], u, null); } });
        }

        private Method method(String n) {
            Method[] m = lis.getMethods();
            for (int k = 0; k < m.length; k++) if (m[k].getName().equalsIgnoreCase(n)) return m[k];
            return null;
        }

        private void reply(Method r, Object[] a) {
            Class[] t = r.getParameterTypes(); Object[] o = new Object[t.length]; int k = 0;
            for (; k < t.length && k < a.length && fits(t[k], a[k]); k++) o[k] = a[k];
            String v = values.getProperty(simple(ifc.getName()) + "." + r.getName()); String[] p = v == null ? new String[0] : split(v);
            for (int q = 0; q < p.length && q < t.length; q++) if (!"*".equals(p[q])) o[q] = make(ifc, t[q], p[q]);
            for (k = Math.max(k, p.length); k < t.length; k++) o[k] = deflt(t[k], null);
            all(r, o);
        }

        private void all(Method r, Object[] o) {
            Object[] w; synchronized (subs) { List s = (List) subs.get(r); w = s == null ? null : s.toArray(); }
            if (w != null) { for (int k = 0; k < w.length; k++) tell(w[k], r, o); return; }
            try {
                ServiceReference[] s = ctx.getServiceReferences("org.dsi.ifc.base.DSIListener", null);
                for (int k = 0; s != null && k < s.length; k++)
                    if (lis.getName().equals(s[k].getProperty("DEVICE_NAME")) && new Integer(inst).equals(s[k].getProperty("DEVICE_INSTANCE")))
                        tell(ctx.getService(s[k]), r, o);
            } catch (Exception e) { say("reply " + r.getName() + ": " + e); }
        }

        private void tell(Object l, Method u, Object[] o) {
            Class[] t = u.getParameterTypes();
            if (o == null && settings) synchronized (set) { o = (Object[]) set.get(u.getName()); }
            if (o == null) {
                String v = values.getProperty(simple(ifc.getName()) + "." + u.getName());
                if (v == null) v = values.getProperty(simple(ifc.getName()) + ".*");
                if ("off".equals(v)) return;
                if (v == null && u.getName().startsWith("updateDomainStatus")) v = up(u.getName(), 0) + ",1";
                String mine = values.getProperty(simple(ifc.getName()) + "." + u.getName()) == null ? dev.first(simple(ifc.getName()), inst, u.getName()) : null; if ("off".equals(mine)) return; if (mine != null) v = mine;
                String[] p = v == null ? new String[0] : split(v);
                o = new Object[t.length];
                for (int k = 0; k < t.length; k++) o[k] = k < p.length ? make(ifc, t[k], p[k]) : k == t.length - 1 && t[k] == Integer.TYPE ? new Integer(1) : settings ? full(t[k], u.getName().indexOf("ViewOption") > 0) : deflt(t[k], null);
            }
            try { if (trace) say("<- " + simple(ifc.getName()) + "." + u.getName() + args(o)); u.invoke(l, o); }
            catch (InvocationTargetException e) { say(simple(ifc.getName()) + "." + u.getName() + ": " + e.getTargetException()); }
            catch (Throwable e) { say(simple(ifc.getName()) + "." + u.getName() + ": " + e); }
        }
    }

    // ---- values
    static Object[] box(int[] v) { Object[] o = new Object[v.length]; for (int k = 0; k < v.length; k++) o[k] = new Integer(v[k]); return o; }

    static String[] split(String s) {
        List l = new ArrayList(); int b = 0, deep = 0;
        for (int e = 0; e < s.length(); e++) { char c = s.charAt(e); if (c == '(' || c == '[') deep++; else if (c == ')' || c == ']') deep--; else if (c == ',' && deep == 0) { l.add(s.substring(b, e).trim()); b = e + 1; } }
        l.add(s.substring(b).trim()); return (String[]) l.toArray(new String[l.size()]);
    }

    static boolean fits(Class t, Object v) {
        if (t == Integer.TYPE) return v instanceof Integer;
        if (t == Boolean.TYPE) return v instanceof Boolean;
        if (t == Long.TYPE) return v instanceof Long;
        return !t.isPrimitive() && (v == null || t.isInstance(v));
    }

    /** A value from text: a number or word, [a,b] for a list, Name(a,b) for an object of the service's own package, null. */
    static Object make(Class ifc, Class t, String s) {
        try {
            if ("null".equals(s)) return null;
            if (t.isArray()) {
                String in = s.startsWith("[") ? s.substring(1, s.length() - 1).trim() : s; String[] p = in.length() == 0 ? new String[0] : split(in);
                Object o = Array.newInstance(t.getComponentType(), p.length); for (int k = 0; k < p.length; k++) Array.set(o, k, make(ifc, t.getComponentType(), p[k])); return o;
            }
            int b = s.indexOf('(');
            if (b > 0 && !t.isPrimitive() && t != String.class) {
                String n = ifc.getName(); Class c = Class.forName(n.substring(0, n.lastIndexOf('.') + 1) + s.substring(0, b)); String in = s.substring(b + 1, s.length() - 1).trim(); String[] p = in.length() == 0 ? new String[0] : split(in);
                Constructor[] m = c.getConstructors();
                for (int k = 0; k < m.length; k++) { Class[] a = m[k].getParameterTypes(); if (a.length != p.length) continue; Object[] o = new Object[a.length]; for (int q = 0; q < a.length; q++) o[q] = make(ifc, a[q], p[q]); return m[k].newInstance(o); }
                say("no constructor for " + s); return null;
            }
        } catch (Throwable e) { say("value " + s + ": " + e); return null; }
        return deflt(t, s);
    }

    /** Text from elsewhere (titles, station names) inside a value: the characters with a meaning there are put aside. */
    static String quote(String s) { StringBuffer b = new StringBuffer("\uE000"); for (int k = 0; k < s.length(); k++) { int i = ",()[]".indexOf(s.charAt(k)); b.append(i < 0 ? s.charAt(k) : (char) (0xE001 + i)); } return b.toString(); }
    private static String unquote(String s) { if (s == null || s.indexOf('\uE000') < 0) return s; StringBuffer b = new StringBuffer(); for (int k = 0; k < s.length(); k++) { int i = s.charAt(k) - 0xE001; if (i >= 0 && i < 5) b.append(",()[]".charAt(i)); else if (i != -1) b.append(s.charAt(k)); } return b.toString(); }

    /** A car with everything: every entry offered, every part built in. "full.<Class>.<field>=<value>" in the properties changes one field. */
    private Object full(Class t, boolean on) {   // on = what the car has, off = its values: zeros, but no empty objects
        if (t == Boolean.TYPE) return new Boolean(on);
        if (t.isPrimitive() || t.isArray() || t == String.class) return deflt(t, null);
        try {
            if (t.getName().endsWith(".CarViewOption")) return t.getConstructor(new Class[] { Integer.TYPE, Integer.TYPE }).newInstance(new Object[] { new Integer(values.getProperty("car.full")), new Integer(0) });
            Constructor[] m = t.getConstructors(); Constructor c = m[0]; for (int k = 1; k < m.length; k++) if (m[k].getParameterTypes().length > c.getParameterTypes().length) c = m[k];
            Class[] a = c.getParameterTypes(); Object[] v = new Object[a.length]; for (int k = 0; k < a.length; k++) v[k] = full(a[k], on);
            Object o = c.newInstance(v); Field[] f = t.getDeclaredFields();
            for (int k = 0; k < f.length; k++) { String s = values.getProperty("full." + simple(t.getName()) + "." + f[k].getName()); if (s != null) { f[k].setAccessible(true); f[k].set(o, deflt(f[k].getType(), s)); } }
            return o;
        } catch (Throwable e) { say("full " + t.getName() + ": " + e); return deflt(t, null); }
    }

    static Object deflt(Class t, String s) {
        if (t == Void.TYPE) return null;
        if (t == Integer.TYPE) return new Integer(s == null ? 0 : Integer.parseInt(s));
        if (t == Boolean.TYPE) return new Boolean("true".equals(s));
        if (t == Long.TYPE) return new Long(s == null ? 0 : Long.parseLong(s));
        if (t == Short.TYPE) return new Short((short) (s == null ? 0 : Integer.parseInt(s)));
        if (t == Byte.TYPE) return new Byte((byte) (s == null ? 0 : Integer.parseInt(s)));
        if (t == Character.TYPE) return new Character(s == null || s.length() == 0 ? '\0' : s.charAt(0));
        if (t == Float.TYPE) return new Float(s == null ? 0 : Float.parseFloat(s));
        if (t == Double.TYPE) return new Double(s == null ? 0 : Double.parseDouble(s));
        if (t == String.class) return s == null ? "" : unquote(s);
        if (t.isArray()) return Array.newInstance(t.getComponentType(), 0);
        try { Constructor c = t.getConstructor(new Class[0]); return c.newInstance(new Object[0]); } catch (Throwable e) { return null; }
    }

    static String args(Object[] a) {
        StringBuffer b = new StringBuffer("(");
        for (int k = 0; a != null && k < a.length; k++) { String s = String.valueOf(a[k]); b.append(k == 0 ? "" : ", ").append(s.length() > 60 ? s.substring(0, 60) + "..." : s); }
        return b.append(')').toString();
    }
}
