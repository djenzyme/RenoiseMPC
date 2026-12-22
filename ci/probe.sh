#!/bin/bash
# How Renoise looks at different interface scales and screen sizes.
R0="$PWD"; RES="$1"; mkdir -p "$RES"; W=$(mktemp -d)
apt-get update -qq; apt-get install -y -qq xvfb openbox xdotool imagemagick libxtst6 libxcursor1 libxinerama1 libmpg123-0t64 libjack-jackd2-0 libasound2t64 x11-utils fonts-dejavu-core wmctrl > /dev/null 2>&1
curl -fsSL https://files.renoise.com/demo/Renoise_3_5_5_Demo_Linux_arm64.tar.gz | tar xz -C "$W"
BIN=$(ls "$W"/*/renoise); cd "$(dirname "$BIN")"
( while sleep 1; do pkill -x xmessage; done ) & K=$!
one() {   # <name> <display> <screen> <scale>
	export DISPLAY=:$2 HOME="$W/h$2" XDG_CONFIG_HOME="$W/c$2" XDG_DATA_HOME="$W/d$2"; mkdir -p "$HOME" "$XDG_DATA_HOME"
	bash /dev/stdin "$BIN" < "$R0/mpc/rootfs/mpc-config" > /dev/null
	C="$XDG_CONFIG_HOME/Renoise/V3.5.5/Config.xml"; sed -i "s|<UIScaleFactor>[^<]*|<UIScaleFactor>$4|" "$C"
	Xvfb :$2 -screen 0 $3x24 > /dev/null 2>&1 & X=$!; sleep 1; openbox --config-file "$R0/mpc/rootfs/openbox.xml" > /dev/null 2>&1 & sleep 1
	./renoise > /dev/null 2>&1 & P=$!; sleep 22; timeout 5 xdotool key Escape; sleep 5
	wmctrl -lG | sed "s/^/$1: /"; timeout 9 xprop -name "Renoise (arm64)" WM_NORMAL_HINTS | sed "s/^/$1: /"
	import -window root "$RES/$1.png"
	if [ "$1" = s100 ]; then timeout 5 xdotool key ctrl+comma; sleep 2; import -window root "$RES/prefs.png"; timeout 5 xdotool key Escape; fi
	wmctrl -c Renoise; sleep 4; echo "$1: scale after quit: $(grep -E 'UIScaleFactor|WindowedModeSize' "$C" | tr '\n' ' ')"; kill -9 $P $X 2>/dev/null
}
n=20
while read -r name screen scale; do n=$((n+1)); one $name $n $screen "$scale" & J="$J $!"; [ $((n % 4)) = 0 ] && { wait $J; J=; }; done <<'L'
s100 1280x800 Auto
s125a 1280x800 1.25
s125b 1280x800 125%
s150a 1280x800 1.5
s150b 1280x800 150%
s150c 1280x800 150 %
r1120 1120x700 Auto
r1024 1024x640 Auto
r960 960x600 Auto
r853 853x533 Auto
L
wait $J; kill $K
