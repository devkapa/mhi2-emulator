# mhi2-emulator

Runs the main processor of a Harman **MHI2** head unit (MIB2 High, Nvidia Tegra 3, QNX 6.5) on a Mac: the unit's own QNX kernel, its own IBM J9 Java machine and its own user interface, from firmware you supply. It is meant for testing changes to the unit's software before they go near a car.

**No firmware is included.** You need an unpacked firmware of your own unit. This project is not connected with Volkswagen, Harman, Nvidia, BlackBerry or Apple.

## What works

Tested with one firmware only, `MHI2_ER_VWG13_K4525` (HMI H29.319.75), on an Apple-silicon Mac.

| Mode | What it does |
|---|---|
| `emu.sh prepare` | builds the tools and prepares the boot images |
| `emu.sh shell` | boots QNX to a root shell on the serial console |
| `emu.sh java <class> [args]` | runs a class from `CLASSES=<jar>` on the unit's J9, with the HMI's class library |
| `emu.sh loadall` | loads and initialises every class of `JAR=<jar>` and lists those that fail |
| `emu.sh hmi [seconds]` | starts the whole HMI, follows a script of taps, keys and car messages, saves what it draws as PNG |

The HMI reaches its main menu after about 55 seconds of unit time and takes taps after about 65.

## What does not

- The radio processor (RCC), the CAN bus, Bluetooth, Wi-Fi, USB, sound, video and the navigation map are not emulated.
- The services of the car side are replaced by a stand-in (`guest/emu/Car.java`) that gives neutral first values. Many pages are therefore empty, and some tiles do not open or open another page than on a real unit.
- There is no live window. The HMI's OpenGL calls are recorded in the unit and drawn on the Mac afterwards.
- Timing is not that of the real unit. A pass here does not prove that something works in the car.

## Use

Needs: the Xcode command line tools, Python 3, [Unicorn](https://www.unicorn-engine.org) 2.1 (`pip install unicorn`) and, except for `shell`, a JDK 8 (the unit runs Java 1.3 class files).

`FW` is the folder of the unpacked firmware's main unit (`MMX2`), with these files:

```
app/<n>/default/app.img   efs-sys/<n>/default/efs-system.img
mifs-stage1/<n>/default/mifs-stage1.img   mifs-stage2/<n>/default/mifs-stage2.img
```

```bash
export FW=/path/to/MMX2 JDK=/path/to/jdk8/Contents/Home
./emu.sh shell
JAR=my-patch.jar ./emu.sh loadall
PLAY=example.play ./emu.sh hmi 100
```

The firmware files are only read; the unit's writes stay in memory. Results go to `EMU_DIR` (default `./work`): `hmi.txt` (console) and `pictures/`. All settings are listed at the top of `emu.sh`, the script format in `example.play`, the car's values in `car.properties`.

## How it works

- `src/mmxemu.c`, `emmc.h`, `nor.h`: the board around [Unicorn](https://github.com/unicorn-engine/unicorn)'s Cortex-A9: interrupt controller, timers, serial port, eMMC and NOR flash. Two extra partitions on the eMMC carry files in and the recording out.
- `tools/unlzoz.c`, `mkifs.py`, `mkblob.py`: unpack the second boot stage, put our start script (`guest/boot.sh`) in the first, pack the files for the guest.
- `guest/emu/Car.java`: takes the place of the HMI's service bundle. It implements any service interface the HMI asks for by reflection.
- `guest/emu/Screen.java`, `Tape.java`: take the place of the display bundle and record the OpenGL ES calls; `src/glreplay.c` draws them off-screen on the Mac.
- `guest/stubs`: empty declarations to compile against, written for this project.

## Licence

GNU GPL, version 2 or (at your option) any later version; the text is in `LICENSE`. Version 2 is included because Unicorn, which this links to but does not contain, is GPL-2.0.
