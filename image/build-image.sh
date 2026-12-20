#!/bin/bash
# Builds holodeck.img.xz from the current Raspberry Pi OS Lite (64-bit) image.
# Needs root, qemu-user-static with binfmt, parted, e2fsprogs, xz.
set -euxo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-$PWD/work}
OUT=${OUT:-$PWD/out}
BASE_URL=${BASE_URL:-https://downloads.raspberrypi.com/raspios_lite_arm64_latest}
mkdir -p "$WORK" "$OUT"
cd "$WORK"
[ -f base.img ] || { curl -fL --retry 3 -o base.img.xz "$BASE_URL"; xz -dT0 base.img.xz; }
cp base.img holodeck.img
truncate -s +2G holodeck.img
parted -s holodeck.img resizepart 2 100%
LOOP=$(losetup -fP --show holodeck.img)
cleanup() { set +e; for m in dev/pts dev sys proc boot/firmware ""; do umount "$WORK/root/$m" 2>/dev/null; done; losetup -d "$LOOP"; }
trap cleanup EXIT
e2fsck -fy "${LOOP}p2" || true
resize2fs "${LOOP}p2"
mkdir -p root
mount "${LOOP}p2" root
mount "${LOOP}p1" root/boot/firmware
for m in proc sys dev dev/pts; do mount --bind /$m root/$m; done
cp /etc/resolv.conf root/etc/resolv.conf.holodeck
mv root/etc/resolv.conf root/etc/resolv.conf.orig 2>/dev/null || true
cp root/etc/resolv.conf.holodeck root/etc/resolv.conf
rm -rf root/tmp/holodeck-src && mkdir -p root/tmp/holodeck-src
cp -a "$REPO/renderer" "$REPO/assets" "$REPO/web" "$REPO/system" root/tmp/holodeck-src/
rm -f root/tmp/holodeck-src/renderer/holodeck
cp "$REPO/image/chroot-setup.sh" root/tmp/chroot-setup.sh
chroot root /usr/bin/env HOLODECK_VERSION="${HOLODECK_VERSION:-dev}" /bin/bash /tmp/chroot-setup.sh
# the same files as an update bundle for Holodecks already in use
tar -C root -czf "$OUT/holodeck-update.tar.gz" usr/bin/holodeck usr/share/holodeck usr/lib/holodeck etc/systemd/system/holodeck.service etc/systemd/system/holodeck-web.service
(cd "$OUT" && sha256sum holodeck-update.tar.gz > holodeck-update.tar.gz.sha256)
rm -rf root/tmp/holodeck-src root/tmp/chroot-setup.sh root/etc/resolv.conf.holodeck
rm -f root/etc/resolv.conf
if [ -e root/etc/resolv.conf.orig ] || [ -L root/etc/resolv.conf.orig ]; then mv root/etc/resolv.conf.orig root/etc/resolv.conf; fi
cat root/etc/os-release | head -3
sync
cleanup; trap - EXIT
# zero free blocks so the download compresses well; the card grows to full size on first boot
LOOP=$(losetup -fP --show holodeck.img)
e2fsck -fy "${LOOP}p2" || true
zerofree "${LOOP}p2" || true
losetup -d "$LOOP"
xz -T0 -6 -c holodeck.img > "$OUT/holodeck.img.xz"
(cd "$OUT" && sha256sum holodeck.img.xz > holodeck.img.xz.sha256)
ls -la "$OUT"
