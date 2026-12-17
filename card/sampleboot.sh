#!/bin/sh
# SampleBoot - start-up script.
# Started once per power-on by autorun/autorun.sh (copied to /run) as its own
# systemd unit. $1 is the "autorun" folder on the SD card.
#
# 1. stops the stock app and runs sampleboot-ui, which shows the carousel and
#    prints the chosen entry ("stock", a folder name in mods/, or
#    "__poweroff" when the user switched the MPC off from the menu);
# 2. runs that folder's start script (the one its autorun.json names, as the
#    firmware would: autorun.sh, launcher.sh, ...), or starts the stock app.
#    An OS folder with a sampleboot.inplace file runs from autorun/ itself;
#    for SampQOL, settings files that it keeps at the card root (ROOT_FILES)
#    are shown in the folder above its own too, where it looks for them;
# 3. if no app is running GRACE seconds later, starts the stock app.

DIR=${1:?}
cd / || exit 1      # no working directory on the card: it can be lent to a computer
B="$DIR/sampleboot"
MODS="$DIR/mods"
RUN=/run/sampleboot
TIMEOUT=10          # seconds without input before the shown entry starts (0 = never)
TIMEOUT_BROWSE=20   # the same, once the encoder has been turned
BEEP=100            # countdown beeps in the last 5 seconds: level 1-100 (scaled by Main Volume), 0 = off
GRACE=60            # seconds a mod gets to start before falling back to stock
ROOT_FILES="mpcqol.conf"   # files OSes keep at the card root and read from "the folder above their own"
SPLASH=dark         # splash screen: dark, light, off, or <name> for splash-<name>.png
SPLASH_STYLE=bands  # splash animation: bands (with a scan line) or lines (read by sampleboot-ui)
SPLASH_TIME=2       # seconds it stays on screen
BOOT_HISTORY=10     # boots kept in boot-history.log (0 = none)
ROTATE=auto         # screen rotation on DRM/KMS (firmware 1.4): auto, 0, 90, 180, 270
# (the colours in sampleboot.conf are read by sampleboot-ui itself)
WATCH_PROCS="MPC Sample|sample-base|mpcsimple"   # processes that mean "an app is running"
[ -f "$B/sampleboot.conf" ] && . "$B/sampleboot.conf"

# The previous boot's log goes to boot-history.log, which keeps the last
# BOOT_HISTORY boots, oldest first, each one starting with a "=====" line.
# (Rolled now, not at the end of a boot: a boot ends when the MPC is switched
# off, so its last lines are only certain once the next boot starts.)
if [ "$BOOT_HISTORY" -gt 0 ] 2>/dev/null && [ -s "$B/last-boot.log" ]; then
    { cat "$B/boot-history.log" 2>/dev/null; cat "$B/last-boot.log"; echo; } |
        awk -v n="$BOOT_HISTORY" '/^===== / { b++ } { line[NR] = $0; blk[NR] = b }
            END { for (i = 1; i <= NR; i++) if (blk[i] > b - n) print line[i] }' > "$B/boot-history.tmp" &&
        mv -f "$B/boot-history.tmp" "$B/boot-history.log"
fi
# The log of this boot, readable from a computer. It is opened in append mode,
# so log() can also add lines with a file of its own; and before an OS starts,
# this shell's output moves to RAM: nothing it starts keeps a file on the card
# open, so the OS can unmount the card (USB drive mode, for example).
LOG="$B/last-boot.log"
: > "$LOG"
exec >> "$LOG" 2>&1
echo "===== $(date -u '+%Y-%m-%d %H:%M:%S') UTC ====="

log() { echo "$(cut -d' ' -f1 /proc/uptime) $*" >> "$LOG"; }
# The last line of a boot is written to the card at once: the card may be
# read from a computer (SD card access) without a restart.
done_log() { log "$@"; sync; }

stock() {
    [ -x "$RUN/sampleboot-ui" ] && "$RUN/sampleboot-ui" --volume-restore >> "$LOG" 2>&1
    done_log "starting the stock Akai app"
    systemctl start ac50.service 2>/dev/null
    exit 0
}

