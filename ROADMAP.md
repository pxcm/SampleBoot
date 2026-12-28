# Roadmap

What's planned for SampleBoot. The idea: do more with SampleBoot and make it
nicer to use, without weighing it down. Plans can change: ideas and feedback
are welcome in the [issues](https://github.com/pxcm/SampleBoot/issues).

## 1.1.0 (released)

Released in December 2026, tested on the MPC with firmware 1.3.0.12 and 1.4.0.8.

### Finding your system

- **List view.** SHIFT + B3 switches the menu between the full-screen
  carousel and a list, which shows several systems at once. SampleBoot
  remembers your choice.
- **Sort order.** A–Z or Z–A, in the options. The stock firmware always stays
  first.
- **Filter by name.** Strike a pad and type a few letters with the pads, like
  the keypad of an old phone: the menu shows only the systems whose name
  contains them (for example `sam` for every SampQOL version).
- **Favourites.** SHIFT + B1 adds the system on screen to your favourites (a
  star marks them), SHIFT + B2 shows only them.

### Settings and the card from the MPC

- **Options on the MPC.** SHIFT + push the encoder: SampleBoot's settings
  (countdown, beeps, splash, view, sort order…), saved to `sampleboot.conf`.
- **Themes and colours on the MPC.** Choose a theme and see it on the screen
  at once, or change any colour with K1, K2 and K3. Themes are files in
  `autorun/sampleboot/themes/`; the theme editor makes new ones.
- **SD card over USB.** Lend the card to a computer over the USB cable, to add,
  change or remove systems and files without taking it out. The menu reads the
  card again when you're done.

### Look

- **New splash animation.** The logo appears in bands with a glowing scan
  line, as on [sampleboot.com](https://sampleboot.com). New settings:
  `SPLASH_STYLE` (`bands` or `lines`, the 1.0 animation) and `SPLASH_BEAM`
  (the colour of the scan line).

## Next

- Clearer log when the menu can't start. Today `last-boot.log` says
  "sampleboot-ui missing" both when the file isn't on the card and when it is
  there but can't be copied to memory: the log will say which, with the file's
  size, so a broken or incomplete copy is easy to spot.
  ([#18](https://github.com/pxcm/SampleBoot/issues/18))

## Being evaluated

- **Back to the menu without switching off.** From a running system, go back
  to SampleBoot's menu with an option the system offers (a menu item, as Am
  MOD's *Bootloader* restart, a key combination, or POWER). Only the system knows how to stop
  itself cleanly and save the user's work, so the system starts the return;
  SampleBoot would give it a way to call the menu back. Taking the card out
  and putting it back is not an option. On firmware 1.4 there is already a
  way back: when the stock app starts again, answering Yes to its question
  brings the menu back.
  ([#4](https://github.com/pxcm/SampleBoot/issues/4))
- **Hide systems.** Take a system out of the menu without renaming its folder.
  Planned for 1.1.0, left out for now: with favourites and the filter by name,
  it may not be needed.
- **Browser interface over USB.** A page on the computer, reached over the
  USB cable at a fixed address, to manage SampleBoot: install a system from
  its zip, rename or hide entries, edit the theme on the real screen.
  Feasibility and need still to be checked.

## Proposed to OS authors

- **One folder for the mods' own files: `MPC-Mods/`.** At the card root,
  next to the stock `MPC-Sample/`, each system would keep its files in its own
  subfolder (`MPC-Mods/SampQOL/`, `MPC-Mods/MPC-Simple/`,
  `MPC-Mods/Tracker/`…) instead of creating folders anywhere on the card. The
  card root stays clean, and everyone knows where each system keeps its
  things. It only works if the authors agree on it: once they do, it goes
  into the [notes for OS authors](docs/OS-AUTHORS.md).

## Done

- **1.0.6:** release folders as they are (`mods/<name>/autorun.sh` and
  `mods/<name>/autorun/`), brought forward from 1.1.0 for SampQOL OS 0.5.0.
  Idea by tomm223.
- **1.0.5:** the menu shows on a real MPC with firmware 1.4.0.8 (DRM/KMS
  display), and the splash is smooth there. Thanks to fabiomorena.
- **1.0.4:** stock firmware 1.4.0.8 next to 1.3.0.12, on the same card (with
  Developer Mode on, from an `autorun.sh` at the top of the card).
- **Compatibility list** in the README and on the website: systems tested by
  the author and systems users report working.
- **1.0.1:** SampQOL OS 0.3.0's 16 USB outputs work when it is started from
  SampleBoot.
- **1.0.0:** first public release. See the [changelog](CHANGELOG.md).
