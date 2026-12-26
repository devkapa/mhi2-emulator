package emu;

import java.util.*;

/**
 * Simulated devices behind the car's services: an FM tuner, a phone on Bluetooth and the unit's own Wi-Fi access point.
 * A digital radio receiver too (dab=on). They answer what the HMI asks and change state, so the pages behave as with real ones. No radio waves, no Bluetooth or Wi-Fi
 * protocol: only what the unit's services would report. Set up in car.properties (radio.*, phone.*, wlan.*; "off" leaves one out).
 * Also the amplifier (which source is heard, volume, mute), a USB stick with made-up tracks, a navigation without VW's map data and
 * the ignition. What would be heard is reported as "[car] sound ..." lines; the window makes the sound.
 * Driver actions: "call in <number>", "call answer", "call end", "phone connect", "phone disconnect", "radio <kHz>",
 * "volume <+n|-n|mute>", "ignition on|off", "power" (the key at the screen), "usb in|out", "media play|pause|next|previous".
 */
final class Devices {
    private final Car car;
    private final Properties set;
    private String[] name = new String[0]; private int[] khz = new int[0];
    private int tuned;
    private boolean linked = true;
    private int call; private String number = "";   // telephone call state as in the interface: 0 none, 1 dialling, 3 ringing, 4 active

    Devices(Car c, Properties p) {
        car = c; set = p;
        String[] s = Car.split(get("radio.fm", "88300 Test One,93500 Test Two,97700 Test Three,101900 Test Four,105400 Test Five"));
        if (radio()) {
            name = new String[s.length]; khz = new int[s.length];
            for (int k = 0; k < s.length; k++) { int b = s[k].indexOf(' '); khz[k] = Integer.parseInt(b < 0 ? s[k] : s[k].substring(0, b)); name[k] = b < 0 ? "" : s[k].substring(b + 1).trim(); }
            tuned = khz[0];
        }
        if ("receiver".equals(set.getProperty("dab"))) rx = new Dab(c, 5393);
        linked = !"disconnected".equals(set.getProperty("phone")); stick = !"off".equals(set.getProperty("usb")) && !"out".equals(set.getProperty("usb"));
    }

    private String get(String k, String d) { String v = set.getProperty(k); return v == null ? d : v.trim(); }
    private boolean radio() { return !"off".equals(set.getProperty("radio")); }
    private boolean phone() { return !"off".equals(set.getProperty("phone")); }
    private boolean wlan() { return !"off".equals(set.getProperty("wlan")); }

    // ---- the amplifier. Sources are numbers of the unit's own list: 12, 13, 26, 28, 43 radio; 16-24, 201, 215, 216 media; 162 CarPlay; 8 user mute
    private boolean amp() { return !"off".equals(set.getProperty("sound")); }
    private int ent; private final ArrayList over = new ArrayList(); private final HashMap vol = new HashMap(); private String told = "";
    private static boolean entertainment(int c) { return c == 9 || c == 12 || c == 13 || c >= 16 && c <= 24 || c == 26 || c == 28 || c == 43 || c == 162 || c == 167 || c == 201 || c == 215 || c == 216 || c == 240; }
    private int active() { return over.isEmpty() ? ent : ((Integer) over.get(over.size() - 1)).intValue(); }
    private int volume(int c) { Integer v = (Integer) vol.get(new Integer(c)); return v == null ? 12 : v.intValue(); }
    private static int num(Object[] a, int k) { return a.length > k && a[k] instanceof Number ? ((Number) a[k]).intValue() : 0; }
    private Dab rx;   // our own DAB receiver program, if there is one
    private void heard() { if (rx != null) rx.audible(ent == 26 && call == 0 && active() != 154); StringBuffer b = new StringBuffer(); b.append("sound ").append(active()).append(' ').append(ent).append(' ').append(volume(active() == 8 ? ent : active())).append(' ').append(over.contains(new Integer(8)) || over.contains(new Integer(3)) ? 1 : 0).append(' ').append(tuned).append(' ').append(index(tuned) >= 0 ? 1 : 0).append(' ').append(track).append(' ').append(playing).append(' ').append(playing == 0 ? 0 : at); String t = b.toString(); if (!t.equals(told)) Car.say(told = t); }
    private void route(Car.Service v) { v.now("updateActiveConnection"); v.now("updateActiveEntertainmentConnection"); heard(); }
    private void loud(int c, int n) { n = n < 0 ? 0 : n > 30 ? 30 : n; vol.put(new Integer(c), new Integer(n)); Car.Service s = car.live("DSISound/0"); if (s != null) s.say2("updateVolume", c + ",1," + n + ",1", null); heard(); }
    private boolean sound(Car.Service v, String s, String n, Object[] a) {
        int c = num(a, 0); Integer k = new Integer(c); String l = n.toLowerCase();
        if (s.equals("DSIAudioManagement")) {
            if (l.equals("requestconnection")) {
                if (entertainment(c)) { int was = ent; ent = c; if (was != 0 && was != c) v.say2("stopConnection", was + ",1", null); }
                else { over.remove(k); over.add(k); if (call != 0 && ent != 0) v.say2("pauseConnection", ent + ",1", null); }
                v.say2("startConnection", c + ",1", null); route(v); return true;
            }
            if (l.equals("fadetoconnection")) { v.say2("fadedIn", c + ",1", null); return true; }
            if (l.equals("releaseconnection")) {
                boolean was = over.remove(k); if (c == ent) { ent = 0; was = true; } if (was) v.say2("stopConnection", c + ",1", null);
                if (was && over.isEmpty() && ent != 0 && !entertainment(c)) v.say2("startConnection", ent + ",1", null); route(v); return true;
            }
            if (l.equals("setvolumelock")) { v.say2("responseVolumelock", "$0,$1,$2", a); return true; }
            if (l.equals("getactiveconnection")) { v.now("updateActiveConnection"); return true; }
            if (l.equals("getactiveentertainmentconnection")) { v.now("updateActiveEntertainmentConnection"); return true; }
            return false;
        }
        if (l.equals("setvolume")) { loud(c, num(a, 2)); return true; }
        if (l.equals("increasevolume")) { loud(c, volume(c) + num(a, 2)); return true; }
        if (l.equals("decreasevolume")) { loud(c, volume(c) - num(a, 2)); return true; }
        if (l.equals("getvolume")) { v.say2("updateVolume", c + ",1," + volume(c) + ",1", null); return true; }
        if (l.equals("getvolumerange")) { v.say2("volumeRange", c + ",1,0,30,1", null); return true; }
        if (l.equals("getmenuvolumerange")) { v.say2("menuVolumeRange", c + ",1,0,30", null); return true; }
        return false;
    }

