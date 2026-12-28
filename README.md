<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo-light.svg">
    <img src="docs/images/logo-dark.svg" alt="SampleBoot: one card, every OS" width="560">
  </picture>
</h1>

<p align="center"><b>A boot selector for the Akai MPC Sample</b></p>

<p align="center">
  <a href="https://sampleboot.com"><b>sampleboot.com</b></a> ·
  <a href="https://github.com/pxcm/SampleBoot/releases/latest">Download</a> ·
  <a href="https://youtu.be/GYcvyKqpDZo">Video</a> ·
  <a href="https://sampleboot.com/theme-editor.html">Theme editor online</a> ·
  <a href="ROADMAP.md">Roadmap</a> ·
  <a href="https://ko-fi.com/paxicom">Support on Ko-fi</a>
</p>

![SampleBoot on the MPC Sample: the stock firmware and two custom OSes in the boot menu](docs/images/sampleboot-hero.png)

SampleBoot is a boot menu for the **Akai MPC Sample**. Custom OSes for the MPC
Sample, such as [Melodee](https://github.com/keremimo/melodee-sample),
[SampQOL OS](https://github.com/snarebes/SampQOL-OS) and
[MPC Simple](https://sourceforge.net/projects/mpcsimple/), start from an `autorun`
folder on the SD card, and a card holds only one of them. To change OS you had
to swap SD cards, or move `autorun` folders around on a computer, and your
projects ended up spread over several cards.

With SampleBoot, **one SD card holds them all**: the stock firmware, every custom
OS and as many versions of each as you like. When the MPC starts, turn the
encoder, push it, and the system you chose starts. Your projects and samples
stay on the same card.

- It starts from the SD card. It does not change the stock firmware.
- Without the card, or with its `autorun` folder renamed, the MPC starts as
  stock.
- The stock Akai app is always one of the choices.
- Works with stock firmware 1.3.0.12 and 1.4.0.8, from the same card
  (on 1.4, with Developer Mode on: see [Firmware 1.4](#firmware-14)).
  See [Works with](#works-with) for the systems known to work.
- SampleBoot includes no OS: you download each one from its own project.

## Features

**Boot menu**

- A splash screen at power-on: the logo appears in bands under a glowing scan
  line (or line by line, as in 1.0). Dark, light, your own image, or off.
- A full-screen carousel, or a list: turn the encoder to browse, push it to
  start. SHIFT + B3 switches between them.
- Every system shows its own image, or a title screen with its name.
- **Favourites:** SHIFT + B1 marks the system with a star, SHIFT + B2 shows only
  the favourites.
- **Find a system by name:** strike a pad and type a few letters with the pads,
  as on an old phone keypad. The menu shows only the systems whose name has
  them.
- **Options on the MPC:** SHIFT + push the encoder. Change the settings, switch
  theme, or change any colour with K1, K2 and K3.
- Starts the system on screen by itself after 10 seconds (20 once you browse),
  with beeps in the last 5 seconds that follow the Main Volume knob. The last
  choice comes first next time.
- Press POWER in the menu to switch the MPC off.
- The pad and button lights left on by the previous app are switched off.

**One card, many systems**

- Add an OS by copying its release folder into `autorun/mods/`. No tools, no
  computer setup.
- **SD card on a computer:** from the options, lend the card to a computer over
  the USB cable, add or change systems, eject it, and the menu reads the card
  again. No need to take the card out.
- Keep several versions of the same OS and go back to an older one in a few
  seconds.
- Give each system a name and an image, or hide it without deleting it.

**Safety**

- If a system does not start within 60 seconds, the stock app starts instead.
- Every audio setting it touches is put back before the chosen system starts.
- `last-boot.log` on the card tells what happened at the last boot, and
  `boot-history.log` keeps the last 10 boots, each with its date.
- `detected-firmware.txt` says which stock firmware the MPC runs, for tools
  that read the card from a computer.

**Your look**

- Six ready-made themes, and themes of your own, chosen in the options on the
  MPC: the screen changes as you turn the encoder.
- Every colour on screen can be changed, on the MPC itself (K1, K2 and K3 turn
  red, green and blue) or in `sampleboot.conf`.
- The **theme editor**, a page that runs offline in your browser, previews every
  screen exactly as the MPC draws it, writes the file for you and saves your
  colours as a theme.

<p align="center">
  <img src="docs/images/sampleboot-screens-1.png" alt="A system with its own image, a generated title screen, the switch-off question" width="800"><br>
  <img src="docs/images/sampleboot-screens-2.png" alt="Starting a system, switching off, another system's image" width="800">
</p>

## Works with

SampleBoot runs each system's own `autorun` folder, unchanged, so any OS that
starts from `autorun` should work. These are the ones known to work so far.

| System | Firmware 1.3.0.12 | Firmware 1.4.0.8 | Checked by | Notes | From |
|---|---|---|---|---|---|
| Stock firmware | ✓ | ✓ | Tested | On 1.4, checked in the [Virtual MPC Sample](https://github.com/orrpunk-art/virtual-mpc-sample) emulator and on a real MPC | Akai Professional |
| SampQOL OS | 0.1.4.7 – 0.5.2 | 0.5.0 – 0.5.2 | Tested | 0.5.0: copy its release folder as it is (SampleBoot 1.0.6 or later). 16 USB outputs: SampleBoot 1.0.1 or later | [beatops.io/sampqol](https://beatops.io/sampqol) |
| Melodee | 0.1.0 – 0.18.1 | 0.10.4, 1.0.3 | Tested | Update it by replacing its folder | [keremimo/melodee-sample](https://github.com/keremimo/melodee-sample) |
| MPC Simple | 1.0 Beta 1 – Beta 17 | 1.0 Beta 17 – Beta 18 | Tested | From Beta 15: its `MPC-Simple` folder (the program and the stem models) goes at the top of the card, next to `autorun`; only its `autorun` folder and `autorun.sh` go into `autorun/mods/<name>/`. Without `MPC-Simple/Models` at the top, stem separation says "stem model not found". Don't add `sampleboot.inplace` | [mpcsimple.com](https://mpcsimple.com/) |
| MPCTRACKER | 0.1.0 – 0.1.1 | – | Tested | 0.1.0 needs an empty `sampleboot.inplace` file in its folder (SampleBoot 1.0.2 or later); 0.1.1 doesn't | [jeffwebb-to/mpc-sample-tracker](https://github.com/jeffwebb-to/mpc-sample-tracker) |
| MPC 600 S | v1.7b – v2.2L | v2.2L – v2.3 | Tested | Copy its release folder as it is. Its MPC600S data folder is then inside it: to use the one at the top of the card, add an empty `sampleboot.inplace` file. From v2.2J it starts at once from SampleBoot (before, it waited about 45 s) | [LA-2500/MPC-600-S](https://github.com/LA-2500/MPC-600-S) |
| Am MOD | r30d-beta3 – r32e1 | r33a | Tested | Needs SampleBoot 1.0.3 or later. Copy the contents of its `autorun` folder into `autorun/mods/<name>/`. On firmware 1.4 use r33a, the build for 1.4: it also needs the stock app 1.3.0.12, added with Am MOD's own installer | [AlekseyMalykh/am-mod](https://github.com/AlekseyMalykh/am-mod) |
| DFOS | V.0.1.105 – V.0.4.4 | V.0.4.4 | Tested | V.0.4.4: copy its release folder as it is | – |
| Rhythmer OS | 0.2.0 – 0.4.0 | 0.3.0 – 0.4.0 | Tested | Keep its `Rhythmer` and `Samples` folders at the card root | [jazzyrhythmer.github.io/mpc-sample](https://jazzyrhythmer.github.io/mpc-sample/) |
| MPC SXL | alpha.0.1.0 | ✓ | Tested | Install it with the SampleBoot option of its installer, or see [MPC SXL](#mpc-sxl) | [mpcsxl.com](https://mpcsxl.com) |
| DSB | Pro RC16b | 1.0 Beta | Tested | Its zip is meant for the card root: make a folder in `autorun/mods/` (for example `DSB-Pro`) and put everything from the zip in it (`autorun`, `HS-OS` and the rest), plus an empty `sampleboot.inplace` file. Without that file DSB can't reach the folders at the card root | – |
| MPC Calculator | 0.1.1-beta | 0.1.1-beta | Tested | | [2wenty2wo/MPC-Calculator](https://github.com/2wenty2wo/MPC-Calculator) |
| SYNTHPLE | – | 0.4.18 Public Beta | Tested | Ready for SampleBoot: copy its release folder into `autorun/mods/`, it has its own name and image. Use the build for your firmware | [algorythmsounds.com](https://www.algorythmsounds.com) |

The firmware columns show the versions known to work. *–*: not checked on that
firmware yet. *✓*: works, version not noted.
*Tested*: on the author's MPC Sample.
*User report*: a user confirmed it works.

*Author*: the system's author added SampleBoot support and checked it.
Using another system with SampleBoot? Open an
[issue](https://github.com/pxcm/SampleBoot/issues) with its name and version,
and it goes on the list.

### MPC SXL

MPC SXL starts from SampleBoot since alpha.0.1.0. Its installer on
[mpcsxl.com](https://mpcsxl.com) has a **SampleBoot** option that sets it up
in `autorun/mods/SXL/` (and installs SampleBoot too, on a card that doesn't
have it yet). To set it up by hand:

1. Copy the contents of SXL's `autorun` folder into `autorun/mods/<name>/`,
   not the `autorun` folder itself: SXL doesn't start from
   `autorun/mods/<name>/autorun/`.
2. Copy SXL's `SXL/State/current.json` to `autorun/mods/<name>/State/`.
   Without it SXL shows its installer screen instead of starting.

On firmware 1.4, don't install SXL in the card's own `autorun/` folder on a
card with SampleBoot: from there, every time SXL starts it copies its own
start script over the `autorun.sh` at the top of the card, which is
SampleBoot's, and the menu no longer appears. To get the menu back, copy
SampleBoot's `autorun.sh` to the top of the card again.

## Requirements

- Akai MPC Sample with firmware 1.3.0.12, or 1.4.0.8 with Developer Mode on
- An SD card, and a computer to copy files to it
- The custom OSes you want, downloaded from their own projects
- Optional: Python 3, for the helper script

## Install

**Back up your SD card first.**

1. Download `SampleBoot-1.1.0.zip` from
   [Releases](../../releases) and unzip it.
2. Copy its `autorun` folder and its `autorun.sh` file to the top level of the
   SD card. (Firmware 1.3.0.12 only needs the folder; 1.4 needs the file too.)
   If the card already has an `autorun` folder from an OS, move that folder
   aside first: it becomes one of your systems in the next step.
3. For each OS, make a folder in `autorun/mods/` with the name you want in the
   menu, and copy into it what the OS's release puts at the top of the card:
   its `autorun` folder and, if it has one, its `autorun.sh`. If the OS also
   comes with a folder for the top level of the card (MPC Simple's
   `MPC-Simple`), copy that one to the top level, as its instructions say.
4. Put the card in the MPC and switch it on. On firmware 1.4, see
   [Firmware 1.4](#firmware-14) first.

The card then looks like this:

```text
autorun.sh                                  starts SampleBoot on firmware 1.4
autorun/
  autorun.sh  autorun.json  autorun.check   SampleBoot's launcher, do not edit
  sampleboot/                               SampleBoot itself and its settings
  mods/
    SampQOL 0.5.0/
      autorun.sh         SampQOL's release, as it is
      autorun/
    Melodee 0.11.0/
      autorun.sh         Melodee's release, as it is
      autorun/
```

Copying only an OS's `autorun` folder into `autorun/mods/` and renaming it, as
before SampleBoot 1.0.6, still works, except for systems that check their own
`autorun.sh` (SampQOL 0.5.0 and later).

To add, update or remove an OS later, copy, replace or delete its folder in
`autorun/mods/`. A folder whose name starts with `_` is hidden from the menu.

### Firmware 1.4

From firmware 1.4, the MPC no longer starts the card's `autorun` folder by
itself. It starts only an `autorun.sh` at the top of the card, and only with
**Developer Mode** on:

1. On the MPC, hold **SHIFT** and press **Pad 8** (MIDI Config). Under
   **Dev Enhancements (Beta)**, turn **Developer Mode** on. Note: the MPC
   records permanently that Developer Mode was turned on.
2. Put the card in. The MPC asks whether to run the script on the card: choose
   **Yes**, and SampleBoot's menu appears.
3. When the stock app starts again (you chose the stock firmware, or another
   system went back to it), the MPC asks again: **Yes** brings SampleBoot's
   menu back, **No** keeps the stock app.

The menu appears about half a minute later than on 1.3, because the stock app
starts first and asks. Not every system runs on 1.4 yet (SampQOL does from
0.5.0, Am MOD from r33a): see [Works with](#works-with). If the card has an
`autorun.sh` at the top from another launcher, replace it with SampleBoot's.

SampleBoot 1.0.5 was tested on a real MPC Sample with 1.4.0.8 (many thanks to
fabiomorena): the stock firmware, Melodee 0.10.4 and Rhythmer OS 0.3.0 start
from the menu. Earlier, 1.4 support was tested in the
[Virtual MPC Sample](https://github.com/orrpunk-art/virtual-mpc-sample)
emulator: many thanks to its author, orrpunk-art. SampleBoot 1.0.4 and earlier
can't show the menu on a real MPC with 1.4.0.8, because its kernel has no
`/dev/fb0` ([#6](https://github.com/pxcm/SampleBoot/issues/6)): use 1.0.5 or
later. For Rhythmer OS, its release goes into `autorun/mods/` as usual and its
`Rhythmer` folder at the card root. If you try other systems on 1.4, please tell us
how it goes.

### Updating SampleBoot

Copy the new release's `autorun` folder and `autorun.sh` over the old ones. Your systems in
`mods/` stay. Copying replaces `sampleboot/sampleboot.conf` too: if you changed
it, keep a copy and put it back.

### Helper script (optional)

`tools/add_mod.py` (Python 3, nothing else needed) installs or updates
SampleBoot without touching your settings, and adds OSes straight from their
release zips, top-level folders included:

```sh
python3 tools/add_mod.py /Volumes/MPC ~/Downloads/Melodee-MPC-Sample-v0.3.0.zip
python3 tools/add_mod.py /Volumes/MPC some-os.zip --name "Some OS 1.0"
python3 tools/add_mod.py /Volumes/MPC              # install or update SampleBoot only
```

## Using it

B1, B2 and B3 are the three buttons above the screen. While SHIFT is held, the
top bar shows what each one does.

| Control | Action |
| --- | --- |
| Turn the **encoder** | Browse the systems |
| Push the **encoder** | Start the system on screen |
| No input for 10 s (20 s once you have browsed) | Start the system on screen |
| **SHIFT + B1** | Add the system on screen to the favourites, or remove it (a star marks them) |
| **SHIFT + B2** | Show only the favourites, or all the systems again |
| **SHIFT + B3** | Switch between the full-screen carousel and the list |
| Any **pad** | Open the keypad and type part of a name (see below) |
| **SHIFT + push the encoder** | Open the options (see below) |
| **POWER** | Ask whether to switch the MPC off: push the encoder or press POWER again to confirm, turn the encoder to go back |

**Keypad.** The 16 keys on screen sit as the pads do, with letters as on an old
phone: strike a pad again within a second for its next letter, `→` to type the
same key twice, `123` for digits, `DEL` and `CLR` to delete. The menu shows only
the systems whose name contains the letters (upper or lower case, and a space,
`-` and `_`, count as the same); turn the encoder to browse them and push it to
start one. B3 (*Done*) keeps the filter, B1 (*Cancel*) drops it.

**Options.** SHIFT + push the encoder. Three pages; B2 goes from one to the next,
B1 goes back to the menu, and the changes are written into `sampleboot.conf`.

- *Options*: view, sort order, countdowns, beeps, splash screen and its
  animation and time, how long a system gets to start, boot logs kept, and
  *SD card on a computer*. Turn the encoder to choose a setting, push to change
  it, turn, push again to keep it.
- *Themes*: turn the encoder and each theme shows on the screen at once; push to
  use it. Themes are `.conf` files in `autorun/sampleboot/themes/`. Colours of
  your own that match no theme are first saved there as `My colours.conf`.
- *Colours*: every colour and opacity of the theme. Push, then turn K1, K2 and K3
  for red, green and blue (an opacity turns with the encoder), over the screen
  that uses it; push again to keep it, B1 or B2 to leave it as it was.
  Wherever a knob is, turning it all the way right gives 255 and all the way
  left gives 0, so you never need to turn it back first.

**SD card on a computer.** In the options, *SD card on a computer* lends the card
to a computer over the USB cable, as a drive: audio and MIDI over USB carry on.
Add or change systems, themes or settings, then eject the drive on the computer:
SampleBoot takes the card back and reads it again. A push of the encoder takes it
back once ejected; SHIFT + push takes it back at once. Tested with a Mac, on
firmware 1.3.0.12.

SampleBoot appears a few seconds after power-on: the stock app starts first,
then SampleBoot takes over the screen, as Melodee and SampQOL do. Its splash
screen comes first; turn or push the encoder to skip it.

The countdown beeps come from the speaker, or only from the headphones or line
out when something is plugged in. Their volume follows the Main Volume knob.

## Names and images

- **Name:** the folder name, or the first line of a text file `sampleboot.txt`
  in the folder.
- **Image:** `sampleboot.png`, `sampleboot.jpg` or `sampleboot.bmp` in the
  folder, any size; 320×240 looks best. Keep the top and bottom 45 pixels free of
  important details: the menu bars cover them. `autorun/mods/_template/` holds
  an example that marks those areas. SampQOL's own splash screen is picked up
  by itself. Without an image, a title screen with the name is shown.
- **Stock entry:** the same files in `autorun/sampleboot/`.

### Systems that need to run from `autorun/`

A few systems work out where the card is from their own folder, and get it
wrong from `autorun/mods/`: their file browser stays inside `autorun/mods/`,
or they don't find their files. Put an empty file named `sampleboot.inplace`
in the system's folder (in `autorun/mods/<name>/` or in its `autorun` folder): SampleBoot then runs it from `autorun/` itself, as if
it were alone on the card. Nothing on the card is moved.
**MPCTRACKER 0.1.0** needs this file (0.1.1 no longer does). **MPC 600 S** runs without it, but then keeps its MPC600S data folder in its own folder: with the file, it uses the one at the top of the card. If you make a system for the MPC Sample, see
[the notes for OS authors](docs/OS-AUTHORS.md).

## Settings and colours

`autorun/sampleboot/sampleboot.conf`:

| Setting | Default | |
| --- | --- | --- |
| `TIMEOUT` | 10 | Seconds without input before the system on screen starts (0 = wait forever) |
| `TIMEOUT_BROWSE` | 20 | The same, once the encoder has been turned |
| `BEEP` | 100 | Level of the countdown beeps, 1–100, scaled by Main Volume (0 = no beeps) |
| `GRACE` | 60 | Seconds a system gets to start before the stock app starts instead |
| `BOOT_HISTORY` | 10 | Boots whose logs are kept in `boot-history.log`, each with its date; 0 = none |
| `ROOT_FILES` | `"mpcqol.conf"` | Settings files an OS keeps at the card root and reads from the folder above its own; SampleBoot shows them in the folder above the system's own too (`autorun/mods/<name>/` for a release copied as it is, else `autorun/mods/`) (SampQOL's 16 USB outputs need this). Only for SampQOL, or a system with an empty `sampleboot.rootfiles` file in its folder; not for systems with `sampleboot.inplace`, which find them by themselves |
| `SPLASH` | `"dark"` | Splash screen: `"dark"`, `"light"`, `"off"`, or a name of your own to show `splash-<name>.png` (320×240) from `autorun/sampleboot/` |
| `SPLASH_STYLE` | `bands` | How the splash appears: `bands`, under a glowing scan line (its colour is `SPLASH_BEAM`), or `lines`, line by line |
| `SPLASH_TIME` | 2 | Seconds the splash stays on screen; turning or pushing the encoder skips it |
| `VIEW` | `"carousel"` | How the menu starts: `"carousel"` or `"list"` |
| `SORT` | `"az"` | Order of the systems, `"az"` or `"za"`; the stock firmware stays first |
| `ROTATE` | `auto` | Screen rotation on firmware 1.4: `auto`, `0`, `90`, `180` or `270`. Not in the file: add the line only if the menu shows turned |

Most of these can be changed on the MPC too, in the options (SHIFT + push the
encoder). The last view and sort order chosen on the MPC, and the favourites, are
kept in `menu.state`, which wins over `VIEW` and `SORT`.

The rest of the file sets every colour on screen, and the opacity of the bars,
as `"#RRGGBB"`. `sampleboot.original.conf`, next to it, keeps the original values.
A theme in `autorun/sampleboot/themes/` holds the same colour lines; choosing it
in the options writes them into `sampleboot.conf`.
The MPC Sample's panel shows 65,536 colours (16-bit RGB565), so each colour is
rounded to the nearest of them.

### Theme editor

![The theme editor](docs/images/theme-editor.png)

`tools/theme-editor.html` is a single page that works offline, in any browser,
and sends nothing anywhere:

- previews every SampleBoot screen exactly as the MPC draws it (the carousel,
  the list, the SHIFT bar, the keypad, the options and the rest), over test
  images or an image of your own, and plays the splash screen;
- has a colour picker and a short explanation for every setting, and the
  ready-made themes;
- reads your current `sampleboot.conf` (paste it in) and writes the whole new file,
  ready to copy or download;
- saves your colours as a theme file for `autorun/sampleboot/themes/`.

## Known behaviour

- **Small clicks with the volume up.** The stock firmware itself clicks after
  the start-up animation and when the SD card screen closes, with or without
  SampleBoot. When SampleBoot's menu appears, opening the audio for the
  countdown beeps can click slightly. It is kept as small as possible but not
  fully avoidable. With `BEEP=0` SampleBoot leaves the audio alone and that
  click is gone, together with the beeps.
- **Melodee's on-device updater** (release zip on the card, B3 INSTALL) refuses
  to update while SampleBoot is installed, without changing anything. Replace
  Melodee's folder in `autorun/mods/` instead.

## Troubleshooting

- Read `autorun/sampleboot/last-boot.log` on the card: it describes the last boot.
  `boot-history.log`, next to it, has the boots before, oldest first.
- If the MPC hangs, hold POWER until it switches off, remove the card and
  rename its `autorun` folder to `autorun-off`. The MPC then starts as stock.
- Firmware 1.4: if the menu stopped appearing after you used MPC SXL, copy
  SampleBoot's `autorun.sh` to the top of the card again (see
  [MPC SXL](#mpc-sxl)).
- Firmware 1.4: if the MPC doesn't ask to run the card's script, check that
  Developer Mode is on and that `autorun.sh` is at the top of the card, next to
  the `autorun` folder.
- Firmware 1.4: if the screen stays black but you hear the countdown beeps,
  and `last-boot.log` says `cannot open /dev/fb0`, update to SampleBoot 1.0.5
  or later.
- If the screen says *The card could not be read again* after the card was on a
  computer, push the encoder to try again, or switch the MPC off and on. The
  line under it says why; please report it with `last-boot.log`.
- Folder names may contain spaces. If an OS does not start from such a folder,
  rename the folder without spaces and put the name in `sampleboot.txt`.
- To report a problem, open an [issue](../../issues) and attach
  `last-boot.log`.

## Build from source and technical notes

How SampleBoot works on the device, the files it uses and how to build it:
[docs/TECHNICAL.md](docs/TECHNICAL.md).

## Credits and licence

SampleBoot is by Alessandro "Paxi" D'Esposito ([pxcm](https://github.com/pxcm)),
under the [MIT licence](LICENSE).

- The control surface map, the display and audio details and the autorun
  signature come from the research published by
  [sample-base](https://github.com/keremimo/sample-base) (keremimo, the author
  of Melodee) and the mpc-sample-plugins project. Thank you.
- [Melodee](https://github.com/keremimo/melodee-sample),
  [SampQOL OS](https://github.com/snarebes/SampQOL-OS) and
  [MPC Simple](https://sourceforge.net/projects/mpcsimple/) belong to their authors.
  SampleBoot ships none of their files.
- [stb_image](https://github.com/nothings/stb) by Sean Barrett (public domain / MIT).
- DejaVu Sans font (DejaVu fonts licence).
- The "CustomOS" test images are made-up logos generated with Magnific.
- SampleBoot logo by Alessandro "Paxi" D'Esposito.

SampleBoot is an independent project, not affiliated with or endorsed by
inMusic Brands or Akai Professional. Akai Professional, MPC and MPC Sample are
trademarks of inMusic Brands, Inc., used here only to say which device
SampleBoot is made for.
