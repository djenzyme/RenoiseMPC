#!/bin/bash
# test.sh <output of build.sh> <results>: runs the finished launcher as the MPC would (root, exFAT card mounted
# noexec, busybox sh, "systemctl" replaced by a stub) with the free Renoise demo, on a virtual touch screen.
set -uo pipefail
OUT="$(realpath "$1")"; RES="$(realpath -m "$2")"; HERE="$(cd "$(dirname "$0")" && pwd)"; mkdir -p "$RES"; fail=0
check() {
	if eval "$2"; then echo "PASS $1" | tee -a "$RES/result.txt"
	else echo "FAIL $1" | tee -a "$RES/result.txt"; fail=1; fi
}
DEMO=Renoise_3_5_5_Demo_Linux_arm64.tar.gz
curl -fsSL --retry 3 -o /tmp/$DEMO https://files.renoise.com/demo/$DEMO || exit 1
modprobe exfat; modprobe vkms; modprobe uinput
IMG=/tmp/card.img; CARD="/media/MPC TEST"; mkdir -p "$CARD"; truncate -s 3G $IMG
if grep -q exfat /proc/filesystems; then mkfs.exfat $IMG > /dev/null; else mkfs.ext4 -q $IMG; fi
mount -o loop,noexec,nosuid,nodev $IMG "$CARD"; cp -r "$OUT/Launchers" "$CARD/"
sed -i "s/^LOGS=0/LOGS=1/" "$CARD/Launchers/Renoise/run.sh"   # the checks read the logs
# the same system plus a pretend sound card
docker build --progress=plain -t renoise-mpc-test "$HERE/fake-sound" && c=$(docker create renoise-mpc-test /bin/true) \
	&& docker export "$c" | gzip -1 > "$CARD/Launchers/Renoise/system.tar.gz" || { echo "FAIL test image" | tee -a "$RES/result.txt"; exit 1; }
APPDIR="$CARD/Launchers/Renoise"
mkdir -p /tmp/stub; printf '#!/bin/sh\necho "$@" >> /tmp/stub/calls\n' > /tmp/stub/systemctl; chmod +x /tmp/stub/systemctl
mount -o remount,exec /dev/shm
vk=$(ls -d /sys/devices/*/vkms*/drm/card* /sys/devices/vkms*/drm/card* 2>/dev/null | head -1)
echo "kernel $(uname -r), vkms: ${vk:-no}, uinput: $(ls /dev/uinput 2>&1)" | tee -a "$RES/result.txt"
if [ -n "$vk" ] && [ -e /dev/uinput ]; then
	con=$(basename "$(ls -d "$vk"/card*-* | grep -v Writeback | head -1)")
	python3 "$HERE/fake-touch.py" > "$RES/fake-touch.txt" 2>&1 & TP=$!; sleep 2
	dev=$(basename "$(dirname "$(dirname "$(grep -l "Fake ILI210x" /sys/class/input/event*/device/name)")")")
	screen=(MPC_TOUCH="/dev/input/$dev" MPC_DRM="$(basename "$vk")" MPC_OUTPUT="${con#*-}" "MPC_TEST_MODE=73.0 800 840 860 900 1280 1300 1310 1350 -hsync -vsync")