    // ---- a USB stick with made-up tracks
    private boolean stick; private int serial = 1; private int track, playing, at; private boolean clock;   // playing as in the interface: 1 ready, 3 plays, 5 pause
    private String label = "TEST MUSIC"; private Song[] list = made();   // made-up tracks, or what the window found on a real stick ("usb track ...")
    private static final class Song { String title, artist, album, file; int secs; Song(String t, String a, String b, String f, int s) { title = t; artist = a; album = b; file = f; secs = s < 1 ? 1 : s; } }
    private static Song[] made() { String[] t = { "First tune", "Second tune", "Third tune", "Fourth tune", "Fifth tune", "Sixth tune" }; Song[] r = new Song[t.length]; for (int k = 0; k < t.length; k++) r[k] = new Song(t[k], "Emulator", "Emulator album", "track" + (k + 1) + ".mp3", 180); return r; }
    private static final Song NONE = new Song("", "", "", "", 1); private Song now() { return track < list.length ? list[track] : NONE; }
    private String song(int k) { Song s = list[k]; return "ListEntry(" + (k + 1) + "," + Car.quote(s.file) + "," + Car.quote(s.title) + ",1," + s.secs + ",0,ListEntryExt(" + Car.quote(s.album) + ",1," + Car.quote(s.artist) + ",1,null," + (k + 1) + ",0,0,0))"; }
    private String songs(long from, int off, int n) { StringBuffer b = new StringBuffer("["); int k = (from > 0 ? (int) from - 1 : 0) + off; if (k < 0) k = 0; if (n <= 0) n = list.length; for (int c = 0; k < list.length && c < n; k++, c++) b.append(c == 0 ? "" : ",").append(song(k)); return b.append("]").toString(); }
    private void state(Car.Service v, int p) { playing = p; v.now("updatePlaybackState"); v.now("updatePlayPosition"); heard();
        if (!clock) { clock = true; Thread t = new Thread("emu-music") { public void run() { for (;;) { try { Thread.sleep(1000); } catch (InterruptedException e) { return; } if (playing != 3) continue; Car.Service m = car.live("DSIMediaPlayer/0"); if (++at >= now().secs + (label.equals("TEST MUSIC") ? 0 : 3)) step(m, 1); /* a real file ends when the window says so */ else m.now("updatePlayPosition"); } } }; t.setDaemon(true); t.start(); } }
    private void step(Car.Service v, int d) { if (list.length == 0) return; track = ((track + d) % list.length + list.length) % list.length; at = 0; v.now("updatePlayPosition"); heard(); }
    private boolean media(Car.Service v, String s, String n, Object[] a) {
        if (s.equals("DSIMediaPlayer")) {
            if (n.equals("setActiveMedia")) { at = 0; if (num(a, 0) == 0) { playing = 0; v.now("updateActiveMedia"); state(v, 0); return true; } playing = 1; v.now("updateActiveMedia"); v.now("updateCapabilities"); v.now("updatePlaybackModeList"); v.now("updatePlaybackMode"); v.now("updatePlayViewSize"); v.now("updatePlaybackFolder"); state(v, 1); return true; }
            if (n.equals("play") || n.equals("resume")) { state(v, 3); return true; }
            if (n.equals("pause") || n.equals("stop")) { state(v, n.equals("stop") ? 4 : 5); return true; }
            if (n.equals("setEntry")) { track = Math.max(0, Math.min(list.length - 1, num(a, 0) - 1)); at = num(a, 1) / 1000 % now().secs; state(v, playing == 5 ? 5 : 3); return true; }
            if (n.equals("skip")) { int x = num(a, 0), c = Math.max(1, num(a, 1)); if (x == 2) { at = 0; step(v, 0); } else step(v, x == 1 ? -c : c); return true; }
            if (n.equals("requestDetailInfo")) { int k = Math.max(0, Math.min(list.length - 1, num(a, 0) - 1)); Song g = k < list.length ? list[k] : NONE; v.say2("responseDetailInfo", "EntryInfo(" + (k + 1) + "," + Car.quote(g.file) + ",1," + Car.quote(g.title) + "," + (k + 1) + "," + list.length + ",1,1,1," + Car.quote(g.album) + "," + Car.quote(g.artist) + ",,,,192000,44100,0,0,null)", null); return true; }
            if (n.equals("requestPlayView")) { v.say2("responsePlayView", songs(a[0] instanceof Long ? ((Long) a[0]).longValue() : 0, num(a, 1), num(a, 2)) + "," + num(a, 1) + "," + list.length + ",0", null); return true; }
            if (n.equals("setPlaybackMode")) { v.say2("updatePlaybackMode", "$0,1", a); return true; }
            if (n.equals("setPlaySelection")) { v.say2("responseSetPlaySelection", "$0,0", a); return true; }
        }
        if (s.equals("DSIMediaBrowser")) {
            if (n.equals("requestList")) { v.say2("responseList", songs(a[0] instanceof Long ? ((Long) a[0]).longValue() : 0, num(a, 1), num(a, 2)) + ",0", null); return true; }
            if (n.equals("setBrowseMedia")) { v.say2("updateBrowseMedia", "$0,$1,1", a); v.now("updateBrowseFolder"); v.say2("updateListSize", (num(a, 0) == 0 ? 0 : list.length) + ",0,1", null); return true; }
            if (n.equals("setBrowseMode")) { v.say2("updateBrowseMode", "$0,1", a); return true; }
            if (n.equals("setContentFilter")) { v.say2("updateContentFilter", "$0,1", a); v.now("updateBrowseFolder"); v.say2("updateListSize", list.length + ",0,1", null); return true; }
            if (n.equals("resetSelection")) { v.say2("selectionResult", "0,0,false,0,0,0,0,0", null); return true; }
            if (n.equals("addSelection")) { v.say2("selectionResult", "0,0,false,0,0,0," + list.length + ",0", null); return true; }
            if (n.equals("changeFolder")) { v.say2("updateBrowseFolder", "$0,1", a); v.say2("updateListSize", list.length + ",0,1", null); return true; }
        }
        return false;
    }

