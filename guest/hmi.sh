# the HMI through the unit's own lsd.sh, with the stand-in car and screen instead of bundles 1 (services) and 7 (display)
C=/dev/shmem
[ -d /mnt/ota ] || ln -Ps /dev/shmem /mnt/ota   # a partition of its own on the unit; here it lasts as long as the run
sed -e 's#^Bundle.Activator.1 .*#Bundle.Activator.1 = emu.Car#;s#^Bundle.Activator.7 .*#Bundle.Activator.7 = emu.Screen#' /mnt/app/eso/hmi/lsd/config/bundles.properties > $C/bundles.properties
E="-Dbundles.properties=$C/bundles.properties -Demu.car=$C/car.properties -Dopengl.factory.class.name=emu.Screen -Demu.tape=/dev/mnand0t201"
# the screen: its size as the stand-in car tells it (the last -D counts too)
X=$(sed -n 's/^DSIDisplayManagement.getExtents=\*,\([0-9]*\),\([0-9]*\).*/-Demu.width=\1 -Demu.height=\2/p' $C/car.properties); E="$E $X"
[ -s $C/car.play ] && E="$E -Demu.play=$C/car.play"
[ -n "${LIVE:-}" ] && { stty -echo < $LIVE; E="$E -Demu.live=$LIVE"; }
B=$C/emu.jar; [ -s $C/ct.jar ] && B=$C/ct.jar:$B
export PRE="-Xbootclasspath/p:$B" E # after the unit's own options: the last -D counts
sed -e 's#^\$J9 .*#$J9 $PRE $VMOPTIONS $E $BOOTCLASSPATH -jxe $HMI_JXE#' /mnt/app/eso/hmi/lsd/lsd.sh > $C/lsd.sh
[ -s $C/before.sh ] && ksh $C/before.sh
# our DAB receiver program, if it was brought along: the radio signal comes from this computer, from a stick shared with rtl_tcp or from the test transmitter
if [ -s $C/dabd ] && grep -q "^dab=receiver" $C/car.properties; then chmod 755 $C/dabd; Q=$(sed -n 's/^dab.source=//p' $C/car.properties); $C/dabd -s ${Q:-10.173.189.2:1234} -o "mute 1" -o scan & fi
# commands from the window: written to emu.run, their output goes to the messages
( while [ -n "${LIVE:-}" ]; do if [ -f $C/emu.run ]; then sleep 1; cat $C/emu.run > $C/emu.now; rm -f $C/emu.run; echo "[run] started"; ksh $C/emu.now 2>&1; echo "[run] ended"; fi; sleep 1; done ) &
cd /mnt/app/eso; ksh $C/lsd.sh &
while [ -n "${LIVE:-}" ]; do sleep 1000; done
sleep $((SECONDS_TO_RUN-25)); for f in $SHOW; do echo "## $f"; cat $f; done
