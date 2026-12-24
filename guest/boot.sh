waitforpoll /mnt/app/eso 15 50
mount -t ifs -o offset=0x92000000,size=STAGE2SIZE /dev/mem /
export PATH=/bin:/usr/bin:/usr/sbin:/sbin:/proc/boot:/mnt/app/armle/bin:/mnt/app/armle/usr/bin:/mnt/app/armle/usr/sbin:/mnt/app/armle/sbin
waitforpoll /dev/mnand0t200 10 50
dd if=/dev/mnand0t200 bs=512 count=64 of=/dev/shmem/go.sh 2>/dev/null
ksh /dev/shmem/go.sh
echo EMU done
ksh -i
