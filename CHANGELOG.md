# Changelog

## 1.1.0 (in progress)

**Changed**
- The lines under the top bar and over the bottom bar are 1 px and dark grey
  (`#212123`). (1.1.0-dev4)
- The browse arrows are thinner (1.2 px), centred in the bottom bar and
  shown in the list view too, as far from the sides as from the bottom
  (13 px). (1.1.0-dev5, dev6)
- The system's name in the full-screen bottom bar is a little smaller (15 px
  instead of 17). (1.1.0-dev8)

**Added**
- **List view.** SHIFT + the right button above the screen switches between
  the full-screen carousel and a list of the systems. (1.1.0-dev1)
- The list fills exactly the space between the two bars (6 rows), so only the
  middle changes when the view changes; its bottom bar shows the position and
  the controls. (1.1.0-dev4)
- **Sort order.** The systems are sorted A-Z or Z-A, in the options; the
  stock firmware stays first. (1.1.0-dev1; on K2 from dev9 to dev24, then
  only in the options)
- **Favourites.** SHIFT + the left button above the screen adds the system
  shown to the favourites or removes it; a star marks them. The left key
  shows a star: white, yellow when the system is a favourite (dev10). SHIFT + the middle
  button shows only the stock firmware and the favourites, or everything.
  Kept in `menu.state`. (1.1.0-dev9)
- **Filter by name.** Striking a pad opens a keypad laid out as the pads,
  as on an old phone (tap a key again within a second for its next letter;
  `123` for digits). The menu shows only the systems whose name contains the
  letters, upper or lower case, with a space, `-` and `_` taken as the same.
  The left button above the screen cancels the filter, the right one keeps it
  and shows it in the top bar; the wheel browses and starts the systems found
  while typing. Not kept between starts. Colours: the `KEYPAD_*` keys in
  `sampleboot.conf`. (1.1.0-dev11)
- **Options on the MPC.** SHIFT + pushing the wheel opens them: view, sort
  order, countdown, countdown after browsing, beeps (a beep plays at the new
  level), splash screen and its time, how long to wait for a system, boot
  logs kept. The wheel picks a setting, a push lets the wheel change it,
  another push keeps it; the left button above the screen (or SHIFT + push)
  goes back to the menu and saves into `sampleboot.conf`, changing only the
  values, comments kept. No countdown while they are open. (1.1.0-dev12;
  "Options" in the same type as the SHIFT keys since dev13)
- **Themes.** In the options, the middle button above the screen switches to
  the themes (the dashes under the page name show which page is open). The
  wheel tries each theme on the menu at once, a push writes its colours into
  `sampleboot.conf`; leaving without a push keeps the colours as they were.
  Themes are `.conf` files in `sampleboot/themes/`; six come with SampleBoot
  (the theme editor's presets, completed for the list, the SHIFT keys and the
  keypad). Colours of one's own that match no theme are first saved there as
  `My colours.conf`, so choosing a theme never loses them. (1.1.0-dev14)
- **Colours on the MPC.** A third page of the options lists every colour and
  opacity of the theme, each with a swatch. A push changes the one chosen:
  K1, K2 and K3 turn its red, green and blue (an opacity turns with the
  wheel), shown on the screen that uses it, with a strip of the values while
  a knob turns. Another push keeps it and writes it into `sampleboot.conf`;
  the middle or left button above the screen leaves it as it was.
  (1.1.0-dev15)
- **SD card on a computer.** In the options, "SD card on a computer" lends
  the card to a computer over the USB cable, as a drive, beside what the
  cable already carries (audio, MIDI, networking): systems, themes and
  settings can be added or changed without taking the card out. It comes
  back when the computer ejects it (a push takes it back once ejected,
  SHIFT + push at once), and the menu reads the card again. While the menu
  runs, nothing keeps a file open on the card: the log is opened for each
  line, and kept in RAM while the card is lent. (1.1.0-dev18)
- Colours: K1, K2 and K3 reach 0 and 255 from wherever the knob is (all the
  way left, all the way right). Before, a knob in the middle moved the value
  only part of the way. (1.1.0-dev28)
- Firmware 1.4: when the stock app asks again to run the card's script (after
  the stock firmware was chosen, or after another system went back to it),
  Yes brings SampleBoot's menu back. Before, nothing happened. (1.1.0-dev27)
- SD card on a computer: when the card comes back, a message says if
  SampleBoot's folder or program is gone from it (the MPC would start as
  stock next time) or if another version of SampleBoot was copied there (it
  starts at the next power-on). The menu runs from RAM either way. Messages
  are a little wider. (1.1.0-dev26)
