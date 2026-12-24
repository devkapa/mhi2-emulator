# mhi2-emulator

Runs the main processor of a Harman **MHI2** head unit (MIB2 High, Nvidia Tegra 3, QNX 6.5) on your computer: the unit's own QNX kernel, its own IBM J9 Java machine and its own user interface, from firmware you supply. It is meant for testing changes to the unit's software before they go near a car, and for looking around without one.

**No firmware is included.** You need the unpacked firmware update of your own unit. This project is not connected with Volkswagen, Harman, Nvidia, BlackBerry or Apple.

## Start here: the program with a window

Get the file for your computer from [Releases](https://github.com/devkapa/mhi2-emulator/releases), unpack it and open it:

- **Mac** (Apple silicon or Intel): `MHI2 emulator`. It is not signed with a paid Apple certificate, so macOS stops it the first time: System Settings > Privacy & Security > Open Anyway.
- **Windows** (10 or newer): `mhi2-emulator.exe`, with `unicorn.dll` next to it. SmartScreen may ask once.
- **Linux** (x86-64, glibc 2.35 or newer): `./mhi2-emulator`.

A page opens in your browser. Choose the update's folder and press Start. The first picture takes about a minute. Then the screen reacts to the mouse as to a finger, and around it are the unit's buttons and knobs, the steering wheel buttons, the ignition, five radio stations and a phone that can call the car. "Try your own changes" loads a jar in front of the HMI's classes. The page also has the unit's messages and a command line.

The program answers only on your own computer (127.0.0.1) and only to its own page. The firmware folder is only read. What the HMI saves is kept in the program's data folder (`--help` shows it) until you press "Forget the unit's saved settings".

**How far this is tested:** with one firmware, `MHI2_ER_VWG13_K4525` (HMI H29.319.75), on one Apple-silicon Mac. The Intel Mac program ran the same firmware there through Rosetta, about ten times slower. The Windows and Linux programs are built and checked automatically with a small test program on the emulated board, but nobody has yet run them with a firmware. The build machines are about 2.5 times slower than that Mac in the small test, so expect a longer start on a PC. Reports are welcome.

## What does not work

- The unit's second processor (radio, CAN bus, amplifier) and its Bluetooth, Wi-Fi and USB hardware are not emulated. Radio, phone, ignition, buttons and touch are played by a stand-in that talks to the HMI as those parts would.
- No sound, no video, no map: navigation stays at "Checking navigation data", Media at "Starting Media". Voice control asks for an activation code.
- Where the unit shows CarPlay's picture, the window shows a note. The picture comes from the phone and does not pass through the HMI.
- The Menu button sometimes acts as if held, and the service mode opens after two seconds. Press Menu again.
- It is slower than a real unit and its timing differs. A pass here does not prove that something works in the car.

## The command line (Mac)

For automatic tests, without a window:

| Mode | What it does |
|---|---|
| `emu.sh prepare` | builds the tools and prepares the boot images |
| `emu.sh shell` | boots QNX to a root shell on the serial console |
| `emu.sh run <script.sh>` | runs a shell script in the unit |
| `emu.sh java <class> [args]` | runs a class from `CLASSES=<jar>` on the unit's J9, with the HMI's class library |
| `emu.sh loadall` | loads and initialises every class of `JAR=<jar>` and lists those that fail |
| `emu.sh hmi [seconds]` | starts the whole HMI, follows a script of taps, keys and car messages, saves what it draws as PNG |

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
PLAY=example.play ./emu.sh hmi 130
```

The firmware files are only read; the unit's writes stay in memory. `FILES` puts more files into the unit, and `NET` connects its network to the Mac over a serial line: `NET=tcp:8080:80` opens the unit's port 80 as 127.0.0.1:8080. Results go to `EMU_DIR` (default `./work`): `hmi.txt` (console) and `pictures/`. All settings are listed at the top of `emu.sh`, the script format in `example.play`, the car's values in `car.properties`.

## Building the program

`sh app/build.sh out` with a C compiler, Python 3, the Python package `unicorn` 2.1.4 and a JDK 8 (`JDK=<folder>`); `sh app/test.sh out` checks the result without a firmware. The published programs come from `.github/workflows/build.yml`.

## How it works

- `src/mmxemu.c`, `emmc.h`, `nor.h`: the board around [Unicorn](https://github.com/unicorn-engine/unicorn)'s Cortex-A9: interrupt controller, timers, serial port, eMMC and NOR flash. Two extra partitions on the eMMC carry files in and the recording out.
- `src/net.h`: the unit's network over a second serial port, the unit's own pppd against a small gateway in the emulator, without special rights on the Mac.
- `src/app.c`, `app/page.html`: the program with the window. It contains the core above, prepares the images itself (`src/prep.h`), serves the page and passes the HMI's OpenGL calls to it as they come; the page draws them with WebGL.
- `tools/unlzoz.c`, `mkifs.py`, `mkblob.py`: unpack the second boot stage, put our start script (`guest/boot.sh`) in the first, pack the files for the guest.
- `guest/emu/Car.java`: takes the place of the HMI's service bundle. It implements any service interface the HMI asks for by reflection.
- `guest/emu/Devices.java`: the tuner, the phone and the Wi-Fi hotspot behind those services.
- `guest/emu/Screen.java`, `Tape.java`: take the place of the display bundle and record the OpenGL ES calls; `src/glreplay.c` draws them off-screen on the Mac.
- `guest/stubs`: empty declarations to compile against, written for this project.

## Licence

GNU GPL, version 2 or (at your option) any later version; the text is in `LICENSE`. Version 2 is included because Unicorn, which the programs contain, is GPL-2.0 ([source](https://github.com/unicorn-engine/unicorn/tree/2.1.4)).
