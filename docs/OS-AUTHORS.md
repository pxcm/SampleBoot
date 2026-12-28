# Notes for OS authors

How to make a system for the MPC Sample that runs from SampleBoot exactly as
it runs on its own. These are suggestions, not rules: they come from the
issues found while testing SampQOL OS, Melodee, MPC Simple, MPCTRACKER and MPC 600 S
with SampleBoot. Questions and ideas are welcome in the
[issues](https://github.com/pxcm/SampleBoot/issues).

## How SampleBoot runs your system

Since SampleBoot 1.0.6, what your release puts at the top of the card goes,
unchanged, into `<card>/autorun/mods/<any name>/`: your `autorun` folder and,
if you ship one, your top-level `autorun.sh`. At power-on SampleBoot runs the
start script named in your `autorun.json` (`scripts[].path`), as the MPC's
firmware would, from `mods/<name>/autorun/`. So:

- your script's folder is `<card>/autorun/mods/<name>/autorun/`, not
  `<card>/autorun/`;
- "the folder above your own" is `<card>/autorun/mods/<name>/`, which holds
  your own top-level `autorun.sh`, but not the rest of the card root.

Users can still copy only your `autorun` folder into `mods/<name>/`, as before
1.0.6: then your script's folder is `mods/<name>/` and the folder above is
`mods/`.

## 1. Find your own folder from the script

Work out your folder from the path of your script, never from a fixed path:

```sh
D=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
```

## 2. Find the card root from the mounts, not from "the folder above"

The card root is the mount point that holds your folder. Read it from
`/proc/mounts` (the longest mount point that is a prefix of your folder);
`/proc/mounts` writes a space as `\040`, and card names can contain spaces:

```sh
CARD=$(D="$D/" awk '{ m = $2; gsub(/\\040/, " ", m) }
    m != "/" && index(ENVIRON["D"], m "/") == 1 && length(m) > n { n = length(m); c = m }
    END { print c }' /proc/mounts)
```

The folder reaches awk through `ENVIRON`, not `-v`: `-v` reads backslashes
in the value as escapes, so a path with a backslash would change on the way.
Thanks to jeffwebb-to (MPCTRACKER) for this.

This works from `autorun/`, from `autorun/mods/<name>/` and from any other
place. `CARD=$(dirname "$D")` or `${D%/*}` only work when your folder is
`<card>/autorun`.

If you can't change this, ship an empty file named **`sampleboot.inplace`**
in your `autorun` folder: SampleBoot then binds your folder over
`<card>/autorun/` before starting it, so "the folder above" is the card root
again. Since SampleBoot 1.0.3 such a system gets no other mounts from
SampleBoot (no `ROOT_FILES` binds). Don't use it if you read `/proc/mounts`: the bind adds
`<card>/autorun` as a mount point.

## 3. Keep your files in known places

- Settings and data that belong to the system: inside your own folder, found
  from `$D`, or in a top-level folder named after your system
  (`<card>/MySystem/`), found from `$CARD`.
- Files at the card root found from "the folder above" (as SampQOL's
  `mpcqol.conf`) are the ones that break. SampleBoot works around
  `mpcqol.conf` itself (`ROOT_FILES`, for SampQOL only). Another system that
  needs it can ship an empty `sampleboot.rootfiles` file in its folder, but
  finding your files as above is better: every bind is a mount inside the
  card.

**A good example: Melodee 0.6.8.** Everything the program needs is inside its
`autorun` folder (`autorun/melodee/`), found from the script's own folder, so
it runs from `autorun/mods/<name>/` with nothing to change. Everything the
user makes or adds (projects, samples, plug-ins) goes in a single top-level
folder named after the system, `<card>/Melodee/`.

## 4. Leave the MPC as you found it

- When your app exits, however it exits, start the stock app again:
  `trap 'systemctl start ac50' EXIT`.
- If you change the USB gadget (audio channels, mass storage, webcam), put it
  back when you exit.
- Don't write to the internal storage unless the user asked for it.
- If you unmount the card (USB drive mode, for example): since SampleBoot
  1.0.7 nothing SampleBoot starts keeps a file on the card open, and a system
  gets no mounts inside the card unless it asks for them
  (`sampleboot.inplace`, `sampleboot.rootfiles`). With those, unmount the
  binds first.
- The stock firmware the MPC runs is in
  `<card>/autorun/sampleboot/detected-firmware.txt` (`<sha256> <version>`).

## 5. Offer a way back to the menu: a restart

Give users a way to get back to SampleBoot's menu from your system without
switching the MPC off and on. Today that means a real restart of the MPC
(`systemctl reboot`), as Am MOD does; not a return to the stock app:

- On firmware 1.3, the MPC starts the card's `autorun` folder again, and the
  menu appears.
- On firmware 1.4, the stock app asks again to run the card's script: the
  user chooses Yes, and the menu appears.

Returning to the stock app alone brings the menu back only on firmware 1.4
(SampleBoot 1.1.0 or later): the stock app asks again to run the card's
script, and Yes starts SampleBoot. On 1.3, SampleBoot starts once per
power-on, so a restart is the way back.

How to offer it:

- **A menu item**, as Am MOD does with its *Bootloader* option: one choice in
  your own menu that restarts the MPC.
- **Or POWER**: when the user presses it, show a short choice, for example
  *Switch off* and *Restart*, with the encoder or B1–B3 to pick.
- **Or a key combination** that is hard to press by mistake, for example
  SHIFT + B1 + B3, or SHIFT held while pressing POWER.
- **Save first, or ask.** Before restarting, save the user's work or ask
  whether to save it, as you would before switching off. Stop your app and put
  back what you changed (see 4) before calling `systemctl reboot`.
- **Say what happens.** A line such as *Restart: back to the boot menu* tells
  the user what the choice does. On firmware 1.4 you can add that the MPC
  will ask to run the card's script again.

You can tell that SampleBoot started your system from the environment:
SampleBoot sets `SAMPLE_BASE_ASKED=1` for every system it starts (MPC 600 S
uses it to skip its wait for the stock app). Without it, your system was
started by the MPC itself, and a restart brings it back rather than a menu.

A return to the menu without a restart, started by your system with a command
SampleBoot gives it, is planned for a later version
([#4](https://github.com/pxcm/SampleBoot/issues/4)).

## 6. Optional: look good in the menu

Put these in your `autorun` folder; the firmware ignores them:

- `sampleboot.png` (or `.jpg`, `.bmp`): 320×240, shown full screen. Keep the
  top and bottom 46 pixels free of important details: the menu bars cover
  them. `autorun/mods/_template/` in SampleBoot's release has a guide image.
- `sampleboot.txt`: the name in the menu, on the first line (for example
  `MySystem 1.2.0`). Without it, the folder name is shown.

## 7. Firmware 1.4

On firmware 1.4 the MPC starts only an `autorun.sh` at the top of the card
(with Developer Mode on). SampleBoot ships that file for the card, so under
SampleBoot your top-level `autorun.sh` is not what the MPC starts: it sits in
`autorun/mods/<name>/`, and SampleBoot starts your `autorun` folder's script.
If that script checks or runs `../autorun.sh` (SampQOL 0.5.0 does), it finds
yours there. Simplest is still to keep everything your system needs in the
`autorun` folder, and have the top-level file only start
`autorun/autorun.sh`, as SampleBoot, sample-base and Melodee do.

SampleBoot starts your script with `SAMPLE_BASE_ASKED=1`, as sample-base's own
top-level `autorun.sh` does: if your system starts only once per power-on,
that variable tells it the start was asked for.

## 8. Test it and tell us

1. Copy your release's `autorun` folder (and your top-level `autorun.sh`, if
   you ship one) to `<card>/autorun/mods/MySystem/` on a card with SampleBoot.
2. Start it from the menu. `autorun/sampleboot/last-boot.log` shows the start
   script SampleBoot found and when your app took over the surface.
3. Check that settings, projects, the file browser and the USB features work
   as they do without SampleBoot.

Then open an [issue](https://github.com/pxcm/SampleBoot/issues) or write on
r/mpcsample with the name and version: it goes on the list of systems that
work with SampleBoot.