# An app is running if the stock service is active, or if some process holds
# the surface MIDI port (every OS reads the surface, whatever its process is
# called: SampQOL renames the stock binary's threads, for example), or if a
# process from WATCH_PROCS is running.
alive() {
    systemctl is-active --quiet ac50.service 2>/dev/null && { why="ac50.service active"; return 0; }
    who=$("$RUN/sampleboot-ui" --surface-busy 2>/dev/null) && { why="surface port held by $who"; return 0; }
    for c in /proc/[0-9]*/comm; do
        { read -r n < "$c"; } 2>/dev/null || continue
        case "|$WATCH_PROCS|" in *"|$n|"*) why="process $n"; return 0 ;; esac
    done
    return 1
}

log "SampleBoot"
[ -f /etc/os-release ] && grep '^PRETTY_NAME=' /etc/os-release

# The card is exFAT (no exec bit): run the UI from RAM.
mkdir -p "$RUN"
cp "$B/sampleboot-ui" "$RUN/sampleboot-ui" 2>/dev/null && chmod 755 "$RUN/sampleboot-ui" || { log "sampleboot-ui missing"; stock; }
last=$(cat "$B/last" 2>/dev/null)

# Take the screen and the surface from the stock app. The codec volume is
# lowered first, so cutting the stock app's output does not click; the menu
# brings it back once its own silent stream runs.
"$RUN/sampleboot-ui" --volume-down
systemctl stop ac50.service 2>/dev/null
sleep 1
killall "MPC Sample" 2>/dev/null
{ echo 1 > /sys/class/graphics/fb0/blank; echo 0 > /sys/class/graphics/fb0/blank; } 2>/dev/null

# While the menu runs, nothing keeps a file open on the card, so the options
# can lend it to a computer: this shell's output goes to RAM, and the UI opens
# the log for each line it writes (or keeps the lines while the card is lent).
exec >> "$RUN/menu-output.log" 2>&1
id=$("$RUN/sampleboot-ui" --autorun "$DIR" --last "$last" --timeout "$TIMEOUT" \
    --timeout-browse "$TIMEOUT_BROWSE" --beep "$BEEP" \
    --splash "$SPLASH" --splash-time "$SPLASH_TIME" --rotate "$ROTATE" --log "$LOG")
rc=$?
cat "$RUN/menu-output.log" >> "$LOG" 2>/dev/null
rm -f "$RUN/menu-output.log"
# Back to the card's log, if the card is there: an exec whose file can't be
# opened would end this script on the spot (and nothing would switch off or
# start). Without the card, the output stays in RAM.
if (: >> "$LOG") 2>/dev/null; then exec >> "$LOG" 2>&1; else LOG="$RUN/after-menu.log"; exec >> "$LOG" 2>&1; fi
[ $rc -eq 0 ] && [ -n "$id" ] || { log "sampleboot-ui failed (exit $rc)"; stock; }
# The options on the MPC may have changed sampleboot.conf (GRACE among them)
[ -f "$B/sampleboot.conf" ] && . "$B/sampleboot.conf"
if [ "$id" = __poweroff ]; then
    log "switching off"
    grep mmcblk /proc/mounts                   # the card, as the MPC sees it at switch-off
    sync
    systemctl poweroff 2>/dev/null || poweroff
    exit 0
fi
echo "$id" > "$B/last"
sync

[ "$id" = stock ] && stock
M="$MODS/$id"
# A release copied as it is (mods/<name>/autorun.sh and mods/<name>/autorun/)
# runs from its autorun folder: the folder above its own is then its release
# folder, where it finds its own top-level files (SampQOL 0.5.0 checks and runs
# its top-level autorun.sh from there).
ABOVE="$MODS"
if S=$("$RUN/sampleboot-ui" --script "$M/autorun"); then
    ABOVE="$M"
    M="$M/autorun"
    id="$id/autorun"
else
    S=$("$RUN/sampleboot-ui" --script "$M") || { log "no start script in mods/$id"; stock; }
fi

