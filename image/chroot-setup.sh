#!/bin/bash
# Runs inside the Raspberry Pi OS Lite image (arm64, under qemu) to add the Holodeck show.
set -euxo pipefail
export DEBIAN_FRONTEND=noninteractive
SRC=/tmp/holodeck-src
BUILD_DEPS="build-essential pkg-config libsdl2-dev libsdl2-ttf-dev libcjson-dev libqrencode-dev libavformat-dev libavcodec-dev libswscale-dev libswresample-dev libavutil-dev libgles-dev libegl-dev"
RUNTIME="libgl1-mesa-dri libegl-mesa0 libgbm1 libgles2 libegl1 fonts-dejavu-core python3 sudo avahi-daemon network-manager alsa-utils rfkill iproute2 dnsmasq-base ca-certificates"

apt-get update
apt-get install -y --no-install-recommends $RUNTIME $BUILD_DEPS

make -C $SRC/renderer CFLAGS="-O2 -mcpu=cortex-a72 -DHOLODECK_VERSION=\\\"${HOLODECK_VERSION:-dev}\\\""
install -D -m 755 $SRC/renderer/holodeck /usr/bin/holodeck

# keep every library the binary links against, then drop the compilers
for lib in $(ldd /usr/bin/holodeck | awk '/=>/ {print $3}'); do
  pkg=$(dpkg -S "$(readlink -f "$lib")" 2>/dev/null | head -1 | cut -d: -f1) || true
  [ -n "$pkg" ] && apt-mark manual "$pkg" >/dev/null || true
  pkg=$(dpkg -S "$lib" 2>/dev/null | head -1 | cut -d: -f1) || true
  [ -n "$pkg" ] && apt-mark manual "$pkg" >/dev/null || true
done
apt-mark manual $RUNTIME
apt-get purge -y $BUILD_DEPS
apt-get autoremove -y --purge
apt-get clean
rm -rf /var/lib/apt/lists/*
ldd /usr/bin/holodeck | grep -q "not found" && { echo "missing libraries"; ldd /usr/bin/holodeck; exit 1; }

# files
install -d /usr/share/holodeck/fonts /usr/share/holodeck/sprites /usr/share/holodeck/web /usr/lib/holodeck
install -m 644 $SRC/assets/fonts/* /usr/share/holodeck/fonts/
install -m 644 $SRC/assets/sprites/* /usr/share/holodeck/sprites/
install -m 644 $SRC/web/index.html $SRC/web/pair.html $SRC/web/icon.svg /usr/share/holodeck/web/
install -m 755 $SRC/web/holodeck_web.py /usr/lib/holodeck/holodeck_web.py
install -m 755 $SRC/system/apply-update /usr/lib/holodeck/apply-update
echo "${HOLODECK_VERSION:-dev}" > /usr/share/holodeck/VERSION
install -m 644 $SRC/system/holodeck.service $SRC/system/holodeck-web.service /etc/systemd/system/
install -m 644 $SRC/system/holodeck.tmpfiles /usr/lib/tmpfiles.d/holodeck.conf
install -m 440 $SRC/system/sudoers-holodeck /etc/sudoers.d/holodeck
visudo -cf /etc/sudoers.d/holodeck
install -m 644 $SRC/system/asound.conf /etc/asound.conf
install -D -m 644 $SRC/system/holodeck.avahi /etc/avahi/services/holodeck.service

# service user and data
id holodeck >/dev/null 2>&1 || useradd --system --home-dir /var/lib/holodeck --shell /usr/sbin/nologin holodeck
for g in video render input audio netdev; do getent group $g >/dev/null && usermod -aG $g holodeck; done
install -d -o holodeck -g holodeck -m 750 /var/lib/holodeck /var/lib/holodeck/media /var/lib/holodeck/media/videos /var/lib/holodeck/media/photos

systemctl enable holodeck.service holodeck-web.service avahi-daemon.service NetworkManager.service
systemctl disable getty@tty1.service || true
systemctl mask userconfig.service || true

# quiet boot straight into the show, 1080p output by default
CMD=/boot/firmware/cmdline.txt
sed -i 's/ console=tty1//; s/$/ console=tty3 quiet loglevel=3 logo.nologo vt.global_cursor_default=0 consoleblank=0 video=HDMI-A-1:1920x1080@60 video=HDMI-A-2:1920x1080@60 cfg80211.ieee80211_regdom=US/' $CMD
grep -q '^disable_splash' /boot/firmware/config.txt || echo 'disable_splash=1' >> /boot/firmware/config.txt
echo holodeck > /etc/hostname
sed -i 's/\braspberrypi\b/holodeck/g' /etc/hosts
cat $CMD

# ---- checks: fail the build if anything on the boot path is missing ----
for b in /usr/bin/holodeck /usr/bin/nmcli /usr/sbin/rfkill /usr/bin/systemctl /usr/sbin/dnsmasq /usr/bin/ip /usr/bin/python3 /usr/bin/sudo /usr/lib/holodeck/apply-update; do test -x "$b" || { echo "MISSING $b"; exit 1; }; done
for f in /usr/share/holodeck/fonts/GreatVibes-Regular.ttf /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf /usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf /usr/share/holodeck/sprites/santa.png /usr/share/holodeck/web/index.html /usr/share/holodeck/web/pair.html /usr/share/holodeck/VERSION /etc/ssl/certs/ca-certificates.crt; do test -s "$f" || { echo "MISSING $f"; exit 1; }; done
for g in video render input audio; do getent group $g >/dev/null || { echo "MISSING group $g"; exit 1; }; done
systemctl is-enabled holodeck.service holodeck-web.service NetworkManager.service
sudo -l -U holodeck
python3 -m py_compile /usr/lib/holodeck/holodeck_web.py
# start the control page for real as the service user and fetch it
mkdir -p /tmp/vt/data /tmp/vt/run && chown -R holodeck:holodeck /tmp/vt
runuser -u holodeck -- env HOLODECK_DATA=/tmp/vt/data HOLODECK_RUN=/tmp/vt/run HOLODECK_SHARE_DIR=/usr/share/holodeck HOLODECK_PORT=8099 python3 /usr/lib/holodeck/holodeck_web.py &
WEBPID=$!
ok=0
for i in $(seq 1 60); do sleep 2; if python3 -c "import urllib.request,sys; r=urllib.request.urlopen('http://127.0.0.1:8099/'); sys.exit(0 if b'Holodeck' in r.read() else 1)" 2>/dev/null; then ok=1; break; fi; done
kill $WEBPID || true
test -s /tmp/vt/data/token && test -s /tmp/vt/data/config.json || ok=0
rm -rf /tmp/vt
[ $ok = 1 ] || { echo "control page did not start"; exit 1; }
echo "ALL CHECKS PASSED"
