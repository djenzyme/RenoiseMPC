FROM renoise-mpc AS build
RUN mkdir -p /var/cache/apt/archives/partial /var/cache/debconf && sed -i 's|^hosts:.*|hosts: files dns|' /etc/nsswitch.conf && apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libasound2-dev
COPY fakecard.c /
RUN gcc -shared -fPIC -o /fakecard.so /fakecard.c -lasound
FROM renoise-mpc
RUN mkdir -p /var/cache/apt/archives/partial /var/cache/debconf && sed -i 's|^hosts:.*|hosts: files dns|' /etc/nsswitch.conf && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libasound2-plugins jackd2
COPY --from=build /fakecard.so /opt/mpc/
