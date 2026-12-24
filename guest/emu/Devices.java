package emu;

import java.util.*;

/**
 * Simulated devices behind the car's services: an FM tuner, a phone on Bluetooth and the unit's own Wi-Fi access point.
 * They answer what the HMI asks and change state, so the pages behave as with real ones. No radio waves, no Bluetooth or Wi-Fi
 * protocol: only what the unit's services would report. Set up in car.properties (radio.*, phone.*, wlan.*; "off" leaves one out).
 * Driver actions: "call in <number>", "call answer", "call end", "phone connect", "phone disconnect", "radio <kHz>".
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
        linked = !"disconnected".equals(set.getProperty("phone"));
    }

    private String get(String k, String d) { String v = set.getProperty(k); return v == null ? d : v.trim(); }
    private boolean radio() { return !"off".equals(set.getProperty("radio")); }
    private boolean phone() { return !"off".equals(set.getProperty("phone")); }
    private boolean wlan() { return !"off".equals(set.getProperty("wlan")); }

    // ---- first values: null = not ours
    String first(String s, int inst, String u) {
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
            if (u.equals("updateSignalQuality")) return get("phone.signal", "4") + ",1";
            if (u.equals("updateBatteryChargeLevel")) return get("phone.battery", "80") + ",1";
            if (u.equals("updateHandsFreeMode")) return "1,1";
            if (u.equals("updatePhoneInformation")) return "PhoneInformation(,,,," + addr() + "," + pname() + ",0,0,0,0,1,1,),1";
            if (u.equals("updateCallList")) return calls() + ",1";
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
    private String pname() { return get("phone.name", "Test phone"); }
    private String addr() { return get("phone.address", "02005E000001"); }
    private String net() { return get("phone.network", "Testnet"); }
    private String text() { return "AMFMRadioText(" + pi(tuned) + "," + get("radio.text", "Radio text of the emulator") + ")"; }
    private int index(int f) { for (int k = 0; k < khz.length; k++) if (khz[k] == f) return k; return -1; }
    private int pi(int f) { int k = index(f); return k < 0 ? 0 : 0xC201 + k; }
    private String station(int f) {
        int k = index(f); String n = k < 0 ? "" : name[k]; boolean r = k >= 0;
        return "Station(" + n + "," + f + "," + pi(f) + "," + (r ? 5 : 1) + ",10,1," + r + ",false,false,false,false," + r + "," + n + ",false,,,false,0,0,false,false,null)";
    }
    private String calls() { return call == 0 ? "[]" : "[CallInformation(1," + call + ",0,," + number + ",null,129,0,0,0,0,null,0)]"; }

    // ---- requests: true = answered here
    boolean request(Car.Service v, String s, String n, Object[] a) {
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
        String l = n.toLowerCase();
        if (s.equals("DSIMobileEquipment") && phone() && linked) {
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

    private int limit(int f) { return f > 108000 ? 87500 : f < 87500 ? 108000 : f; }
    private int next(boolean up) {
        int best = -1;
        for (int k = 0; k < khz.length; k++) if ((up ? khz[k] > tuned : khz[k] < tuned) && (best < 0 || (up ? khz[k] < best : khz[k] > best))) best = khz[k];
        if (best < 0) for (int k = 0; k < khz.length; k++) if (best < 0 || (up ? khz[k] < best : khz[k] > best)) best = khz[k];
        return best;
    }
    private void tune(Car.Service v, int f, String status) {
        v.say2(status, "1", null); tuned = f; v.now("updateSelectedStation"); v.now("updateRadioText"); v.say2(status, "2", null);
    }

    private void calling(int state) {
        call = state; Car.Service v = car.live("DSIMobileEquipment/0"); if (v == null) return;
        v.now("updateCallList"); v.now("updateActivationState");
    }
    private void later(final long ms, final int from, final int to) {
        Thread t = new Thread("emu-call") { public void run() { try { Thread.sleep(ms); } catch (InterruptedException e) { return; } if (call == from) calling(to); } };
        t.setDaemon(true); t.start();
    }
    private void link() {
        Car.Service b = car.live("DSIBluetooth/0"), m = car.live("DSIMobileEquipment/0"); if (!linked) call = 0;
        if (b != null) { b.now("updateTrustedDevices"); b.now("updateHUCandBTHSState"); }
        if (m != null) { String[] u = { "updateActivationState", "updateRegisterState", "updateNetworkProvider", "updateSignalQuality", "updateBatteryChargeLevel", "updatePhoneInformation", "updateCallList" }; for (int k = 0; k < u.length; k++) m.now(u[k]); }
    }

    /** The driver script's words: true = done here. */
    boolean act(String w, String r) {
        if (w.equals("call")) { if (r.startsWith("in")) { number = r.substring(2).trim(); calling(3); } else calling(r.equals("answer") ? 4 : 0); return true; }
        if (w.equals("phone")) { linked = r.equals("connect"); link(); return true; }
        if (w.equals("radio")) { Car.Service v = car.live("DSIAMFMTuner/0"); if (v != null) tune(v, Integer.parseInt(r), "selectStationStatus"); return true; }
        return false;
    }
}