    // ---- navigation: "nomap" (the unit's page for missing data) or "map" (a map the user brings, drawn by the window under the HMI)
    private boolean map() { return "map".equals(set.getProperty("navigation")); }
    private String here() { return get("map.position", "0,0"); }   // longitude, latitude in degrees
    private static final int[] SCALE = { 1000, 2500, 5000, 7500, 10000, 15000, 20000, 30000, 50000, 75000, 100000, 150000, 200000, 500000, 1000000, 2000000, 5000000, 10000000 }; private int zoom = 4; private int px, py;   // centimetres in the world per centimetre on the glass, finger's way in points
    private boolean view(Car.Service v, String s, String n, Object[] a) {
        if (!map() || !s.equals("DSIMapViewerControl")) return false; String i = v.inst + " ";
        if (n.equals("setZoomLevel")) { float f = ((Float) a[0]).floatValue(); int b = 0; if (f > 0) { for (int k = 0; k < SCALE.length; k++) if (Math.abs(SCALE[k] - f) < Math.abs(SCALE[b] - f)) b = k; } else b = Math.max(0, Math.min(SCALE.length - 1, num(a, 1))); if (v.inst == 0) zoom = b; Car.say("map " + i + "zoom " + SCALE[b]); v.say2("updateZoomLevel", SCALE[b] + ",1", null); v.say2("updateZoomListIndex", b + ",1", null); return true; }
        if (n.equals("viewSetVisible")) { Car.say("map " + i + "visible " + a[0]); v.say2("updateViewVisible", "$0,1", a); return true; }
        if (n.equals("viewFreeze")) { v.say2("updateViewFreeze", "$0,1", a); return true; }
        if (n.equals("viewSetScreenViewport")) { Car.say("map " + i + "window " + String.valueOf(a[0]).replace('\n', ' ')); v.say2("updateViewScreenViewPort", "$0,1", a); return true; }
        if (n.equals("dragMap")) { Car.say("map " + i + "drag " + a[0] + " " + a[1]); return true; }
        if (n.equals("setMode")) { Car.say("map " + i + "mode " + a[0]); v.say2("updateMapMode", "$0,1", a); return true; }
        if (n.equals("setViewType")) { v.say2("updateCurrentViewType", "$0,1", a); return true; }
        if (n.equals("setOrientation")) { v.say2("updateMapOrientation", "$0,1", a); return true; }
        if (n.equals("setDayView") || n.equals("setNightView")) { Car.say("map " + i + (n.equals("setDayView") ? "day" : "night")); v.say2("updateDayNightView", n.equals("setDayView") + ",1", null); return true; }
        if (n.equals("setCarPosition")) { v.say2("updateCarPosition", "$0,1", a); return true; }
        return false;
    }

    // ---- the instrument cluster: the HMI hands it ready-made messages (unit 40 telephone, 49 audio, 50 navigation; function; kind; bytes).
    // It is told that the cluster is there and that each message arrived; the window reads the messages ("[car] cluster ..." lines).
    private byte[] line = new byte[0];   // the calls as the cluster knows them, 2 bytes each: state and kind, what may be done
    private static final String LISTS = " 40/46 40/47 40/48 40/49 40/52 40/60 49/22 49/23 49/24 49/27 50/22 50/24 50/29 50/30 50/32 50/33 50/52 ";
    private boolean cluster(Car.Service v, String n, Object[] a) {
        if ("off".equals(set.getProperty("cluster"))) return false; int u = num(a, 0), f = num(a, 1), k = num(a, 2);
        if (n.equals("getBAPState")) { v.say2("bapStateStatus", u + ",1", null); return true; }
        if (n.equals("setHMIState")) { v.say2("acknowledge", u + ",0,20", null); return true; }
        if (!n.startsWith("request")) return false;
        StringBuffer b = new StringBuffer(); int ack;
        if (n.equals("requestError")) { b.append("error ").append(k); ack = LISTS.indexOf(" " + u + "/" + f + " ") >= 0 ? 5 : 2; }
        else {
            if (n.equals("requestByteSequence")) { byte[] d = (byte[]) a[3]; for (int q = 0; q < d.length; q++) b.append(Character.forDigit(d[q] >> 4 & 15, 16)).append(Character.forDigit(d[q] & 15, 16)); if (u == 40 && f == 22) line = d; }
            else if (n.equals("request")) { int w = k == 0 ? 1 : k == 1 ? 2 : 4; long x = num(a, 4); k = num(a, 3); for (int q = w * 8 - 4; q >= 0; q -= 4) b.append(Character.forDigit((int) (x >> q) & 15, 16)); }
            ack = k == 9 ? 7 : k == 10 ? 4 : k == 8 ? 6 : LISTS.indexOf(" " + u + "/" + f + " ") >= 0 ? 3 : 0;
        }
        Car.say("cluster " + u + " " + f + " " + k + " " + b); v.say2("acknowledge", u + "," + f + "," + ack, null); return true;
    }
    /** The phone key on the steering wheel goes to the cluster: it accepts a call that rings, ends one that runs; false = no call. */
    private boolean handset() {
        Car.Service v = car.live("DSIBAP/0"); if (v == null) return false;
        for (int k = 0; k + 1 < line.length && k < 14; k += 2) if ((line[k + 1] & 1) != 0) { v.say2("indicationVoid", "40,30,4", null); return true; }
        for (int k = 0; k + 1 < line.length && k < 14; k += 2) if ((line[k] & 0xf0) != 0) { v.say2("indication", "40,29,0,4," + k / 2, null); return true; }
        return false;
    }

