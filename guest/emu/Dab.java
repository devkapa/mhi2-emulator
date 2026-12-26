package emu;

import java.io.*;
import java.net.Socket;
import java.util.ArrayList;

/**
 * The HMI's digital radio service (DSIDABTuner) on top of our own receiver program dabd: everything shown was received. dabd is told what to do and
 * reports over 127.0.0.1:5393, a line each (see src/dabd.c of the receiver). Status numbers are those of the interface's constants.
 */
final class Dab implements Runnable {
    private static final class Ens { int khz, id, ecc; String name = ""; final ArrayList list = new ArrayList(); }
    private static final class Stn { Ens e; long sid; int kbps; String name = ""; }
    private static final String[] BLOCK = { "174928 5A", "176640 5B", "178352 5C", "180064 5D", "181936 6A", "183648 6B", "185360 6C", "187072 6D", "188928 7A", "190640 7B", "192352 7C", "194064 7D", "195936 8A", "197648 8B", "199360 8C", "201072 8D", "202928 9A", "204640 9B", "206352 9C", "208064 9D", "209936 10A", "211648 10B", "213360 10C", "215072 10D", "216928 11A", "218640 11B", "220352 11C", "222064 11D", "223936 12A", "225648 12B", "227360 12C", "229072 12D", "230784 13A", "232496 13B", "234208 13C", "235776 13D", "237488 13E", "239200 13F" };
    private final Car car; private final int port; private final ArrayList all = new ArrayList();   // Ens, by frequency
    private OutputStream out; private Ens on; private Stn stn; private boolean sync, scanning, stereo = true, audible, forced; private int rate = 48000;
    private String wait, answer, late; private int turn;   // the request that is still open: 'S'elect, 'K' seek, 'T'une

    Dab(Car c, int p) { car = c; port = p; Thread t = new Thread(this, "emu-dab"); t.setDaemon(true); t.start(); }

    private static String block(int khz) { for (int k = 0; k < BLOCK.length; k++) if (BLOCK[k].startsWith(khz + " ")) return BLOCK[k].substring(7); return ""; }
    private Car.Service svc() { return car.live("DSIDABTuner/0"); }
    private void now(String[] u) { Car.Service v = svc(); if (v != null) for (int k = 0; k < u.length; k++) v.now(u[k]); }
    private void status(String w, int s) { Car.Service v = svc(); if (v != null) v.say2(w, String.valueOf(s), null); }
    private static final String[] LISTS = { "updateFrequencyList", "updateEnsembleList", "updateServiceList" }, CHANNEL = { "updateSelectedFrequency", "updateSelectedEnsemble", "updateSyncStatus", "updateQuality" },
        STATION = { "updateSelectedFrequency", "updateSelectedEnsemble", "updateSelectedService", "updateSelectedComponent", "updateSyncStatus", "updateQuality", "updateAudioStatus", "updateRadioText" };
    private void tell(String l) { try { if (out != null) { out.write((l + "\n").getBytes("ISO-8859-1")); out.flush(); } } catch (IOException e) { } }
    private Ens ens(int khz, boolean make) { int at = 0; for (int k = 0; k < all.size(); k++) { Ens e = (Ens) all.get(k); if (e.khz == khz) return e; if (e.khz < khz) at = k + 1; } if (!make) return null; Ens e = new Ens(); e.khz = khz; all.add(at, e); return e; }
    private static Stn stn(Ens e, long sid) { for (int k = 0; e != null && k < e.list.size(); k++) { Stn s = (Stn) e.list.get(k); if (s.sid == sid) return s; } return null; }
    private ArrayList every() { ArrayList r = new ArrayList(); for (int k = 0; k < all.size(); k++) r.addAll(((Ens) all.get(k)).list); return r; }

