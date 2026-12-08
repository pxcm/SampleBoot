SampleBoot - mods folder
========================

Put each alternative OS here, one folder per OS. Make a folder with the name
you want in the menu, and copy into it what the OS release puts at the top of
the card: its "autorun" folder and, if it has one, its "autorun.sh". For
example:

    autorun/mods/SampQOL 0.5.0/autorun.sh
    autorun/mods/SampQOL 0.5.0/autorun/
    autorun/mods/Melodee 0.11.0/autorun.sh
    autorun/mods/Melodee 0.11.0/autorun/

The OS runs from its autorun folder, so it finds its own autorun.sh in the
folder above, as it would at the top of the card (SampQOL 0.5.0 checks it).
SampleBoot's own autorun.sh, at the top of the card, starts the menu on
firmware 1.4.

Copying only the OS's "autorun" folder here and renaming it also works, as
before SampleBoot 1.0.6, except for systems that check their own autorun.sh:

    autorun/mods/Melodee 0.2.0/      (Melodee's autorun folder, renamed)

Every folder that holds an OS becomes an entry at the next power-on: its
autorun.json names the script to start (autorun.sh, launcher.sh, ...), as the
MPC's firmware reads it.

Some OSes also come with a folder for the top level of the card (MPC Simple:
MPC-Simple, with its models). Copy that one to the top level, next to
autorun, as the OS's own instructions say.
If an OS can't find its files from autorun/mods/ (for example its file
browser stays inside autorun/mods), put an empty file named
"sampleboot.inplace" in its folder (or in its autorun folder): SampleBoot then runs it from autorun/
itself, as if it were alone on the card. MPCTRACKER 0.1.0 and MPC 600 S need this
(MPCTRACKER 0.1.1 no longer does).

SampQOL keeps its settings (mpcqol.conf, for its 16 USB outputs) at the top
of the card and reads them from the folder above its own: SampleBoot shows
that file there for SampQOL only. Another OS that needs the same can have an
empty file named "sampleboot.rootfiles" in its folder.

Folders starting with "." or "_" are skipped, so renaming one to
"_Melodee 0.2.0" hides it without deleting it.

Name in the menu: the folder name, or the first line of a text file
"sampleboot.txt" in the OS's autorun folder or in the folder itself.

Image (optional), searched in this order inside the OS's autorun folder (and
then in the folder itself for sampleboot.png/.jpg/.bmp/.raw):
  1. sampleboot.png / sampleboot.jpg / sampleboot.bmp
     (any size, fitted to the screen;
     320x240 looks best: keep the top and bottom 46 pixels free of
     important details, the menu bars cover them)
  2. sampleboot.raw, or any .raw file of exactly 307200 bytes (320x240, 32-bit
     BGRX, the display's own format, e.g. SampQOL's qol-splash.raw)
  3. otherwise a title screen with the name is generated

The "_template" folder holds an example sampleboot.txt and sampleboot.png: copy
them into an OS folder and edit them.

The stock Akai entry works the same way, with the files in autorun/sampleboot/:
sampleboot.txt for the name, sampleboot.png (or .jpg/.bmp/.raw) for the image.
