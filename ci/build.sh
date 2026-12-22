#!/bin/bash
# build.sh <output folder>: makes Launchers/Renoise/ for the MPC. Run on 64-bit ARM Linux with docker.
# The result holds the parts of Ubuntu 24.04 Renoise needs (same glibc as the MPC, 2.39), a display
# server and our helpers. Renoise itself is NOT included.
set -euo pipefail
OUT="$1"; MPC="$(cd "$(dirname "$0")/../mpc" && pwd)"; W="$(mktemp -d)"
mkdir -p "$OUT/Launchers/Renoise"
cat > "$W/Dockerfile" <<'EOF'
FROM public.ecr.aws/docker/library/ubuntu:24.04 AS helper
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libasound2-dev libx11-dev libxtst-dev libxcomposite-dev libcairo2-dev
COPY *.c /
RUN gcc -O2 -Wall -o /mpc-controls /mpc-controls.c -lasound -lX11 -lXtst \
 && gcc -O2 -Wall -o /mpc-touch /mpc-touch.c -lX11 -lXtst -lXcomposite -lcairo -lm \
 && gcc -O2 -Wall -o /mpc-message /mpc-message.c -lX11 -lcairo \
 && gcc -O2 -Wall -o /mpc-inputs /mpc-inputs.c -lasound -lm \
 && gcc -O2 -Wall -shared -fPIC -o /rtcap.so /rtcap.c -lasound -ldl \
 && gcc -O2 -Wall -shared -fPIC -DPIC -o /mpc-pcm.so /mpc-pcm.c -lasound

FROM public.ecr.aws/docker/library/ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      weston xwayland openbox libseat1 libgl1 libglx0 libegl1 libgles2 libegl-mesa0 libglx-mesa0 libgl1-mesa-dri libgbm1 \
      libx11-6 libxtst6 libxcursor1 libxcomposite1 libxinerama1 libxext6 libcairo2 x11-utils \
      libasound2t64 libasound2-data alsa-utils libmpg123-0t64 libjack-jackd2-0 libstdc++6 \
      fontconfig-config fonts-dejavu-core xkb-data procps \
 && dpkg-query -W -f '${Package} ${Version}\n' > /opt/ubuntu-packages.txt \
 && rm -rf /var/lib/apt /var/cache /usr/share/man /usr/share/locale /usr/share/i18n /usr/share/info \
 && find /usr/share/doc -type f ! -name copyright -delete
COPY --from=helper /mpc-controls /mpc-touch /mpc-message /mpc-inputs /rtcap.so /mpc-pcm.so /opt/mpc/
COPY theme /usr/share/themes/MPC
COPY session mpc-sound mpc-config VERSION openbox.xml /opt/mpc/
RUN sed -i 's/^hosts:.*/hosts: files/' /etc/nsswitch.conf
# session relies on this setting; stop if a weston update drops it
RUN grep -rlq WESTON_FORCE_RENDERER /usr/lib/aarch64-linux-gnu/libweston-*
RUN chmod 755 /opt/mpc/* && mkdir -p /Drive
EOF
cp -r "$MPC/theme" "$W/"
cp "$MPC"/*.c "$MPC"/rootfs/* "$MPC/VERSION" "$W/"
docker build -t renoise-mpc "$W"
docker run --rm renoise-mpc bash -c 'for f in /opt/mpc/mpc-{controls,touch,message,inputs} /opt/mpc/{rtcap,mpc-pcm}.so; do ldd $f 2>&1 | grep "not found" && exit 1; done; exit 0'
c=$(docker create renoise-mpc /bin/true)
docker export "$c" | gzip -6 > "$OUT/Launchers/Renoise/system.tar.gz"
docker rm "$c" > /dev/null
cp "$MPC/launcher/"* "$OUT/Launchers/Renoise/"
cp "$MPC/README-MPC.md" "$OUT/Launchers/Renoise/README.txt"
chmod 755 "$OUT/Launchers/Renoise/run.sh"; ls -la "$OUT/Launchers/Renoise"