# An OS that works out the card as "the folder above its own" (MPCTRACKER
# passes it to its app as --card) would take autorun/mods/ for the card. Such
# an OS ships an empty file named sampleboot.inplace, or the user adds one:
# its folder is then bound over autorun/, and it runs from where it would be
# without SampleBoot. Not done for every OS: OSes that find the card in
# /proc/mounts, as MPC Simple does, would take the bound autorun/ for the
# card. The binding ends at power-off.
# The binding hides autorun/sampleboot/, and this log with it: the log is
# then reached through a handle on its folder opened before (a mount on top
# of autorun/ keeps the card busy anyway, so the handle costs nothing more).
if [ -e "$M/sampleboot.inplace" ] || { [ "$ABOVE" != "$MODS" ] && [ -e "$ABOVE/sampleboot.inplace" ]; }; then
    exec 4< "$B"
    if mount --bind "$M" "$DIR" 2>/dev/null; then
        LOG="/proc/$$/fd/4/last-boot.log"
        log "mods/$id runs from autorun/ (sampleboot.inplace)"
        M="$DIR"
    else
        exec 4<&-
        log "mods/$id: could not bind it over autorun/, running it from mods/"
    fi
fi

# Some OSes keep a settings file at the card root and read it from "the
# folder above their own", which is the card root only when they sit in
# autorun/. SampQOL 0.3.0 does so with mpcqol.conf, and turns its 16 USB
# outputs on from it. For SampQOL (its folder has an mpcqol*.so) or an OS
# whose folder has a sampleboot.rootfiles file, each file of ROOT_FILES found
# at the card root is shown in the folder above the OS's own (mods/, or
# mods/<name>/ for a release copied as it is) too, by binding the file
# itself: the OS reads and writes the one at the card root. (Binding the OS's whole folder over autorun/ would also do,
# but OSes that find the card in /proc/mounts, as MPC Simple does, would then
# take autorun/ for the card.) The binding ends at power-off; the first time,
# a copy of the file is left there to bind onto.
# Not for an OS that runs from autorun/ (sampleboot.inplace): the folder above
# its own is the card root, so it finds these files there by itself, and an
# extra writable mount would only get in its way (Am MOD refuses to start
# with one). Nor for any other OS: an extra mount inside the card would only
# stop it from unmounting the card (USB drive mode, for example).
CARD=${DIR%/*}
wants_root_files() {
    for f in "$M"/mpcqol*.so "$M/sampleboot.rootfiles" "$ABOVE/sampleboot.rootfiles"; do
        [ "$f" = "$MODS/sampleboot.rootfiles" ] && continue
        [ -e "$f" ] && return 0
    done
    return 1
}
if [ -z "$ROOT_FILES" ]; then
    :
elif [ "$M" = "$DIR" ]; then
    log "mods/$id runs from autorun/: ROOT_FILES not needed"
elif ! wants_root_files; then
    log "mods/$id: ROOT_FILES not needed (not SampQOL, no sampleboot.rootfiles)"
else
    A=${ABOVE#"$DIR/"}
    for f in $ROOT_FILES; do
        [ -f "$CARD/$f" ] || continue
        { [ -f "$ABOVE/$f" ] || cp "$CARD/$f" "$ABOVE/$f"; } 2>/dev/null &&
            mount --bind "$CARD/$f" "$ABOVE/$f" 2>/dev/null &&
            log "$f: the card root's file shown in $A/" ||
            log "$f: could not show the card root's file in $A/"
    done
fi
log "running mods/$id/$S"
# On firmware 1.4, OSes built on sample-base (Melodee 0.8 and later) start once
# per power-on unless the start was asked for; this start is.
# Its output goes to RAM, and is added to the log once its script returns.
exec > "$RUN/os-output.log" 2>&1 < /dev/null
SAMPLE_BASE_ASKED=1 /bin/sh "$M/$S"
rc=$?
cat "$RUN/os-output.log" >> "$LOG" 2>/dev/null
log "autorun of $id returned (exit $rc), waiting for the app"

# Safety net: if no app runs within GRACE seconds, start the stock app.
i=0
while [ $i -lt "$GRACE" ]; do
    sleep 1
    i=$((i + 1))
    [ $i -ge 15 ] && alive && { done_log "app running after $i s ($why)"; exit 0; }
done
alive && { done_log "app running ($why)"; exit 0; }
log "no app after $GRACE s"
stock
