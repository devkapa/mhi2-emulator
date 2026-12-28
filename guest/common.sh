# guest side: system flash, message queues, pipes, loopback network, the service configuration
slay -f fsmounter 2>/dev/null
export LD_LIBRARY_PATH=/proc/boot:/lib:/usr/lib:/lib/dll:/eso/lib/:/armle/lib:/armle/usr/lib:/armle/lib/dll:/root/lib-target
devf-generic-tegra2 $DEVF_X -s0x48000000,64M -r -b5 -w0 -p400,32
mqueue; pipe; random -t; devc-pty &
# the network: the unit's own virtual PCIe Ethernet driver; the emulated card and what is behind it are in src/net.h
if [ -n "$NET" ]; then LD_PRELOAD=/dev/shmem/libnetcard.so io-pkt-v6-hc -d mib-mmx irq=131,mac=020000000001 -p tcpip pkt_typed_mem=1to1; else io-pkt-v6-hc; fi
waitforpoll /etc/eso/production/framework.json 10 50
export IPL_CONFIG_DIR=/etc/eso/production RUN_MODE=normal OEM=VW REGION=ER HOME=/dev/shmem PROJECT=MMX2
waitforpoll /dev/socket 5 50; ifconfig lo0 127.0.0.1 up
[ -z "$NET" ] || { ifconfig uap0 10.173.189.1 netmask 255.255.255.0 up; ping -c 1 -w 1 10.173.189.2 > /dev/null 2>&1 & }
X=""; for f in /mnt/app/eso/hmi/lsd/jars/*.zip; do X=$X:$f; done
# j9run <class> [args]: a class of t.jar on the unit's J9 with the HMI's own class library, our jar in front
j9run(){ ( export LD_PRELOAD=/lib/libecpp-ne.so.4 LD_LIBRARY_PATH=/ifs/jre/bin:$LD_LIBRARY_PATH
  /ifs/jre/bin/j9 -jcl:foun11 -Xmo42m -Xmx46m -Xbootclasspath/p:/dev/shmem/ct.jar -Xbootclasspath/a:/ifs/lsd.jxe:/ifs/jre/lib/charconv.zip:/dev/shmem/t.jar:/dev/shmem/emu.jar$X $* 2>&1 ); }