- **Theme editor** brought up to date: it draws the screens as 1.1.0 does
  (bars, arrows, type), and adds the list view, the SHIFT bar, the keypad,
  the options and the new splash; the new colours (list, SHIFT bar,
  favourite star, keypad, scan line) and VIEW, SORT and SPLASH_STYLE; the
  ready-made themes are the files in `themes/`; and "Download as a theme"
  saves the colours as a file for `autorun/sampleboot/themes/`.
- With `sampleboot.inplace`, the last lines of the boot log reach the card
  again (the system's folder bound over `autorun/` hid
  `autorun/sampleboot/`, and with it the log). (1.1.0-dev25)
- SD card on a computer: taking the card back waits up to 15 s for its
  partition, which the system reads again once the computer lets the card go
  (it is gone for a moment, and mounting failed with "No such file or
  directory"). "Taking the card back…" shows meanwhile. (1.1.0-dev24)
- If the card isn't there when the menu closes, the start script keeps its
  log in RAM instead of ending (an `exec` to a file that can't be opened
  ended it, so the MPC stayed on "Switching off…"). (1.1.0-dev23)
- SD card on a computer: the mount point is made again if the system took
  it away when the card was unmounted. If the card still can't be mounted,
  the screen shows why and a push tries again. Before lending, the log
  notes the system's disk service, for later. (1.1.0-dev22)
- SD card on a computer: the card is mounted again with all its options
  (the firmware's `nosymfollow` was passed to exFAT, which refused it, so
  the card stayed unmounted and the next system hung). If mounting fails,
  the system's `mount` command tries too; if the card still isn't back, the
  screen says so and only POWER works. (1.1.0-dev21)
- SD card on a computer: taking the card back no longer reads its
  partitions again, which left the MPC stuck on "Switching off…" later.
  The card's mounts go into the log, and the log is written to the card at
  once around lending it, so it survives a forced switch-off. (1.1.0-dev20)
- **New splash animation.** The logo appears in bands under a glowing scan
  line that fades out at the bottom, as on sampleboot.com. `SPLASH_STYLE`
  (`bands`, or `lines` for the 1.0 animation) and the scan line's colour
  `SPLASH_BEAM` (a theme colour) are in the options too. (1.1.0-dev19)
- "No favourites yet" now names the button: SHIFT + B1. (1.1.0-dev18)
- Favourites only shows only the favourites: the stock firmware too only if
  it is one. With no favourites, SHIFT + middle shows "No favourites yet"
  and keeps all the systems; removing the last favourite while only
  favourites are shown goes back to all of them. (1.1.0-dev17)
- Colours: the favourite star's preview always shows a star on a row not
  chosen (with no favourites, one is marked for the preview only), and K2
  no longer brings up the sort strip over the bottom bar's preview.
  (1.1.0-dev16)
- The dashes of the pages not shown are the labels' colour, faint, so they
  show on any theme. (1.1.0-dev15)
- While SHIFT is held, the top bar shows what the buttons above the screen do,
  as three keys (1.1.0-dev2, from a mockup by the author).
- `VIEW` and `SORT` in `sampleboot.conf`; the last choice made on the MPC is
  kept in `autorun/sampleboot/menu.state`. New theme keys `LIST_*` and
  `SHIFT_BAR_*`: `SHIFT_BAR_KEY` is the colour of the keys, with their light
  and shadow drawn over it; a `shift-keys.png` (320 px wide, transparent) in
  `autorun/sampleboot/` replaces that light and shadow. (1.1.0-dev1 to dev3)

## 1.0.7

**Added**
- `autorun/sampleboot/detected-firmware.txt`: the stock firmware this MPC
  runs, written at every boot as `<sha256> <version>` (`unknown` for a
  firmware SampleBoot doesn't know yet), for tools that read the card from a
  computer. `firmware.txt` is the list of known firmwares shipped with
  SampleBoot, not this MPC's.
- `sampleboot.rootfiles`: an empty file in a system's folder asks for the
  `ROOT_FILES` binds, for a system other than SampQOL that needs them.

**Fixed**
- Nothing a system starts keeps a file on the card open any more, so a
  system can unmount the card (USB drive mode, for example)
  ([#13](https://github.com/pxcm/SampleBoot/issues/13)). The start script's
  output goes to RAM and is added to `last-boot.log` once the script returns;
  SampleBoot adds each log line and closes the file; the system gets its
  input from `/dev/null`.
- The `ROOT_FILES` binds (SampQOL's `mpcqol.conf`) are made only for SampQOL,
  recognised by an `mpcqol*.so` in its folder, or for a system with a
  `sampleboot.rootfiles` file. Other systems see the card as it is on disk,
  with no mount inside it, and no copy of `mpcqol.conf` is left in their
  folder above ([#14](https://github.com/pxcm/SampleBoot/issues/14)).

**Changed**
- `last-boot.log` gives the exit code of the system's start script.
- `LICENSE` and `LICENSE-DejaVu.txt` are also in `autorun/sampleboot/`, so
  they stay with the card files when an installer copies only those (MPC SXL's
  installer does).
- Compatibility list: MPC SXL alpha.0.1.0 starts from SampleBoot (tested on
  1.3.0.12), with a section on setting it up.

## 1.0.6

**Added**
- **Release folders as they are.** Copy what an OS release puts at the top of
  the card (its `autorun` folder and its `autorun.sh`) into
  `autorun/mods/<name>/`. SampleBoot finds the system in
  `mods/<name>/autorun/` and starts it from there, so the folder above its
  own holds its own top-level files. Needed for SampQOL OS 0.5.0, whose
  `autorun/autorun.sh` checks and runs the `autorun.sh` in the folder above
  ([SampQOL #122](https://github.com/snarebes/SampQOL-OS/issues/122)). Idea
  by tomm223.
- Name and image of such a system are looked for in its `autorun` folder,
  then in `mods/<name>/`. `sampleboot.inplace` works in either place.

**Changed**
- `ROOT_FILES` (SampQOL's `mpcqol.conf`) are shown in the folder above the
  system's own: `mods/<name>/` for a release copied as it is, `mods/` as before
  otherwise.
- `add_mod.py` copies a release with a top-level `autorun.sh` as it is.
- Compatibility list: newly tested on 1.3.0.12: SampQOL OS 0.5.0, Melodee
  0.11.0, MPC Simple 1.0 Beta 14, MPCTRACKER 0.1.1, MPC 600 S v2.0N, Am MOD
  r32c, DFOS V.0.2.0. MPCTRACKER 0.1.1 no longer needs `sampleboot.inplace`.

An OS's `autorun` folder alone, copied into `mods/` and renamed, works as
before.

## 1.0.5

**Fixed**
- **Menu visible on a real MPC with firmware 1.4.0.8** ([#6](https://github.com/pxcm/SampleBoot/issues/6)).
  The 1.4.0.8 kernel has no `/dev/fb0`: the screen stayed black while the
  encoder and the beeps worked. `sampleboot-ui` now falls back to DRM/KMS
  (`/dev/dri/card*`, dumb buffers and page flips, as the stock app). The log
  names the DRM driver, connector and mode. Nothing changes on 1.3.0.12,
  which still uses `/dev/fb0`.
- **Smoother splash on the SPI panel of firmware 1.4.0.8**
  ([#8](https://github.com/pxcm/SampleBoot/issues/8)). The splash was drawn
  in a few coarse steps there (17 frames in 2 s): every frame sent the whole
  screen over SPI. During the splash only the band drawn since the last
  frame is now sent (`DIRTYFB` with a clip), where the display driver takes
  it; otherwise whole frames as before. The log now gives the time per page
  flip and per partial update.

**Added**
- `ROTATE` setting (default `auto`) and the `--dri` and `--rotate` options of
  `sampleboot-ui`, for the DRM/KMS display.

**Tested** on a real MPC Sample with 1.4.0.8 by fabiomorena, who also wrote
these changes: DRM driver `st7796s` (SPI connector), mode 320×240, no
rotation needed. The menu is visible, and the stock firmware, Melodee 0.10.4
and Rhythmer OS 0.3.0 start from it. SampQOL still doesn't run on 1.4 (no
app after 60 s, SampleBoot starts the stock app). Splash: 46 frames instead
of 17; a whole frame takes 52 ms over SPI, a partial update of 7 rows 1.9 ms
on average.

**Known limit:** on 1.4.0.8 the screen is black for a moment between
"Starting …" and the system you chose.

## 1.0.4

**Added**
- **Stock firmware 1.4.0.8.** One card now works on 1.3.0.12 and on 1.4.0.8.
  Firmware 1.4 starts only an `autorun.sh` at the top of the card, with
  Developer Mode on, and asks first: the release now has that file, which
  starts SampleBoot. Firmware 1.3.0.12 ignores it. See "Firmware 1.4" in the
  README. Tested in the Virtual MPC Sample emulator by orrpunk-art, not yet
  on a real MPC.
- 1.4.0.8 in the firmware list, so the log and the menu show its version.
- Systems are started with `SAMPLE_BASE_ASKED=1`: on 1.4, systems built on
  sample-base (Melodee 0.8 and later) otherwise start only once per power-on.

**Changed**
- The compatibility list shows which versions work on each firmware.
- `add_mod.py` installs the top-level `autorun.sh` too (moving another
  launcher's one aside), and adds OSes whose release has only an `autorun`
  folder with an `autorun.sh`, as releases made for firmware 1.4 can.

## 1.0.3

**Fixed**
- Systems with `sampleboot.inplace` no longer get the `ROOT_FILES` binds
  (`mpcqol.conf` shown in `autorun/mods/`). They run from `autorun/`, so they
  find the card-root files by themselves. Am MOD (r30d-beta3) refused to
  start while that bind was there: it now starts with the default settings,
  and SampQOL keeps its 16 USB outputs. Nothing changes for systems without
  `sampleboot.inplace`.

## 1.0.2

**Added**
- An empty file named `sampleboot.inplace` in a system's folder makes
  SampleBoot run it from `autorun/` itself, as if it were alone on the card
  (its folder is bound over `autorun/` until power-off). For systems that
  work out the card as "the folder above their own". MPCTRACKER 0.1.0 needs
  it: without it, its file browser stays inside `autorun/mods/` and it looks
  for its songs and samples there.
- [Notes for OS authors](docs/OS-AUTHORS.md): how to make a system that runs
  from SampleBoot as it does on its own.
- `boot-history.log` in `autorun/sampleboot/` keeps the logs of the last 10
  boots, each one headed by its date, to compare tests. `BOOT_HISTORY` sets
  how many (0 = none).

**Fixed**
- The last line of `last-boot.log` (the system that took over, or the stock
  app starting) could be missing when the card was read from a computer
  through SD card access without a restart: it is now written to the card at
  once.

## 1.0.1

**Fixed**
- SampQOL OS 0.3.0's 16 USB audio outputs did not appear when SampQOL was
  started from SampleBoot. SampQOL keeps its settings in `mpcqol.conf` at the
  card root, but its start script reads them from the folder above its own,
  which under SampleBoot is `autorun/mods/`. SampleBoot now shows the card
  root's `mpcqol.conf` in `autorun/mods/` too (a bind mount of that one file,
  until power-off), so SampQOL reads and writes its real settings. The first
  time, a copy of the file is left in `autorun/mods/`.

**Added**
- `ROOT_FILES` setting: the settings files to show in `autorun/mods/` this
  way. Default `"mpcqol.conf"`.

**Tested** with Melodee 0.3.0 and MPC Simple 1.0 Beta 3 too.

## 1.0.0 – first public release

Tested on the MPC Sample with firmware 1.3.0 (1.3.0.12), with Melodee 0.1.0,
0.2.0 and 0.2.2, SampQOL OS 0.1.4.7 to 0.3.0 and MPC Simple 1.0 Beta 1 and
Beta 2, all on the same card.

**Boot menu**
- Full-screen carousel of the stock Akai firmware and every OS in
  `autorun/mods/`: turn the encoder to browse, push it to start.
- Each system shows its own image, or a title screen with its name.
- The stock entry shows the firmware version when the stock app is a known
  one (`firmware.txt`).
- Countdown: 10 seconds, 20 once you have turned the encoder; the system on
  screen starts by itself. The last choice comes first next time.
- Countdown beeps in the last 5 seconds, louder towards 0, following the Main
  Volume knob; from the speaker, or only from headphones / line out when
  something is plugged in.
- POWER in the menu asks whether to switch the MPC off.
- Splash screen at power-on, drawn line by line: `SPLASH` dark (default),
  light, off, or `splash-<name>.png` of your own; `SPLASH_TIME` seconds; the
  encoder skips it.
- The pad, bank, button and meter lights left on by the previous app (the
  stock app or an OS with a project open) are switched off.

**Systems**
- Add an OS by copying its `autorun` folder into `autorun/mods/<name>`; no
  tools needed, and no change to the signed launcher. Each OS starts with the
  script its `autorun.json` names, as the firmware does (`autorun.sh`,
  MPC Simple's `launcher.sh`, …).
- Several versions of the same OS side by side. A folder starting with `_` is
  hidden.
- Optional `sampleboot.png`/`.jpg`/`.bmp`/`.raw` image and `sampleboot.txt` name per
  system, also for the stock entry; SampQOL's splash is picked up by itself.
- `mods/_template` with an example image that marks the areas the menu covers.

**Safety**
- Nothing on the MPC is changed; without the card the MPC starts as stock.
- If an OS has not started within 60 seconds, the stock app starts instead.
  An OS counts as started when a process holds the control surface, whatever
  it is called.
- Audio: the codec volume is lowered while the stock app stops, the speaker is
  held off while the codec powers up, and every audio setting is put back
  before the next app starts.
- `autorun/sampleboot/last-boot.log` describes the last boot.

**Customisation**
- Every colour and the bar opacities in `sampleboot.conf`;
  `sampleboot.original.conf` keeps the original values.
- `tools/theme-editor.html`: an offline page that previews every screen
  exactly as the device draws it (RGB565 colours included), with colour
  pickers, ready-made themes, import of your `sampleboot.conf` and the whole new
  file to copy.
- `tools/add_mod.py`: optional helper that installs or updates SampleBoot and
  adds OSes straight from their release zips, including folders they put at
  the top level of the card (MPC Simple's `MPC-Simple`).