else screen=(MPC_BACKEND=headless); touch /dev/shm/notouch; fi
cat > /dev/shm/pre.sh <<'H'
jackd -r -d dummy -r 44100 -p 512 > /tmp/jackd.txt 2>&1 &
sleep 2
H
sound='type jack playback_ports { 0 system:playback_1 1 system:playback_2 } capture_ports { 0 system:capture_1 1 system:capture_2 }'
launch() { env MPC_TEST_PRE=/dev/shm/pre.sh MPC_TEST_PRELOAD=/opt/mpc/fakecard.so JACK_NO_AUDIO_RESERVATION=1 "MPC_TEST_SLAVE=$sound" PATH="/tmp/stub:$PATH" "${screen[@]}" MPC_TEST_HOOK=/dev/shm/hook.sh timeout 300 busybox sh "$APPDIR/run.sh"; }
cat > /dev/shm/hook.sh <<'H'
#!/bin/bash
export WAYLAND_DISPLAY=wayland-mpc
( while sleep 1; do pkill -x xmessage && echo "test: dismissed a message"; done ) & K=$!
shot() { mkdir -p "/tmp/shot/$1"; cd "/tmp/shot/$1"; weston-screenshooter; cp *.png "/Drive/$1.png"; }
sleep 28; shot 00-start; n=1
song=$(ls /opt/renoise/*/Resources/Library/Songs/*Daed* | head -1)
/opt/mpc/mpc-controls --lua "renoise.app():load_song('$song')"; sleep 5
/opt/mpc/mpc-controls --send 1 0x53 100; sleep 8; shot 00-song-playing; echo "test: load while playing"; top -b -n 1 | sed -n '7,10p'
/opt/mpc/mpc-controls --send 1 0x51 100; sleep 1; /opt/mpc/mpc-controls --lua "renoise.app():new_song()"; sleep 3
while read -r name x y more; do
	nr=$(printf %02d $n); i=$nr; n=$((n + 1))
	case $name in
	@*) /opt/mpc/mpc-controls --send "${name#@}" "$x" "$y"; sleep 1; shot "$i-ch${name#@}-$x";;
	closetop) xprop -root _NET_CLIENT_LIST_STACKING | cut -c1-200   # the close button of the front window
		w=$(xprop -root _NET_CLIENT_LIST_STACKING | grep -oE '0x[0-9a-f]+' | tail -1); xprop -id $w WM_NAME _NET_FRAME_EXTENTS _NET_WM_WINDOW_TYPE
		read -r cx cy < <(xwininfo -id $w | awk '/Absolute upper-left X/{x=$4} /Absolute upper-left Y/{y=$4} /Width/{w=$2} END{print x+w-22, y-18}')
		echo "test: close button at $cx $cy"; echo "$cx $cy" > /dev/shm/tap; sleep 2; shot "$i-$name-$x";;
	busy) echo 'test: overload from here' >> "$MPC_APP_DIR/logs/renoise.txt"
		for i in $(seq 12); do timeout 25 sh -c "while :; do :; done" & done   # panel buttons while Renoise gets little time
		/opt/mpc/mpc-controls --send 1 0x49 100; sleep 1   # edit mode: any note would show
		for b in 0x64 0x65 0x66 0x67 0x68 0x69 0x6A 0x64 0x65 0x66 0x67 0x68 0x48 0x47 0x66 0x66; do /opt/mpc/mpc-controls --send 1 $b 100; sleep 0.4; done
		sleep 14; shot "$nr-busy"; /opt/mpc/mpc-controls --send 1 0x49 100;;
	frozen) shot "$i-frozen-0-left"; kill -STOP $1   # slide while Renoise cannot draw
		pkill -USR2 -x mpc-touch; sleep 1; shot "$i-frozen-1-slid"; kill -CONT $1; sleep 3; shot "$i-frozen-2-after"
		pkill -USR2 -x mpc-touch; sleep 1;;
	typing) t() { echo "$1" > /dev/shm/tap.tmp; mv /dev/shm/tap.tmp /dev/shm/tap; while [ -e /dev/shm/tap ]; do sleep 0.1; done; sleep 0.6; }
		for k in "k 3 1" "k 40 1" "k 43 0" "k 4 1" "k 30 0" "k 57 0"; do t "$k"; done   # USB: "@#(pound)a, on-screen: @"#a
		pkill -USR1 -x mpc-touch; sleep 1
		for k in "95 698" "217 508" "95 698" "1041 635" "95 698" "302 508" "200 635"; do t "$k"; done
		pkill -USR1 -x mpc-touch; sleep 1; shot "$i-typing";;
	layout) xev -event keyboard -geometry 500x200+300+100 > "$MPC_APP_DIR/logs/keys.txt" 2>&1 & XE=$!; sleep 2   # what reaches a program
		for t in "k 3 1" "k 40 1" "k 43 0" "k 4 1" "k 30 0"; do echo "$t" > /dev/shm/tap.tmp; mv /dev/shm/tap.tmp /dev/shm/tap; while [ -e /dev/shm/tap ]; do sleep 0.1; done; sleep 0.5; done
		pkill -USR1 -x mpc-touch; sleep 1   # on-screen: Shift 2, Shift ', Shift 3, a
		for t in "95 698" "217 508" "95 698" "1041 635" "95 698" "302 508" "200 635"; do echo "$t" > /dev/shm/tap.tmp; mv /dev/shm/tap.tmp /dev/shm/tap; while [ -e /dev/shm/tap ]; do sleep 0.1; done; sleep 0.7; done
		shot "$i-layout"; pkill -USR1 -x mpc-touch; kill $XE; sleep 1;;
	main) pkill -USR2 -x mpc-touch; sleep 1; shot "$i-$name";;
	keyboard) pkill -USR1 -x mpc-touch; sleep 1; shot "$i-$name";;
	*) if [ ! -e /dev/shm/notouch ]; then
		echo "$x $y $more" > /dev/shm/tap.tmp; mv /dev/shm/tap.tmp /dev/shm/tap
		while [ -e /dev/shm/tap ]; do sleep 0.1; done; sleep 1; shot "$i-$name"
	   fi;;
	esac
done < /dev/shm/taps
kill -0 $1 || echo "test: Renoise already gone"; pkill -USR1 -x mpc-touch; sleep 1; pkill -TERM -x mpc-touch; sleep 3; shot 98-quit
if [ ! -e /dev/shm/notouch ]; then xprop -root _NET_CLIENT_LIST; read -r nx ny < <(xwininfo -name "Save changes?" 2>/dev/null | awk '/Absolute upper-left X/{x=$4} /Absolute upper-left Y/{y=$4} /Width/{w=$2} /Height/{h=$2} END{print int(x+w/2), int(y+h*0.86)}')
echo "test: No button at $nx $ny"; echo "$nx $ny" > /dev/shm/tap; sleep 5; fi
kill $K; kill -0 $1 2>/dev/null && { echo "test: still open, ending it"; kill -TERM $1; }
H
chmod 755 /dev/shm/hook.sh; cp "$HERE/taps.txt" /dev/shm/taps

if [ ! -e /dev/shm/notouch ]; then
	echo "== no Renoise in the folder"
	: > /tmp/stub/calls
	( sleep 30; echo "640 400" > /dev/shm/tap ) & launch
	cp "$APPDIR/logs/session.txt" "$RES/none-session.txt"
	check "no Renoise: message, then back to the MPC" '[ "$(tr "\n" " " < /tmp/stub/calls)" = "stop acvs start acvs " ]'
fi

echo "== with the demo"
sed -i "s/^SCALE=[0-9]*/SCALE=150/" "$APPDIR/run.sh"   # the taps below are for this size
cp /tmp/$DEMO "$APPDIR/"; : > /tmp/stub/calls; launch
cp "$APPDIR"/logs/*.txt "$RES/"
for f in "$CARD"/*.png; do [ -f "$f" ] && convert "$f" -rotate 90 "$RES/$(basename "$f")"; done
(cd "$CARD" && find . -type f | sort) > "$RES/card-files.txt"
C=$(ls "$APPDIR"/user/config/Renoise/V*/Config.xml | head -1); cp "$C" "$RES/Config.xml"
check "MPC software stopped, then restarted" '[ "$(tr "\n" " " < /tmp/stub/calls)" = "stop acvs start acvs " ]'
check "drive writable from inside" 'grep -q "drive: read/write OK" "$RES/session.txt"'
check "Renoise started" 'grep -q "Enter MainLoop" "$RES/renoise.txt"'
check "sound opened with 2 channels at 44100 Hz" 'grep -q "rtcap: .*2 channels, 44100 Hz.*: ok" "$RES/renoise.txt" && grep -q "mpc-pcm: closing" "$RES/renoise.txt"'
check "what Renoise made was played (two blocks may miss at start and end)" 'awk "/Renoise offered/ { n++; if (\$4 - \$9 > 1024) bad = 1; if (\$(NF-2) < 43500 || \$(NF-2) > 44700) bad = 1 } END { exit !(n && !bad) }" "$RES/renoise.txt"'
check "sound never late, until the overload test" 'sed "/test: overload from here/,\$d" "$RES/renoise.txt" | grep -a "Renoise late" | tail -1 | grep -q "late 0 times, device ran dry 0 times"'
check "sound device never ran dry, not even then" 'grep -aq "mpc-pcm: closing.*device ran dry 0 times" "$RES/renoise.txt"'
check "sliding needs no drawing by Renoise" '[ "$(compare -metric AE "$RES"/*-frozen-1-slid.png "$RES"/*-frozen-2-after.png null: 2>&1 | grep -oE "^[0-9]+")" -lt 3000 ] && [ "$(compare -metric AE "$RES"/*-frozen-0-left.png "$RES"/*-frozen-2-after.png null: 2>&1 | grep -oE "^[0-9]+")" -gt 30000 ]'
typed=$(grep -A6 "^KeyPress" "$RES/keys.txt" | grep -oE "XLookupString gives [1-9] bytes: \([0-9a-f ]+\)" | grep -oE "\([0-9a-f ]+" | tr -d "( " | tr "\n" " ")
echo "typed: $typed" | tee -a "$RES/result.txt"
check "UK layout: USB keyboard and on-screen keyboard" '[ "$typed" = "22 40 23 c2a3 61 40 22 23 61 " ]'
check "our settings accepted" 'grep -q "<OscServerEnabled>true" "$C" && grep -q "<WarpCursorOnDrag>false" "$C" && grep -q SkinColors "$C"'
check "quits when asked" 'grep -q "Renoise exited with status 0" "$RES/session.txt" && ! grep -q "still open" "$RES/session.txt"'
check "nothing left mounted" '! grep -q /tmp/renoise-mpc /proc/mounts'
check "RAM copy and lock removed" '[ ! -e /tmp/renoise-mpc ] && [ ! -e /tmp/renoise-mpc.lock ]'
[ -n "${TP:-}" ] && kill $TP
umount "$CARD"; exit $fail
