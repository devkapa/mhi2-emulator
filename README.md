# mhi2-emulator

Runs the main processor of a Harman **MHI2** head unit (MIB2 High, Nvidia Tegra 3, QNX 6.5) on your computer: the unit's own QNX kernel, its own IBM J9 Java machine and its own user interface, from firmware you supply. It is meant for testing changes to the unit's software before they go near a car, and for looking around without one.

**No firmware is included.** You need the update package of your own unit's firmware, as downloaded (`.7z` or `.zip`). This project is not connected with Volkswagen, Harman, Nvidia, BlackBerry or Apple.

## Start here: the program with a window

Get the file for your computer from [Releases](https://github.com/devkapa/mhi2-emulator/releases), unpack it and open it:

- **Mac** (Apple silicon or Intel): `MHI2 emulator`. It is not signed with a paid Apple certificate, so macOS stops it the first time: System Settings > Privacy & Security > Open Anyway.
- **Windows** (10 or newer): `mhi2-emulator.exe`. SmartScreen may ask once.
- **Linux** (x86-64, glibc 2.35 or newer): `./mhi2-emulator`.

A page opens in your browser. Choose the update package you downloaded and press Start. The program takes the four images it needs out of a `.7z` or `.zip` (or the first part, `.001`), checks them against the package's check sums and keeps them in its own folder (about 1.5 GB), so this happens once. RAR and password-protected packages have to be unpacked by you; then choose the folder. Tested with the K4525 update of a Volkswagen MHI2 unit; others may or may not start. The first picture takes about half a minute on a fast computer. Then the screen reacts to the mouse as to a finger, and left of it are the five touch keys of the 9.2-inch unit: Menu, Home, power, volume up and down. In a wide enough window (about 1,450 points) the picture has its own 1280 × 640 points, not enlarged or reduced. The panels below it:

| Panel | What you can do |
|---|---|
| Car, Steering wheel | ignition, the wheel's buttons |
| Sound | hear what the amplifier would play: radio (a made-up programme), USB music, ringtone, CarPlay; use your microphone in CarPlay calls |
| Instrument cluster | what the unit sends to the display behind the steering wheel: song, route, distance, turn arrow, calls. The wheel's phone key accepts and ends calls |
| Radio | real stations, see below; five made-up ones until you add yours |
| Phone | your own phone over Bluetooth (Mac only, see below), or a made-up one |
| USB stick | the music on a real stick or in a folder, see below; or made-up tracks |
| Wireless CarPlay phone | a simulated phone that comes near, pairs over Bluetooth, gets the Wi-Fi details and starts CarPlay with the CarPlay programs **you** put into the unit; then picture, touch, music, calls and a route |
| SD card | a real card or a folder of yours as the SD card; run its start script; get back what the unit wrote |
| Command line | commands inside the unit |

"Try your own changes" loads a jar in front of the HMI's classes. "Keep the unit's storage" keeps what was written to its flash, so a permanent installation can be tried out over several starts; "as new" puts the update's own files back.

**Your own devices.**

- **USB stick:** plug it into the computer. The unit shows its name and the music on it (MP3, AAC, FLAC, WAV, Ogg) with title, artist and album, and you hear the real files. Pull it out and the unit loses the source, as in the car. Files the browser cannot play, such as WMA, stay silent.
- **SD card:** put it into the computer's reader and choose it before the start. It is read once at the start and never written to; what the unit writes to its card can be saved to a folder. A card with very much on it may not fit into memory.
- **Radio:** "Add local stations" looks a station up in the public directory [radio-browser.info](https://www.radio-browser.info) and plays its internet stream on the frequency you enter. The unit shows its name. This is not reception: for that the computer would need a radio receiver, which is not supported yet.
- **Digital radio (DAB+):** set `dab=on` in `car.properties` and the unit offers its DAB band with three made-up stations, also on units sold without a DAB receiver. There is no reception and no sound in that mode. With the [mib2-dab](https://github.com/devkapa/mib2-dab) receiver built in (`DAB=<its folder>` for `app/build.sh`, Mac only so far), tick "Digital radio" before the start: the unit then plays two made-up ensembles, really decoded by that receiver, or what a USB radio stick shared with `rtl_tcp` on port 1234 picks up (not tried with a real stick yet).
- **Phone:** on a Mac, "Connect my phone" makes the Mac's own Bluetooth the unit's hands-free set. Pair the phone with the Mac first (Bluetooth settings open, then pick the Mac on the phone: the phone sees the Mac's name, never the emulator's). Then calls ring on the unit's screen, and the unit answers, ends and dials. **This part is new and has only been tested with a stand-in for the phone, not with a real one.** Contacts and the phone's music are not passed on. macOS asks once whether the program may use Bluetooth.
- **CarPlay with a real iPhone does not work** and will not this way: an iPhone only starts it with a unit that proves itself with a genuine Apple authentication chip, which a computer does not have.

**The start picture.** In the car another processor plays it, from a file `splash.canim` that is not part of the main unit's images. Choose such a file of your own at the start and it plays before the first page. None is included.

**A map.** Volkswagen's map packages are encrypted and tied to a licence for one unit; this program does not get around that and cannot show them. Instead choose an open map file, `.osm.pbf`, `.osm` or GeoJSON, for example an extract of your region from [OpenStreetMap](https://www.openstreetmap.org/copyright). It is drawn under the HMI's own map page (zoom with the mouse wheel, drag) and in the simulated phone's map. Without one, the map page shows an empty grid. There is no address search and no route calculation on the unit's side.

The program answers only on your own computer (127.0.0.1) and only to its own page. The firmware package or folder is only read. What the HMI saves is kept in the program's data folder (`--help` shows it) until you press "Forget the unit's saved settings".

**How far this is tested:** with one firmware, `MHI2_ER_VWG13_K4525` (HMI H29.319.75), on one Apple-silicon Mac. The Intel Mac program ran the same firmware there through Rosetta, about ten times slower. The Windows and Linux programs are built and checked automatically with a small test program on the emulated board, but nobody has yet run them with a firmware. The build machines are about 2.5 times slower than that Mac in the small test, so expect a longer start on a PC. Reports are welcome.

## What is simulated, and what stays different from the car

- **The unit's second processor** (radio, CAN bus, amplifier) and the Bluetooth, Wi-Fi, USB and video hardware are stand-ins. They answer the unit's software as those parts would, so its own programs run unchanged on top, but the unit's own Bluetooth, Wi-Fi and tuner software never touches a real radio wave. A real phone, stick or station is handed to it by the computer. Range, interference, bit rate and reconnecting can only be judged in a car.
- **A real iPhone cannot start CarPlay**, and real CarPlay is not included. The CarPlay phone is a simulation written for this project. It does not check the unit's Apple certificate, and the authentication chip here is an invented one.
- **Voice control** asks for its activation code, as a unit without the licence does. The program does not get around that.
- **Speed and timing.** Four fast cores are emulated on one, so pages open more slowly than in the unit (up to 3 seconds the first time). Buttons therefore count as held only after three times the unit's time (`hold=1` in `car.properties` gives the original).
- A pass here does not prove that something works in the car.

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

Needs: the Xcode command line tools, Python 3, the processor emulation (`sh unicorn/build.sh <folder>`, then `UNICORN=<folder>`; the Python package `unicorn` 2.1 works too, more slowly) and, except for `shell`, a JDK 8 (the unit runs Java 1.3 class files).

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

## Audi (first steps, Mac command line only)

Audi's MHI2 units run the same QNX and Java, but another HMI (`de.audi.atip`, 800 × 480), which draws through its own 2D library on OpenGL ES instead of the OpenGL bundle. `emu-audi.sh` starts that HMI with the same stand-in car and draws what it sends:

```bash
export FW=/path/to/MMX2 JDK=/path/to/jdk8/Contents/Home PYTHON=/path/to/python3-with-numpy
./emu-audi.sh                # http://127.0.0.1:8480: the screen, the buttons and the knob; Ctrl+C ends it
./emu-audi.sh pictures 40    # runs it once, the last pictures as PNG in work/audi-pictures
```

It needs what `emu.sh` needs, plus Python 3.8 with numpy, clang and `ld.lld`. Tested with one firmware, `MHI2_ER_AU57x_P3236` (Audi C7), on one Apple-silicon Mac, with images taken from the unit's own flash, not from an update package. There the system flash lies at 0x3600000 and was formatted with ECC; `EFSAT` and `DEVF_X` change both.

- Works: radio, media, tone and telephone pages, the menu's text, the knob and the buttons, and the car's settings (CAR, then the lower left key). Those show a car with nearly everything (`guest/audi/car.add` says what it has); what you set is kept until the end of the run.
- Missing: the 3D parts (the main menu's pictures, the car), which another program of the unit (Kanzi) draws; navigation, sound, CarPlay, the program with the window.
- `guest/audi/native/gpu.c` takes the place of the graphics libraries and records the calls; `tools/hwgdraw.py` draws them, `tools/mmiwindow.py` serves the page.

## Building the program

`sh app/build.sh out` with a C compiler, Python 3, `UNICORN=<folder>` made by `unicorn/build.sh` (needs cmake) and a JDK 8 (`JDK=<folder>`), clang and `ld.lld` (for the unit's ARM code); `sh app/test.sh out` checks the result without a firmware. The published programs come from `.github/workflows/build.yml`.

## How it works

- `src/mmxemu.c`, `emmc.h`, `nor.h`: the board around [Unicorn](https://github.com/unicorn-engine/unicorn)'s Cortex-A9: interrupt controller, timers, serial port, eMMC and NOR flash. Two extra partitions on the eMMC carry files in and the recording out.
- `src/net.h`: the unit's network over a second serial port, the unit's own pppd against a small gateway in the emulator, without special rights on the Mac.
- `src/unpack.h`: takes the images out of an update package (7z with LZMA/LZMA2, zip); `tools/unpacktest/run.sh` tests it against 7-Zip.
- `src/card.h`: a folder of yours as an SD card (FAT), and back. `src/av.h` and `guest/native/`: small drivers of our own in place of the unit's for the network card, video decoder, sound output, authentication chip and Bluetooth radio; what the unit's programs give them goes to the window.
- `app/phone.js`, `app/carplay.js`: the simulated phone. `tools/phone.js` is the same without a window. `app/map.js`: reads and draws the map file. `app/cluster.js`: the instrument cluster.
- `src/app.c`, `app/page.html`: the program with the window. It contains the core above, prepares the images itself (`src/prep.h`), serves the page and passes the HMI's OpenGL calls to it as they come; the page draws them with WebGL.
- `tools/unlzoz.c`, `mkifs.py`, `mkblob.py`: unpack the second boot stage, put our start script (`guest/boot.sh`) in the first, pack the files for the guest.
- `guest/emu/Car.java`: takes the place of the HMI's service bundle. It implements any service interface the HMI asks for by reflection.
- `guest/emu/Devices.java`: the tuner, amplifier, phone, USB stick, instrument cluster, map view and Wi-Fi hotspot behind those services.
- `guest/emu/Screen.java`, `Tape.java`: take the place of the display bundle and record the OpenGL ES calls; `src/glreplay.c` draws them off-screen on the Mac.
- `guest/stubs`: empty declarations to compile against, written for this project.

## Licence

GNU GPL, version 2 or (at your option) any later version; the text is in `LICENSE`. Version 2 is included because Unicorn, which the programs contain with the changes in `unicorn/mhi2.patch`, is GPL-2.0 ([source](https://github.com/unicorn-engine/unicorn/tree/2.1.4)).
