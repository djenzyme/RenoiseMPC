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
launch() { env PATH="/tmp/stub:$PATH" "${screen[@]}" MPC_TEST_HOOK=/dev/shm/hook.sh timeout 300 busybox sh "$APPDIR/run.sh"; }
cat > /dev/shm/hook.sh <<'H'
#!/bin/bash
export WAYLAND_DISPLAY=wayland-mpc
( while sleep 1; do pkill -x xmessage && echo "test: dismissed a message"; done ) & K=$!
shot() { mkdir -p "/tmp/shot/$1"; cd "/tmp/shot/$1"; weston-screenshooter; cp *.png "/Drive/$1.png"; }
sleep 25; shot 00-start; n=1
while read -r name x y; do
	i=$(printf %02d $n); n=$((n + 1))
	case $name in
	@*) /opt/mpc/mpc-controls --send "${name#@}" "$x" "$y"; sleep 1; shot "$i-ch${name#@}-$x";;
	*) if [ ! -e /dev/shm/notouch ]; then
		echo "$x $y" > /dev/shm/tap.tmp; mv /dev/shm/tap.tmp /dev/shm/tap
		while [ -e /dev/shm/tap ]; do sleep 0.1; done; sleep 1; shot "$i-$name"
	   fi;;
	esac
done < /dev/shm/taps
pkill -TERM -x mpc-touch; sleep 3; shot 98-quit
sleep 2; kill $K; kill -0 $1 2>/dev/null && { echo "test: still open, ending it"; kill -TERM $1; }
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
cp /tmp/$DEMO "$APPDIR/"; : > /tmp/stub/calls; launch
cp "$APPDIR"/logs/*.txt "$RES/"
for f in "$CARD"/*.png; do [ -f "$f" ] && convert "$f" -rotate 90 "$RES/$(basename "$f")"; done
(cd "$CARD" && find . -type f | sort) > "$RES/card-files.txt"
C=$(ls "$APPDIR"/user/config/Renoise/V*/Config.xml | head -1); cp "$C" "$RES/Config.xml"
check "MPC software stopped, then restarted" '[ "$(tr "\n" " " < /tmp/stub/calls)" = "stop acvs start acvs " ]'
check "drive writable from inside" 'grep -q "drive: read/write OK" "$RES/session.txt"'
check "Renoise started" 'grep -q "Enter MainLoop" "$RES/renoise.txt"'
check "our settings accepted" 'grep -q "<OscServerEnabled>true" "$C" && grep -q "<WarpCursorOnDrag>false" "$C" && grep -q SkinColors "$C"'
check "quits when asked" 'grep -q "Renoise exited with status 0" "$RES/session.txt" && ! grep -q "still open" "$RES/session.txt"'
check "nothing left mounted" '! grep -q /tmp/renoise-mpc /proc/mounts'
check "RAM copy and lock removed" '[ ! -e /tmp/renoise-mpc ] && [ ! -e /tmp/renoise-mpc.lock ]'
[ -n "${TP:-}" ] && kill $TP
umount "$CARD"; exit $fail
