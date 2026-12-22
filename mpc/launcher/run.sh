#!/bin/sh
# Renoise launcher for the MPC Live III (MPC 3.11+, Launchers enhancement on).
# Stops the MPC software, runs Renoise full screen, and restarts the MPC software when Renoise closes
# (hold STOP for 1 s, or hold three fingers on the screen for 2 s; keep holding 5 s longer to force-quit
# without saving).
#
# Renoise is not included. Put your own Linux ARM64 download, still packed (.tar.gz), in this folder:
#   <drive>/Launchers/Renoise/rns_355_linux_arm64.tar.gz    (the newest is used if there are several)
# Also here:
#   system.tar.gz   the small Linux system Renoise runs in
#   user/           Renoise's settings
#   logs/           logs (LOGS=1)
# Songs: <drive>/Renoise/ (inside Renoise the drive is called /Drive).

# ---- settings -----------------------------------------------------------------------------------
SCALE=175           # size of everything in Renoise, in percent: 100, 125, 150 or 175. 125 just fits the
                    # screen; larger: slide the view with three fingers, or press MAIN to jump left / right
SOUND_BUFFER=256    # 256, 512 or 1024 (two of these are used): higher = safer sound, slower response
AUDIO_THREADS=3     # how many threads Renoise mixes with
REALTIME=0          # 1 = real-time priority for Renoise's sound threads (not recommended)
KEYBOARD=gb         # layout of a USB keyboard: gb (UK), us, or another two-letter code such as de or fr
ROTATION=rotate-90  # if the picture is upside down, use rotate-270
RENDERER=auto       # auto, gl (graphics chip) or software (slow, for troubleshooting)
LONG_PRESS_MS=600   # hold a finger still this long for a right click (0 = off)
PAD_BASE=48         # pad 1; 48 = the C of the octave set in Renoise (- and + change it)
EXIT_NOTE=0x51      # STOP button
EXIT_HOLD_MS=1000
LOGS=0              # 1 = write logs to logs/ (troubleshooting); 0 = no logs, to spare the SD card
# -------------------------------------------------------------------------------------------------

D="${AZ0X_SCRIPT_SRCDIR:-$(cd "$(dirname "$0")" && pwd)}"
DRIVE="$(dirname "$(dirname "$D")")"         # .../Launchers/Renoise -> top of the drive
T=/tmp/renoise-mpc                          # in RAM
R="$T/root"
LOCK=/tmp/renoise-mpc.lock

if [ "$LOGS" = 1 ]; then
	mkdir -p "$D/logs"
	for f in launch session weston renoise sound; do
		[ -f "$D/logs/$f.txt" ] && mv -f "$D/logs/$f.txt" "$D/logs/$f-previous.txt"
	done
	LOG="$D/logs/launch.txt"
else
	LOG=/dev/null
fi
exec >> "$LOG" 2>&1
echo "Renoise launch $(date), drive: $DRIVE"

# one instance only
if ! mkdir "$LOCK" 2>/dev/null; then
	echo "already running"; exit 0
fi

# Takes the system down again. The drive is mounted inside $R, so $T may only ever be deleted when
# /proc/mounts shows that nothing is mounted below it any more: otherwise the delete would reach the
# files on the drive.
cleanup() {
	sync
	for m in Drive run/udev dev/shm dev sys proc; do
		n=0
		while grep -q " $R/$m " /proc/mounts && [ $n -lt 5 ]; do
			umount "$R/$m" 2>/dev/null || { sleep 1; umount "$R/$m" 2>/dev/null || umount -l "$R/$m"; }
			n=$((n + 1))
		done
	done
	if grep -q " $T" /proc/mounts; then
		echo "still mounted, leaving $T alone:"; grep " $T" /proc/mounts
		return 1
	fi
	rm -rf "$T"
}

finish() {
	trap - EXIT
	cleanup
	rmdir "$LOCK"
	echo "restarting MPC software"
	systemctl start acvs
}
trap finish EXIT
trap 'exit 1' HUP INT TERM

# the user's own Renoise: newest version by the number in its name (rns_355_..., Renoise_3_5_5_Demo_...)
RNS=""; best=0
for f in "$D"/*[Ll]inux_arm64*gz; do
	[ -f "$f" ] || continue
	n=$(basename "$f" | sed 's/_[Ll]inux.*//; s/[^0-9]//g'); n=${n:-0}
	[ "$n" -ge "$best" ] && { best=$n; RNS="$f"; }
done
[ -n "$RNS" ] || echo "no Renoise download (*linux_arm64*.tar.gz) in $D"
echo "using $RNS"

sync
systemctl stop acvs
cleanup || exit 1                            # left over from a run that was cut off

# The drive is mounted noexec, so the system runs from RAM.
mkdir -p "$R" "$D/user/config" "$DRIVE/Renoise"
gzip -dc "$D/system.tar.gz" | tar -x -C "$R" -f - || { echo "unpacking failed"; exit 1; }
[ -x "$R/opt/mpc/session" ] || { echo "unpacking failed: no session script"; exit 1; }
if [ -n "$RNS" ]; then
	mkdir -p "$R/opt/renoise"
	gzip -dc "$RNS" | tar -x -C "$R/opt/renoise" -f - || { echo "unpacking Renoise failed"; rm -rf "$R/opt/renoise"; }
fi
echo "unpacked to RAM: $(du -sh "$R" | cut -f1)"

mkdir -p "$R/Drive" "$R/proc" "$R/sys" "$R/dev" "$R/run/udev" "$R/tmp"
mount -o bind /proc "$R/proc" && mount -o bind /sys "$R/sys" && mount -o bind /dev "$R/dev" \
	&& mount -o bind /dev/shm "$R/dev/shm" && mount -o bind "$DRIVE" "$R/Drive" \
	|| { echo "mount failed"; exit 1; }
[ -d /run/udev ] && mount -o bind /run/udev "$R/run/udev"

# where this folder is, as seen from inside
export MPC_APP_DIR="/Drive/Launchers/$(basename "$D")"
export MPC_SCALE="$SCALE" MPC_SOUND_BUFFER="$SOUND_BUFFER" MPC_AUDIO_THREADS="$AUDIO_THREADS" MPC_REALTIME="$REALTIME"
export MPC_KEYBOARD="$KEYBOARD"
export MPC_ROTATION="$ROTATION" MPC_RENDERER="$RENDERER" MPC_LOGS="$LOGS"
export MPC_LONG_PRESS_MS="$LONG_PRESS_MS"
export MPC_PAD_BASE="$PAD_BASE"
export MPC_EXIT_NOTE="$EXIT_NOTE" MPC_EXIT_HOLD_MS="$EXIT_HOLD_MS"
unset LD_LIBRARY_PATH LD_PRELOAD
chroot "$R" /opt/mpc/session
echo "session ended with status $?"