    private boolean dark, off;
    /** The power key at the screen: the unit goes off and on again with the ignition as it is. */
    private void power() {
        Car.Service v = car.live("DSIPowerManagement/0"); if (v == null || dark) return; off = !off;
        v.say2("updatePowerManagementState", off ? "2,3,1" : "1,2,1", null); Car.say("power " + (off ? "off" : "on"));
    }
    private void ignition(boolean on) {
        Car.Service v = car.live("DSIPowerManagement/0"); if (v == null) return; dark = !on; off = false;
        v.say2("updateClampSignal", on ? "ClampSignal(true,true,true,false),1" : "ClampSignal(false,false,false,false),1", null);
        v.say2("updatePowerManagementState", on ? "1,2,1" : "2,3,1", null); Car.say("power " + (on ? "on" : "off"));
    }

    // ---- first values: null = not ours
    String first(String s, int inst, String u) {
        if (s.equals("DSIPowerManagement") && dark) { if (u.equals("updatePowerManagementState")) return "2,3,1"; if (u.equals("updateClampSignal")) return "ClampSignal(false,false,false,false),1"; }
        if (s.equals("DSIAudioManagement") && amp()) {
            if (u.equals("updateAMAvailable")) return "3,1,1";
            if (u.equals("updateActiveConnection")) return active() + ",1,1";
            if (u.equals("updateActiveEntertainmentConnection")) return ent + ",1,1";
        }
        if (s.equals("DSISound") && amp()) {
            if (u.equals("updateVolume")) return ent + ",1," + volume(ent) + ",1";
            if (u.equals("updateVolumeRange") || u.equals("updateOnVolumeLimitRange")) return "0,30,1";
            if (u.equals("updateOnVolumeLimit")) return "20,1";
            if (u.endsWith("Range") && !u.startsWith("updateEqualizer") && !u.startsWith("updateSoundShape")) return "-9,9,1";
        }
        if (s.equals("DSIMediaBase") && !"off".equals(set.getProperty("usb"))) {
            if (u.equals("updateDeviceList")) return "[DeviceInfo(1,2,1,0)],1";
            if (u.equals("updateMediaList")) return stick ? "[MediaInfo(1,1,7,emulator-usb-" + serial + "," + Car.quote(label) + ",/fs/usb0_0," + (8 | 65536 | 131072 | 262144 | 524288) + ",MediaCapabilities(false,false,false,false,false,false,true,false,true,false,false,false))],1" : "[MediaInfo(1,0,10,,,,0,null)],1";
        }
        if (s.equals("DSIMediaBrowser") && stick && u.equals("updateBrowseFolder")) return "[ListEntry(0,/,/,4,0,0,null)],1";
        if (s.equals("DSIMediaPlayer") && stick) {
            if (u.equals("updateActiveMedia")) return playing == 0 ? "0,0,0,0,1" : "1,1,0,0,1";
            if (u.equals("updatePlaybackState")) return playing + ",1";
            if (u.equals("updatePlayPosition")) return (track + 1) + "," + at * 1000 + "," + now().secs * 1000 + ",1";   // milliseconds
            if (u.equals("updatePlayViewSize")) return list.length + ",0,1";
            if (u.equals("updateCapabilities")) return "Capabilities(true,true,true,true,true,false,false,false,false,true,true,true,true,true,true,true,true,true,false,true,true,true,false,false),1";
            if (u.equals("updatePlaybackModeList")) return "[PlaybackMode(0,0,0),PlaybackMode(1,1,0)],1";
        }
        if (s.equals("DSINavigation")) {
            if (u.equals("updateNavstateOfOperation")) return map() ? "5,1" : "9,1";
        }
        if (s.equals("DSIMapViewerControl") && map()) {
            if (u.equals("updateReady")) return "true,1";
            if (u.equals("updateMapViewerRunLevel")) return "1,1";
            if (u.equals("updateZoomLevel")) return SCALE[zoom] + ",1";
            if (u.equals("updateZoomListIndex")) return zoom + ",1";
            if (u.equals("updateZoomList")) { StringBuffer b = new StringBuffer("["); for (int k = 0; k < SCALE.length; k++) b.append(k == 0 ? "" : ",").append(SCALE[k]); return b.append("],1").toString(); }
        }
        if (s.equals("DSIAMFMTuner") && radio()) {
            if (u.equals("updateSelectedStation")) return station(tuned) + ",1";
            if (u.equals("updateStationList")) { StringBuffer b = new StringBuffer("["); for (int k = 0; k < khz.length; k++) b.append(k == 0 ? "" : ",").append(station(khz[k])); return b.append("],1").toString(); }
            if (u.equals("updateWavebandInfoList")) return "[WavebandInfo(1,87500,108000,100,1),WavebandInfo(3,531,1602,9,1)],1";
            if (u.equals("updateDetectedDevice")) return "3,1";
            if (u.equals("updateAvailability")) return "2,1";
            if (u.equals("updateRadioText")) return text() + ",1";
            if (u.equals("updateAFSwitchStatus")) return "true,1";
            if (u.equals("updateREGSwitchStatus")) return "3,1";
        }
        if (s.equals("DSIDABTuner") && rx != null) { String q = rx.read(u); if (q != null) return q; }
        if (s.equals("DSIDABTuner") && dab()) {
            if (u.equals("updateDetectedDevice")) return "3,1";
            if (u.equals("updateAvailability")) return "2,1";
            if (u.equals("updateSyncStatus")) return "4,1";
            if (u.equals("updateQuality")) return "100,1";
            if (u.equals("updateFrequencyTableSwitchStatus")) return "8,1";
            if (u.equals("updateLinkingSwitchStatus") || u.equals("updateLinkingStatus")) return "1,1";
            if (u.equals("updateLinkingUsageStatus")) return "0,1";
            if (rx != null) return u.equals("updateComponentList") || u.equals("updateDataServiceList") ? "[],1" : null;   // nothing received, nothing to show
            if (u.equals("updateSelectedFrequency")) return FREQ + ",1";
            if (u.equals("updateFrequencyList")) return "[" + FREQ + "],1";
            if (u.equals("updateSelectedEnsemble")) return ensemble() + ",1";
            if (u.equals("updateEnsembleList")) return "[" + ensemble() + "],1";
            if (u.equals("updateSelectedService")) return service(dabNow) + ",1";
            if (u.equals("updateServiceList")) { StringBuffer b = new StringBuffer("["); for (int k = 0; k < dabName.length; k++) b.append(k == 0 ? "" : ",").append(service(k)); return b.append("],1").toString(); }
            if (u.equals("updateSelectedComponent")) return "ComponentInfo(" + ENS + "," + sid(dabNow) + ",0," + Car.quote(dabName[dabNow]) + "," + Car.quote(dabName[dabNow]) + ",true,true),1";
            if (u.equals("updateComponentList") || u.equals("updateDataServiceList")) return "[],1";
            if (u.equals("updateAudioStatus")) return "AudioStatus(" + sid(dabNow) + ",0,1,1,2,2,64,1,0,48000),1";
            if (u.equals("updateRadioText")) return "DABRadioText(" + ENS + "," + sid(dabNow) + ",0," + Car.quote(get("dab.text", "Digital radio text of the emulator")) + "),1";
        }
        if (s.equals("DSIBluetooth") && phone()) {
            if (u.equals("updateBTState")) return "0,1";
            if (u.equals("updateAccessibleMode")) return "4,true,1";
            if (u.equals("updateUserFriendlyName")) return "MHI2 emulator,1";
            if (u.equals("updateHUCandBTHSState")) return (linked ? "1" : "0") + ",1";
            if (u.equals("updateSupportedBTProfiles")) return (2 | 32768 | 0x200000) + ",1";
            if (u.equals("updateDiscoveredDevices")) return "off";
            if (u.equals("updateTrustedDevices")) return "[TrustedDevice(" + pname() + "," + addr() + ",1,5898764,6,1,16," + PROF + "," + (linked ? PROF : 0) + "," + PROF + ")],1";
        }
        if (s.equals("DSIMobileEquipment") && phone()) {   // instance 1 is the second phone's place, always free
            boolean linked = this.linked && inst == 0; int call = inst == 0 ? this.call : 0;
            if (u.equals("updateActivationState")) return "ActivationStateStruct(" + (!linked ? "4,3" : call == 0 ? "5,2" : "2,2") + ",3,0,1.6),1";
            if (u.equals("updateLockState")) return "LockStateStruct(2,0),1";
            if (!linked) return null;
            if (u.equals("updateRegisterState")) return "RegisterStateStruct(1," + net() + ",00101,0),1";
            if (u.equals("updateNetworkProvider")) return "NetworkProviderName(" + net() + ",00101,0),1";
            if (u.equals("updateServiceProvider")) return "ServiceProvider(true,false," + net() + "),1";
            if (u.equals("updateSignalQuality")) return (real != null ? bars : get("phone.signal", "4")) + ",1";
            if (u.equals("updateBatteryChargeLevel")) return (real != null ? charge : get("phone.battery", "80")) + ",1";
            if (u.equals("updateHandsFreeMode")) return "1,1";
            if (u.equals("updatePhoneInformation")) return "PhoneInformation(,,,," + addr() + "," + pname() + ",0,0,0,0,1,1,),1";
            if (u.equals("updateCallList")) return calls() + ",1";
            if (u.equals("updateCallDurationList")) return (call == 4 ? "[CallDuration(1," + (System.currentTimeMillis() - since) / 1000 + ")]" : "[]") + ",1";
        }
        if (s.equals("DSIMobileEquipmentTopology") && phone()) return u.equals("updateTopology") ? "[0,1],1" : u.equals("updateUsage") ? "[1,1],1" : null;
        if (s.equals("DSIWLAN") && wlan()) {
            if (u.equals("updateWlanEnabled")) return "true,1";
            if (u.startsWith("updateWPS") || u.equals("updateDiscoveredNetwork") || u.equals("updateConnectedNetwork")) return "off";
            if (u.equals("updateStartupState")) return "2,1";
            if (u.equals("updateRole") || u.equals("updateRFActive")) return "1,1";
            if (u.equals("updateProfile")) return "Profile(1,emulator,[emulator],0,true," + get("wlan.ssid", "MHI2 emulator") + ",7,2,true," + get("wlan.channel", "6") + "),1";
        }
        return null;
    }