    // ---- what dabd says
    public void run() {
        for (;;) {
            try {
                Socket s = new Socket("127.0.0.1", port); BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), "ISO-8859-1")); String l;
                synchronized (this) { out = s.getOutputStream(); tell(audible ? "mute 0" : "mute 1"); tell("list"); } Car.say("dabd receiver connected");
                while ((l = in.readLine()) != null) try { synchronized (this) { hear(l); } } catch (RuntimeException e) { Car.say("dabd line: " + l + ": " + e); }
            } catch (IOException e) { }
            synchronized (this) { out = null; } try { Thread.sleep(2000); } catch (InterruptedException e) { return; }
        }
    }
    private void hear(String l) {
        String[] f = new String[5]; int n = 0, b; String r = l; while (n < 4 && (b = r.indexOf(' ')) >= 0) { f[n++] = r.substring(0, b); r = r.substring(b + 1); } f[n++] = r; String w = f[0]; int khz = n > 1 ? number(f[1]) : 0;
        if (w.equals("ensemble") && n == 5) { Ens e = ens(khz, true); int id = Integer.parseInt(f[2], 16); if (e.id != id) e.list.clear(); e.id = id; e.ecc = Integer.parseInt(f[3], 16); e.name = f[4]; if (!scanning) now(LISTS); }
        else if (w.equals("station") && n == 5) { Ens e = ens(khz, true); long sid = Long.parseLong(f[2], 16); Stn s = stn(e, sid); if (s == null) { s = new Stn(); s.e = e; s.sid = sid; e.list.add(s); } s.kbps = number(f[3]); s.name = f[4]; if (!scanning) now(LISTS); if (s == stn) now(STATION); }
        else if (w.equals("scan")) {
            if (!f[1].equals("done")) { if (!scanning) Car.say("dabd scan"); scanning = true; return; }
            if (!scanning) return; scanning = false; Car.say("dabd scan done: " + all.size() + " ensembles, " + every().size() + " stations"); now(LISTS);
            if (forced) { forced = false; status("forceLMUpdateStatus", 2); if (late == null && stn != null) tell("play " + stn.e.khz + " " + Long.toHexString(stn.sid)); }
            if (late != null) { String q = late; late = null; tell(q); clock(); }
        }
        else if (w.equals("sync")) { boolean y = f[1].equals("1"); if (!y && wait != null) return;   /* a change of channel is no loss of reception */ sync = y; if (sync) { Ens e = ens(number(f[2]), false); if (e != null) on = e; } if (wait == null || !wait.startsWith("P")) now(CHANNEL); if (sync && on != null) done("T " + on.khz, 3); }
        else if (w.equals("playing")) { Stn s = stn(ens(khz, false), Long.parseLong(f[2], 16)); if (s == null) return; stn = s; on = s.e; sync = true; Car.say("dab " + s.name); now(STATION); done("P " + khz + " " + f[2], 3); }
        else if (w.equals("failed")) done("P " + khz + " " + f[2], 0);
        else if (w.equals("sound")) { rate = khz; stereo = f[2].equals("1"); now(new String[] { "updateAudioStatus" }); }
        else if (w.equals("source")) { Car.say("dabd source " + f[1]); if (f[1].equals("0")) { sync = false; now(CHANNEL); } }
        else if (w.equals("gap")) Car.say("dabd gap " + f[1]);
    }
    private static int number(String s) { try { return Integer.parseInt(s); } catch (NumberFormatException e) { return 0; } }

    // ---- one request at a time stays open until dabd has done it, or for 7 s
    private void done(String what, int s) { if (wait == null || !wait.equals(what)) return; String a = answer; wait = answer = null; status(a, s != 0 ? s : a.equals("selectServiceStatus") ? 5 : a.equals("seekServiceStatus") ? 4 : 6); }
    private void ask(String what, String a, String order) { if (wait != null) { String b = answer; wait = null; status(b, 2); } wait = what; answer = a; status(a, 1); if (scanning) late = order; else { tell(order); clock(); } }
    private void clock() { final int mine = ++turn; Thread t = new Thread("emu-dab-wait") { public void run() { try { Thread.sleep(7000); } catch (InterruptedException e) { } synchronized (Dab.this) { if (mine == turn && wait != null) done(wait, 0); } } }; t.setDaemon(true); t.start(); }
    private void play(Stn s, String a) { ask("P " + s.e.khz + " " + Long.toHexString(s.sid), a, "play " + s.e.khz + " " + Long.toHexString(s.sid)); }
    private void tune(int khz, String a) { ask("T " + khz, a, "tune " + khz); }

    /** The amplifier has us on, or not (another source, a call, the voice of the navigation). */
    synchronized void audible(boolean y) { if (y == audible) return; audible = y; tell(y ? "mute 0" : "mute 1"); }

    // ---- what the HMI asks for
    private static long lng(Object[] a, int k) { return a.length > k && a[k] instanceof Number ? ((Number) a[k]).longValue() : 0; }
    synchronized boolean request(String n, Object[] a) {
        int m = (int) lng(a, 0);
        if (n.equals("selectService")) {   // mode, station, ensemble, its country, component, index, frequency
            if (m == 5) { if (wait != null) { wait = null; } status("selectServiceStatus", 2); return true; }
            ArrayList l = every(); Stn s = null; if (m == 4) { int k = (int) lng(a, 5); if (k >= 0 && k < l.size()) s = (Stn) l.get(k); }
            else for (int k = 0; k < l.size(); k++) { Stn q = (Stn) l.get(k); if (q.sid != lng(a, 1)) continue; boolean here = m == 6 ? q.e.khz == lng(a, 6) : m == 2 ? q.e.id == lng(a, 2) : q.e == on; if (s == null || here) s = q; if (here) break; }
            if (s == null) status("selectServiceStatus", m == 4 ? 7 : 4); else play(s, "selectServiceStatus"); return true;
        }
        if (n.equals("seekService")) {
            if (m == 4) { status("seekServiceStatus", 2); return true; } boolean down = m == 2 || m == 7 || m == 9 || m == 11;
            if (m >= 6) { if (all.isEmpty()) { status("seekServiceStatus", 4); return true; } int k = on == null ? 0 : all.indexOf(on) + (down ? all.size() - 1 : 1); Ens e = (Ens) all.get(k % all.size()); if (m < 8 && !e.list.isEmpty()) play((Stn) e.list.get(0), "seekServiceStatus"); else tune(e.khz, "seekServiceStatus"); return true; }
            ArrayList l = every(); if (l.isEmpty()) { status("seekServiceStatus", 4); return true; } int k = stn == null ? 0 : l.indexOf(stn) + (down ? l.size() - 1 : 1); play((Stn) l.get(k % l.size()), "seekServiceStatus"); return true;
        }
        if (n.equals("tuneEnsemble")) {   // mode, ensemble, its country, frequency
            if (m == 3) { wait = null; status("tuneEnsembleStatus", 2); return true; } int khz = (int) lng(a, 3); if (m == 1) { khz = 0; for (int k = 0; k < all.size(); k++) if (((Ens) all.get(k)).id == lng(a, 1)) khz = ((Ens) all.get(k)).khz; }
            if (khz <= 0) { status("tuneEnsembleStatus", 6); return true; } if (sync && on != null && on.khz == khz && !scanning) { status("tuneEnsembleStatus", 1); now(CHANNEL); status("tuneEnsembleStatus", 3); return true; }
            tune(khz, "tuneEnsembleStatus"); return true;
        }
        if (n.equals("prepareTuning")) { status("prepareTuningStatus", 1); status("prepareTuningStatus", 2); return true; }
        if (n.equals("forceLMUpdate")) { if (m == 1) { forced = true; status("forceLMUpdateStatus", 1); if (!scanning) tell("scan"); } else { if (m == 3) { all.clear(); now(LISTS); } forced = false; status("forceLMUpdateStatus", m == 3 ? 2 : 3); } return true; }
        return false;
    }

    // ---- what it reads
    private static String text(Ens e) { return "EnsembleInfo(" + e.id + "," + e.ecc + "," + Car.quote(e.name) + "," + Car.quote(e.name) + "," + block(e.khz) + "," + e.khz + ",false,true)"; }
    private static String text(Stn s) { return "ServiceInfo(" + s.e.id + "," + s.e.ecc + "," + s.sid + "," + Car.quote(s.name) + "," + Car.quote(s.name) + ",[10],false,false)"; }
    private static String text(ArrayList l) { StringBuffer b = new StringBuffer("["); for (int k = 0; k < l.size(); k++) { Object o = l.get(k); b.append(k == 0 ? "" : ",").append(o instanceof Ens ? text((Ens) o) : text((Stn) o)); } return b.append("],1").toString(); }
    synchronized String read(String u) {
        if (u.equals("updateSyncStatus")) return (sync ? 4 : 1) + ",1";
        if (u.equals("updateQuality")) return (sync ? 100 : 0) + ",1";
        if (u.equals("updateEnsembleList")) return text(all);
        if (u.equals("updateServiceList")) return text(every());
        if (u.equals("updateFrequencyList")) { StringBuffer b = new StringBuffer("["); for (int k = 0; k < all.size(); k++) { int f = ((Ens) all.get(k)).khz; b.append(k == 0 ? "" : ",").append("FrequencyInfo(" + f + "," + block(f) + ")"); } return b.append("],1").toString(); }
        Ens e = on != null ? on : all.isEmpty() ? null : (Ens) all.get(0); Stn s = stn;   // none before one plays. On the very first visit the HMI shows the channel ("8D") instead of the name until a station is chosen by hand: its own mInitialStartup
        if (u.equals("updateSelectedFrequency")) return e == null ? null : "FrequencyInfo(" + e.khz + "," + block(e.khz) + "),1";
        if (u.equals("updateSelectedEnsemble")) return e == null ? null : text(e) + ",1";
        if (s == null) return null; String id = s.e.id + "," + s.e.ecc + "," + s.sid + ",0,";
        if (u.equals("updateSelectedService")) return text(s) + ",1";
        if (u.equals("updateSelectedComponent")) return "ComponentInfo(" + id + Car.quote(s.name) + "," + Car.quote(s.name) + ",true,true),1";
        if (u.equals("updateAudioStatus")) return "AudioStatus(" + s.sid + ",0,1,1," + (stereo ? 1 : 4) + ",2," + s.kbps + ",1,0," + rate + "),1";
        if (u.equals("updateRadioText")) return "DABRadioText(" + id + Car.quote("") + "),1";   // not decoded yet
        return null;
    }
}
