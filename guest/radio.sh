# What the unit's radio side would bring: the RAM disk, the firewall, Bluetooth with its launcher, the Wi-Fi access point's tool, the
# authentication chip. Programs for wireless CarPlay find here what they find on the unit; which parts are stand-ins is in README.md.
# as create_sysramdisk 20 in the unit's /etc/boot/startup.sh
devb-ram blk cache=512k ram capacity=40960 disk name=sysramdisk > /dev/null 2>&1; for d in 1 2 3 4 5 6 7 8 9; do [ -e /dev/sysramdisk0t77 ] && break; sleep 1; done
mount -t qnx4 /dev/sysramdisk0t77 /ramdisk; touch /ramdisk/.longfilenames; chmod 0444 /ramdisk/.longfilenames; mkdir -p /ramdisk/var/run /ramdisk/mldb /ramdisk/pps /ramdisk/hmi; mkdir -p -m a+rwx /ramdisk/modem_scripts
[ -z "$NET" ] || { sed -e 's/mmx0/lo0/g;/^altq/d;/^ *queue /d;s/ queue *([^)]*)//;s/ queue  *[a-z_]*//' /etc/pf.conf > $C/pf.conf; ln -sP $C/pf.conf /etc/pf.conf; mount -Tio-pkt /lib/dll/lsm-pf-v6.so; pfctl -ef $C/pf.conf > $C/pf.out 2>&1; }
# picture and sound: the stand-ins for Nvidia's drivers, where the unit's programs look for them
for n in nvss_video nvaudio; do for d in /lib /armle/lib /armle/usr/lib /mnt/app/root/lib-target /mnt/app/usr/lib /mnt/app/armle/lib /mnt/app/armle/usr/lib /eso/lib; do [ -f $d/lib$n.so ] && ln -sP $C/lib$n.so $d/lib$n.so; done; done
LD_PRELOAD=$C/libacpchip.so /bin/sleep 1 &
cat > $C/uaputl <<'U'
#!/bin/sh
# Emulator only: answers like Marvell's uaputl 4.10 on the unit; the access point behind it is only these files.
D=/dev/shmem/uap; g() { if [ -f $D.$1 ]; then cat $D.$1; else echo "$2"; fi; }
[ "$1" = -i ] && shift 2; c=$1; shift; B=$(g bss started); ch=$(g ch 11)
case "$c" in
sys_cfg_bss_status) echo "BSS status = $B";;
bss_stop) [ $B = stopped ] && { echo "ERR: Could not stop BSS! BSS already stopped!"; exit 1; }; echo stopped > $D.bss; echo "BSS stopped!";;
bss_start) [ $B = started ] && { echo "ERR: Could not start BSS! BSS already started!"; exit 1; }; echo started > $D.bss; echo "BSS started!";;
sys_cfg_channel_ext) echo dev_name:uap0; if [ -n "$1" ]; then echo $1 > $D.ch; echo "Channel setting successful"; else echo "Mode    = Manual"; echo "Channel = $ch"; if [ $ch -ge 36 ]; then echo "Band    = 5GHz"; else echo "Band    = 2.4GHz"; fi; fi;;
sys_cfg_rates) if [ -n "$1" ]; then echo "Rates setting successful"; else echo "Basic Rates = 0x82 0x84 0x8b 0x96"; echo "Non-Basic Rates = 0xc 0x12 0x18 0x24 0x30 0x48 0x60 0x6c"; fi;;
sys_cfg_tx_power) echo dev_name:uap0; if [ -n "$1" ]; then echo $1 > $D.txp; echo "Tx power setting successful"; else echo "Tx power = $(g txp 9) dBm"; fi;;
sys_cfg_custom_ie) if [ -z "$1" ]; then g ie ""; echo "Querying custom IE successful"; elif [ "$2" = 0 ]; then rm -f $D.ie; echo "custom IE setting successful"; elif g ie "" | grep -q "^$3\$"; then echo "same customer ie already configured!"; exit 1; else { [ -f $D.ie ] && cat $D.ie; echo "Index [0]"; echo "Management Subtype Mask = $2"; echo "IE Buffer"; echo "$3"; } > $D.ie2; cat $D.ie2 > $D.ie; echo "custom IE setting successful"; fi;;
sys_cfg_ssid) echo dev_name:uap0; echo "SSID = MHI2 emulator";;
sys_cfg_wpa_passphrase) echo dev_name:uap0; echo "WPA passphrase = emulator-only";;
sys_cfg_protocol) echo dev_name:uap0; echo "PROTOCOL = WPA2 "; echo "KeyMgmt = PSK";;
sys_cfg_80211d) echo dev_name:uap0; [ -n "$1" ] && echo "802.11D setting successful" || echo "State = enabled";;
sta_list) if [ -f $D.sta ]; then echo "Number of STA = 1"; echo "STA 02:00:00:00:00:01 information:"; else echo "Number of STA = 0"; fi;;
sys_info|sys_cfg_*) echo dev_name:uap0; echo "$c: emulator";;
*) echo "ERR: $c is not supported"; exit 1;;
esac
U
ln -sP $C/libbtradio.so /lib/libb.so.3; BTRADIO_MAKE=$C/btstack LD_PRELOAD=$C/libbtradio.so /bin/sleep 0
chmod 755 $C/btstack $C/uaputl; ln -sP $C/uaputl /mnt/app/armle/sbin/uaputl; ln -sP $C/btstack /eso/bin/apps/btstack
# (a file bt.late holds it back until it is removed: in the car Bluetooth starts about 3 s after the HMI's lsd.sh)
# the unit's launcher: starts btstack, or what lies in the customer folder instead of it, and again whenever it ends
( while [ -f $C/bt.late ]; do sleep 0.2; done; while :; do B=/eso/bin/PhoneCustomer/btstack; [ -x $B ] || B=/eso/bin/apps/btstack; $B btstack 10; sleep 3; done ) &
[ -b /dev/mnand0t12 ] && mount -t dos -o fsi=update,exe=all,ro,sfn=windows,codepage=cp850,hidden=dot /dev/mnand0t12 /fs/sda0   # the SD card, if there is one, with the options of the unit's /etc/mcd.mnt