    private static final int PROF = 2 | 32768;   // telephone (hands-free) and music
    private String typed = "";
    private String real, bars = "0", charge = "0";   // a real phone behind the page: its name, signal 0-5, battery in percent
    private String pname() { return real != null ? Car.quote(real) : get("phone.name", "Test phone"); }
    private String addr() { return get("phone.address", "02005E000001"); }
    private String net() { return real != null ? "" : get("phone.network", "Testnet"); }
    private boolean own; private final ArrayList found = new ArrayList();
    private String text() { int k = index(tuned); return "AMFMRadioText(" + pi(tuned) + "," + Car.quote(own ? k < 0 ? "" : name[k] : get("radio.text", "Radio text of the emulator")) + ")"; }
    private static String[] cut(String s) { ArrayList l = new ArrayList(); for (int b = 0;;) { int e = s.indexOf('|', b); l.add(e < 0 ? s.substring(b) : s.substring(b, e)); if (e < 0) return (String[]) l.toArray(new String[l.size()]); b = e + 1; } }   // this Java has no String.split
    /** The window writes other letters than ASCII as \\uXXXX. */
    private static String plain(String s) { StringBuffer b = new StringBuffer(); for (int k = 0; k < s.length(); k++) if (s.charAt(k) == '\\' && k + 5 < s.length() && s.charAt(k + 1) == 'u') { b.append((char) Integer.parseInt(s.substring(k + 2, k + 6), 16)); k += 5; } else b.append(s.charAt(k)); return b.toString(); }
    private int index(int f) { for (int k = 0; k < khz.length; k++) if (khz[k] == f) return k; return -1; }
    private int pi(int f) { int k = index(f); return k < 0 ? 0 : 0xC201 + k; }
    private String station(int f) {
        int k = index(f); String n = k < 0 ? "" : name[k]; boolean r = k >= 0;
        n = Car.quote(n); return "Station(" + n + "," + f + "," + pi(f) + "," + (r ? 5 : 1) + ",10,1," + r + ",false,false,false,false," + r + "," + n + ",false,,,false,0,0,false,false,null)";
    }
    private String calls() { return call == 0 ? "[]" : "[CallInformation(1," + call + ",0,," + number + ",null,129,0,0,0,0,null,0)]"; }

