The emulator as a program with a window, for Mac (Apple silicon and Intel), Windows and Linux. Unpack, open, choose the MHI2 update package you downloaded (`.7z` or `.zip`), press Start.

New in 1.3: your own devices, and buttons that answer.

- **Real USB sticks**: plug one in and the unit lists and plays the music on it, with titles; pull it out and the source is gone
- **Real SD cards** can be chosen at the start; they are only read
- **Real radio stations**: find your local ones and hear their internet streams on their frequencies
- **Your own phone for calls, on a Mac**, over the Mac's Bluetooth: calls on the unit's screen, answered, ended and dialled there. New, and tested only with a stand-in for the phone so far: reports are welcome. CarPlay with a real iPhone does not work, because it needs a genuine Apple chip in the unit
- **Restart, Stop and Quit** show at once what they do. In 1.2 the page kept the old, frozen picture, so they seemed dead and Home and Menu too
- **Home** no longer stays on "Starting navigation…"
- **The number keypad** works; before, it took no digits
- **Start picture** from a `splash.canim` file of yours
- **Smoother**: a swipe reacts in about 20 to 30 ms (68 to 340 before) and draws about half as many pictures again. Pauses of about a second can still happen in the middle of one
- The unit no longer comes up in Arabic by chance

New in 1.2:

- **Opens the update package as you downloaded it**: one `.7z` or `.zip` file, or the first part `.001`. It is unpacked once and checked. RAR and password-protected packages: unpack them yourself and choose the folder
- **The keys of the 9.2-inch unit**: Menu, Home, power, volume up and down, left of the screen. The other buttons and the knobs that this unit does not have are gone; the mouse wheel zooms the map
- **Picture in its own size**, 1280 × 640, in a window about 1,450 points wide or more; before, it was always reduced and slightly blurred
- **Starts sooner and reliably**: the simulated car did not confirm the language, so the unit often waited a minute before its first page, and CarPlay's page could stay away
- **Faster**: most presses react sooner. The unit's clock no longer loses time when the computer is busy, so animations run at their intended length. Swiping is still less smooth than in the car
- The volume keys show the unit's own volume bar

Since 1.1:

- **Sound**: radio, USB music, ringtone and CarPlay, with volume and mute as the unit sets them; microphone for calls
- **Wireless CarPlay with a simulated phone**: Bluetooth, Wi-Fi hand-over, picture, touch, music, calls and a route, through the CarPlay programs you put into the unit. A real iPhone cannot connect
- **Instrument cluster**: song, route and calls as the unit sends them; calls from the steering wheel
- **Map** from an open map file of yours (.osm.pbf, .osm, GeoJSON). Volkswagen's own map packages are encrypted and cannot be shown
- **SD card** from a folder, commands inside the unit, and storage that can be kept over restarts
- Media with a USB stick, ignition off and on; Menu no longer counts as held after a short press

No Volkswagen software is included. The programs are not signed; READ-ME-FIRST.txt says what to click.

Tested with a firmware (K4525) on an Apple-silicon Mac. The Intel Mac, Windows and Linux programs of this version are built and checked automatically with a small test program, not with a firmware.
