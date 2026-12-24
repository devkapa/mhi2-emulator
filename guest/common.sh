# guest side: system flash, message queues, pipes, loopback network, the service configuration
slay -f fsmounter 2>/dev/null
export LD_LIBRARY_PATH=/proc/boot:/lib:/usr/lib:/lib/dll:/eso/lib/:/armle/lib:/armle/usr/lib:/armle/lib/dll:/root/lib-target
devf-generic-tegra2 -s0x48000000,64M -r -b5 -w0 -p400,32
mqueue; pipe; random -t; io-pkt-v6-hc; devc-pty &
waitforpoll /etc/eso/production/framework.json 10 50
export IPL_CONFIG_DIR=/etc/eso/production RUN_MODE=normal OEM=VW REGION=ER HOME=/dev/shmem PROJECT=MMX2
waitforpoll /dev/socket 5 50; ifconfig lo0 127.0.0.1 up
X=""; for f in /mnt/app/eso/hmi/lsd/jars/*.zip; do X=$X:$f; done
# j9run <class> [args]: a class of t.jar on the unit's J9 with the HMI's own class library, our jar in front
j9run(){ ( export LD_PRELOAD=/lib/libecpp-ne.so.4 LD_LIBRARY_PATH=/ifs/jre/bin:$LD_LIBRARY_PATH
  /ifs/jre/bin/j9 -jcl:foun11 -Xmo42m -Xmx46m -Xbootclasspath/p:/dev/shmem/ct.jar -Xbootclasspath/a:/ifs/lsd.jxe:/ifs/jre/lib/charconv.zip:/dev/shmem/t.jar:/dev/shmem/emu.jar$X $* 2>&1 ); }
# the network: the unit's own pppd on the first serial port; the emulator is at the other end (src/net.h)
if [ -n "$NET" ]; then
  devc-ser8250-tegra2 -e -F -S -b115200 -c408000000 -u2 0x70006000^2,68
  waitforpoll /dev/ser2 5 50
  /mnt/app/armle/usr/sbin/pppd /dev/ser2 115200 noauth local nocrtscts nodetach noipv6 novj noccp 10.0.2.15:10.0.2.2 > /dev/shmem/ppp.log 2>&1 &
fi