    // ---- requests: true = answered here
    boolean request(Car.Service v, String s, String n, Object[] a) {
        if ((s.equals("DSIAudioManagement") || s.equals("DSISound")) && amp()) return sound(v, s, n, a);
        if (stick && s.startsWith("DSIMedia") && media(v, s, n, a)) return true;
        if (view(v, s, n, a)) return true;
        if (s.equals("DSIBAP")) return cluster(v, n, a);
        if (s.equals("DSIAMFMTuner") && radio()) {
            int x = a.length > 0 && a[0] instanceof Integer ? ((Integer) a[0]).intValue() : 0;
            if (n.equals("selectStation")) { tune(v, x, "selectStationStatus"); return true; }
            if (n.equals("prepareTuning")) { tune(v, x, "prepareTuningStatus"); return true; }
            if (n.equals("selectFrequency")) { tune(v, x, "selectFrequencyStatus"); return true; }
            if (n.equals("tuneFrequencySteps")) { tune(v, limit(tuned + 100 * x), "tuneFrequencyStepsStatus"); return true; }
            if (n.equals("seekStation")) {
                if (x == 1 || x == 2 || x == 5 || x == 6) tune(v, next(x == 1 || x == 5), "seekStationStatus"); else v.say2("seekStationStatus", x == 3 ? "3" : "4", a);
                return true;
            }
            if (n.equals("forceFMUpdate") || n.equals("forceAMUpdate")) { v.say2(n + "Status", "1", a); v.now("updateStationList"); v.say2(n + "Status", "2", a); return true; }
            if (n.equals("setAMBandRange")) { v.say2("setAMBandRangeStatus", "2", a); return true; }
            if (n.equals("switchAF")) { v.say2("updateAFSwitchStatus", "$0,1", a); return true; }
            if (n.equals("switchREG")) { v.say2("updateREGSwitchStatus", "$0,1", a); return true; }
            if (n.equals("switchLinkingDeviceUsage")) { v.say2("updateLinkingUsageStatus", "$0,1", a); return true; }
        }
        if (s.equals("DSIDABTuner") && rx != null && rx.request(n, a)) return true;
        if (s.equals("DSIDABTuner") && dab()) {
            if (n.equals("selectService")) {
                int m = num(a, 0); if (m == 5) { v.say2("selectServiceStatus", "2", null); return true; }
                int k = m == 4 ? num(a, 5) : -1; long id = a[1] instanceof Number ? ((Number) a[1]).longValue() : 0; for (int i = 0; m != 4 && i < dabName.length; i++) if (sid(i) == id) k = i;
                if (k < 0 || k >= dabName.length) { v.say2("selectServiceStatus", "4", null); return true; }
                v.say2("selectServiceStatus", "1", null); dabTune(v, k); v.say2("selectServiceStatus", "3", null); return true;
            }
            if (n.equals("seekService")) { int m = num(a, 0); if (m == 4) { v.say2("seekServiceStatus", "2", null); return true; } boolean down = m == 2 || m == 7 || m == 9 || m == 11; v.say2("seekServiceStatus", "1", null); dabTune(v, (dabNow + (down ? dabName.length - 1 : 1)) % dabName.length); v.say2("seekServiceStatus", "3", null); return true; }
            if (n.equals("tuneEnsemble")) { if (num(a, 0) == 3) { v.say2("tuneEnsembleStatus", "2", null); return true; } v.say2("tuneEnsembleStatus", "1", null); dabTune(v, dabNow); v.say2("tuneEnsembleStatus", "3", null); return true; }
            if (n.equals("prepareTuning")) { v.say2("prepareTuningStatus", "1", null); v.say2("prepareTuningStatus", "2", null); return true; }
            if (n.equals("forceLMUpdate")) { v.say2("forceLMUpdateStatus", "1", null); v.now("updateEnsembleList"); v.now("updateServiceList"); v.say2("forceLMUpdateStatus", "2", null); return true; }
            if (n.equals("switchLinking")) { v.say2("updateLinkingSwitchStatus", "$0,1", a); return true; }
            if (n.equals("switchLinkingDeviceUsage")) { v.say2("updateLinkingUsageStatus", "$0,1", a); return true; }
            if (n.equals("switchFrequencyTable")) { v.say2("updateFrequencyTableSwitchStatus", "$0,1", a); return true; }
        }
        if (s.equals("DSIAdbList") && n.indexOf("Speller") > 0) {   // typing a number looks for it in the address book: nobody is in there
            if (n.equals("startSpeller")) typed = ""; else if (n.equals("addSpellerChars")) typed += a[1]; else if (n.equals("removeSpellerChar")) typed = typed.length() > 0 ? typed.substring(0, typed.length() - 1) : ""; else return false;
            v.say2("spellerResult", "0,1,[],0,0123456789+*#," + typed, a); return true;
        }
        String l = n.toLowerCase();
        if (s.equals("DSIMobileEquipment") && phone() && linked) {
            if (real != null && (l.endsWith("dialnumber") || l.endsWith("acceptcall") || l.endsWith("hangupcall"))) {   // the page passes it on to the phone, whose answer comes back as "call set"
                if (l.endsWith("dialnumber")) { number = String.valueOf(a[0]); v.say2("responseDialNumber", "0,null", a); Car.say("handset dial " + number); }
                else if (l.endsWith("acceptcall")) { v.say2("responseAcceptCall", "0", a); Car.say("handset answer"); }
                else { v.say2("responseHangupCall", "0", a); Car.say("handset end"); }
                return true;
            }
            if (l.endsWith("dialnumber")) { number = String.valueOf(a[0]); v.say2("responseDialNumber", "0,null", a); calling(1); later(2000, 1, 2); later(4000, 2, 4); return true; }
            if (l.endsWith("acceptcall")) { v.say2("responseAcceptCall", "0", a); calling(4); return true; }
            if (l.endsWith("hangupcall")) { v.say2("responseHangupCall", "0", a); calling(0); return true; }
        }
        if (s.equals("DSIBluetooth") && phone()) {
            if (n.startsWith("requestConnectService")) { linked = true; v.say2(n.equals("requestConnectService") ? "responseConnectService" : "responseConnectServiceToInstance", addr() + "," + pname() + ",$1,$1,0", a); link(); return true; }
            if (n.equals("requestDisconnectService")) { linked = false; v.say2("responseDisconnectService", "$0,$1,0", a); link(); return true; }
        }
        return false;
    }

