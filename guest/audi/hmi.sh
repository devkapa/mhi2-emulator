# the Audi HMI through the unit's own lsd.sh, with the stand-in car instead of the DSI adapter bundle (JDSIAdmin)
C=/dev/shmem; L=/mnt/app/eso/hmi/lsd
export LOGFILES_DIR=$C OEM=Audi REGION=ER RUN_MODE=normal
mount -uw /mnt/app
sed -e 's#^JDSIAdmin=.*#JDSIAdmin=emu.Car#' $L/bundles.properties > $C/b.p && cat $C/b.p > $L/bundles.properties
grep '^JDSIAdmin=emu.Car' $L/bundles.properties || { echo "the stand-in car could not be put into bundles.properties"; exit 1; }
sed -e 's#^on -p 12 /ifs/jre/bin/j9#/ifs/jre/bin/j9#' -e 's#DSLOG=Ext.Startup=5,Fw.Error=2#DSLOG=all=${LOGLEVEL:-3}#;s#DLOG=all=0#DLOG=all=${LOGLEVEL:-3}#' -e 's#-Xbootclasspath:$BOOTCLASSPATH#-Xbootclasspath:$C/emu.jar$BOOTCLASSPATH#' $L/lsd.sh > $C/lsd.sh
mkdir $C/cfg; cp /etc/eso/production/*.json $C/cfg/; rm $C/cfg/tracing*.json   # without a tracing setup the HMI logs to the console
VMOPTIONS="-Dipl.config.dir=$C/cfg -Dipl.config.myProcName=hmi -Demu.car=$C/car.properties -Demu.up=3 -Dbundles.properties=$L/bundles.properties -Dlsd.bundles=$L/bundles.properties"
[ -z "${LIVE:-}" ] || { stty -echo < $LIVE; VMOPTIONS="$VMOPTIONS -Demu.live=$LIVE"; }   # commands from outside, one per line
VMOPTIONS="$VMOPTIONS $(sed -n 's/.*\(-DSetMenuCoding=[A-Z0-9_:,]*\).*/\1/p' $L/lsd.sh)"   # the car menus of a full car: the unit has this line as a comment
[ -s $C/before.sh ] && ksh $C/before.sh
sed -e "s#^LD_LIBRARY_PATH=#LD_LIBRARY_PATH=/dev/shmem:#" $C/lsd.sh > $C/lsd2.sh   # our graphics libraries first
cd /mnt/app/eso; . $C/lsd2.sh
n=0; while [ $n -lt ${HMISEC:-45} ]; do sleep 5; n=$((n+5)); [ $n -le 20 ] || pidin ar | grep -q '[j]9 ' || { echo "the HMI has ended"; break; }; done
