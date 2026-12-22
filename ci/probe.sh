#!/bin/bash
# probe.sh <results folder>: learn how the Renoise demo behaves (settings file, sizes, sound, OSC).
set -u
trap 'kill -9 $(jobs -p) 2>/dev/null' EXIT
RES="$1"; mkdir -p "$RES"; W=$(mktemp -d); cd "$W"
apt-get update -qq
apt-get install -y -qq xvfb openbox xdotool imagemagick libxtst6 libxcursor1 libxinerama1 libmpg123-0t64 \
	libjack-jackd2-0 libasound2t64 alsa-utils x11-utils fonts-dejavu-core wmctrl > apt.txt 2>&1 || tail -5 apt.txt
apt-get install -y -qq "linux-modules-extra-$(uname -r)" 2>&1 | tail -2
modprobe snd-dummy; modprobe snd-seq; aplay -l
for v in 3_5_5; do
	for u in "https://files.renoise.com/demo/Renoise_${v}_Demo_Linux_arm64.tar.gz" "https://files.renoise.com/demo/Renoise_${v}_Linux_arm64.tar.gz"; do
		code=$(curl -sL -o r.tgz -w '%{http_code}' "$u"); echo "$code $u"
		[ "$code" = 200 ] && gzip -t r.tgz 2>/dev/null && break 2
	done
done
curl -sL https://www.renoise.com/download | grep -oE 'https?://[^"]*(tar\.gz|arm64)[^"]*' | sort -u | head
[ -s r.tgz ] && tar xzf r.tgz || exit 1
cd */ && ls && ldd renoise | grep "not found"
export HOME=$W/home XDG_CONFIG_HOME=$W/config XDG_DATA_HOME=$W/data DISPLAY=:7
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
Xvfb :7 -screen 0 1280x800x24 > /dev/null 2>&1 & sleep 2; openbox > /dev/null 2>&1 & sleep 1
shot() { import -window root "$RES/$1.png"; }
( while sleep 1; do pkill -x xmessage && echo "dismissed a message"; done ) &
ls /proc/asound; cat /proc/asound/cards
# a pretend sound device, so that Renoise finds something to open
cat > /etc/asound.conf <<'C'
pcm.!default { type null hint { show on description "Default" } }
C
timeout 5 aplay -L
export -f 2>/dev/null; X="timeout 5 xdotool"
run() { ./renoise > "$RES/$1-stdout.txt" 2>&1 & P=$!; sleep 25; shot "$1-1"; }
run first
$X key Escape; sleep 2; shot first-2
wmctrl -lpG
WID=$(wmctrl -lp | awk '/enoise/{print $1; exit}'); timeout 5 xprop -id "$WID" | grep -v ICON | cut -c1-200 | head -40
wmctrl -c Renoise; sleep 4; shot first-3-close; wmctrl -lpG
if kill -0 $P; then $X key Return; sleep 3; shot first-4; kill -TERM $P; sleep 5; kill -9 $P; fi
find "$W/config" "$W/home" "$W/data" | head -60
for f in $(find "$W/config" "$W/home" -name "*.xml" -o -name "Log*.txt" | tr ' ' '?'); do cp $f "$RES/"; done
exit 0