    // ---- a digital radio (DAB+) receiver with one made-up ensemble; dab=off is a unit without one, as the DAB-less hardware
    private static final String ENS = "4097,225", FREQ = "FrequencyInfo(201072,8D)";
    private String[] dabName = { "Digital One", "Digital Two", "Digital Three" }; private int dabNow;
    private boolean dab() { return rx != null || "on".equals(set.getProperty("dab")); }
    private static long sid(int k) { return 0x1201 + k; }
    private static String ensemble() { return "EnsembleInfo(" + ENS + ",EMU DAB,Emulator DAB,8D,201072,false,true)"; }
    private String service(int k) { return "ServiceInfo(" + ENS + "," + sid(k) + "," + Car.quote(dabName[k]) + "," + Car.quote(dabName[k]) + ",[10],false,true)"; }
    private void dabTune(Car.Service v, int k) { dabNow = k; String[] u = { "updateSelectedFrequency", "updateSelectedEnsemble", "updateSelectedService", "updateSelectedComponent", "updateSyncStatus", "updateAudioStatus", "updateRadioText" }; for (int i = 0; i < u.length; i++) v.now(u[i]); Car.say("dab " + dabName[k]); }

    private int limit(int f) { return f > 108000 ? 87500 : f < 87500 ? 108000 : f; }
    private int next(boolean up) {
        int best = -1;
        for (int k = 0; k < khz.length; k++) if ((up ? khz[k] > tuned : khz[k] < tuned) && (best < 0 || (up ? khz[k] < best : khz[k] > best))) best = khz[k];
        if (best < 0) for (int k = 0; k < khz.length; k++) if (best < 0 || (up ? khz[k] < best : khz[k] > best)) best = khz[k];
        return best;
    }
    private void tune(Car.Service v, int f, String status) {
        v.say2(status, "1", null); tuned = f; v.now("updateSelectedStation"); v.now("updateRadioText"); v.say2(status, "2", null); heard();
    }

    private long since; private int turn;
    private void calling(int state) {
        final int me = ++turn; if (state == 4 && call != 4) since = System.currentTimeMillis();
        if (state == 4) { Thread t = new Thread("emu-talk") { public void run() { while (call == 4 && turn == me) { Car.Service v = car.live("DSIMobileEquipment/0"); if (v != null) v.now("updateCallDurationList"); try { Thread.sleep(1000); } catch (InterruptedException e) { return; } } } }; t.setDaemon(true); t.start(); }
        call = state; Car.say("call " + state); Car.Service v = car.live("DSIMobileEquipment/0"); if (v == null) return;
        v.now("updateCallList"); v.now("updateActivationState");
    }
    private void later(final long ms, final int from, final int to) {
        Thread t = new Thread("emu-call") { public void run() { try { Thread.sleep(ms); } catch (InterruptedException e) { return; } if (call == from) calling(to); } };
        t.setDaemon(true); t.start();
    }
    private void link() {
        Car.Service b = car.live("DSIBluetooth/0"), m = car.live("DSIMobileEquipment/0"); if (!linked && call != 0) { call = 0; Car.say("call 0"); }
        if (b != null) { b.now("updateTrustedDevices"); b.now("updateHUCandBTHSState"); }
        if (m != null) { String[] u = { "updateActivationState", "updateRegisterState", "updateNetworkProvider", "updateSignalQuality", "updateBatteryChargeLevel", "updatePhoneInformation", "updateCallList" }; for (int k = 0; k < u.length; k++) m.now(u[k]); }
    }

    /** The driver script's words: true = done here. */
    boolean act(String w, String r) {
        if (w.equals("call") && r.startsWith("set ")) { String[] f = cut(r.substring(4) + "||"); if (f[1].length() > 0) number = f[1]; int c = Integer.parseInt(f[0]); if (c == 0) number = ""; if (c != call || c == 3) calling(c); return true; }
        if (w.equals("call")) { if (r.startsWith("in")) { number = r.substring(2).trim(); calling(3); } else calling(r.equals("answer") ? 4 : 0); return true; }
        if (w.equals("volume")) { if (r.equals("mute")) { Car.Service v = car.live("DSIAudioManagement/0"); if (v != null) sound(v, "DSIAudioManagement", over.contains(new Integer(8)) ? "releaseConnection" : "requestConnection", new Object[] { new Integer(8) }); } else { int c = active() == 8 ? ent : active(), d = Integer.parseInt(r.startsWith("+") ? r.substring(1) : r); Car.Service k = car.live("DSIKeyPanel/0"); if (k != null && !dark && !off) k.say2("updateEncoder2", "13,17," + d + ",0,1", null);   /* the HMI only shows its bar; the amplifier changes the volume */ loud(c, volume(c) + d); } return true; }
        if (w.equals("cluster")) {   // "phone": the steering wheel's phone key; "dial <number>": a number picked in the cluster's list
            if (r.startsWith("dial ")) { Car.Service v = car.live("DSIBAP/0"); String t = r.substring(5).trim(); byte[] d = new byte[t.length() + 2]; d[0] = (byte) t.length(); /* number, then an empty name */ for (int k = 0; k < t.length(); k++) d[k + 1] = (byte) t.charAt(k); if (v != null) v.bytes("indicationByteSequence", 40, 26, 4, d); }
            else if (!handset()) Car.say("cluster no call"); return true; }
        if (w.equals("power")) { power(); return true; }
        if (w.equals("sound")) { told = ""; heard(); return true; }   // for a page that was loaded again
        if (w.equals("ignition")) { ignition(r.equals("on")); return true; }
        if (w.equals("usb") && r.startsWith("name ")) { label = plain(r.substring(5)); found.clear(); return true; }   // a real stick: its name, its pieces, then "usb in"
        if (w.equals("usb") && r.startsWith("track ")) { String[] f = cut(r.substring(6)); String[] q = new String[5]; for (int k = 0; k < 5; k++) q[k] = k < f.length ? plain(f[k]) : ""; found.add(new Song(q[1], q[2], q[3], q[4], Integer.parseInt(q[0].trim()))); return true; }
        if (w.equals("usb") && r.equals("test")) { label = "TEST MUSIC"; list = made(); track = at = playing = 0; serial++; r = "in"; }
        if (w.equals("usb") && r.equals("real")) { list = (Song[]) found.toArray(new Song[found.size()]); track = at = playing = 0; serial++; r = "in"; }
        if (w.equals("radio") && r.startsWith("list ")) { String[] f = cut(r.substring(5)); int[] z = new int[f.length]; String[] m = new String[f.length]; boolean on = false; for (int k = 0; k < f.length; k++) { int b = f[k].indexOf(' '); z[k] = Integer.parseInt(f[k].substring(0, b)); m[k] = plain(f[k].substring(b + 1)); on |= z[k] == tuned; } khz = z; name = m; if (!on) tuned = z[0]; own = true; Car.Service v = car.live("DSIAMFMTuner/0"); if (v != null) { v.now("updateStationList"); v.now("updateSelectedStation"); v.now("updateRadioText"); } heard(); return true; }
        if (w.equals("usb")) { stick = r.equals("in"); if (!stick) { playing = at = 0; heard(); } Car.Service v = car.live("DSIMediaBase/0"); if (v != null) { v.now("updateDeviceList"); v.now("updateMediaList"); } return true; }
        if (w.equals("media")) { Car.Service v = car.live("DSIMediaPlayer/0"); if (v == null || playing == 0) return true; if (r.equals("next")) step(v, 1); else if (r.equals("previous")) step(v, -1); else if (r.startsWith("ended ")) { if (Integer.parseInt(r.substring(6)) == track) step(v, 1); } else state(v, r.equals("play") ? 3 : 5); return true; }
        if (w.equals("phone") && r.startsWith("real ")) { real = plain(r.substring(5)); linked = true; link(); return true; }
        if (w.equals("phone") && r.startsWith("bars ")) { String[] f = cut(r.substring(5)); bars = f[0]; charge = f[1]; link(); return true; }
        if (w.equals("phone")) { real = null; linked = r.equals("connect"); link(); return true; }
        if (w.equals("radio")) { Car.Service v = car.live("DSIAMFMTuner/0"); if (v != null) tune(v, Integer.parseInt(r), "selectStationStatus"); return true; }
        return false;
    }
}
