#!/usr/bin/env bash
# Offline only. No flasher configuration or device writes.
set -euo pipefail
stock=$1
hook=$2
out=$(realpath "$3")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export LC_ALL=C
printf '%s  %s\n' a6d97396d265c9df9ae7fcedc23df34fd1b1f7da30f2e0100f887380007f0073 "$stock" | sha256sum -c -
# Non-root unsquashfs applies the caller's umask and strips setuid.
(umask 000; unsquashfs -no-progress -d "$work/root" "$stock")
install -m 755 "$hook" "$work/root/etc/init.d/S97disc-ssh"
sq=$work/rootfs.squashfs
mksquashfs "$work/root" "$sq" -noappend -no-progress -comp lzo -b 131072 \
    -all-root -root-mode 755 -pseudo-override -p 'run/dbus m 755 1001 1001' -p 'var/www m 755 33 33' \
    -p 'bin/busybox m 4755 0 0' -p 'usr/libexec/dbus-daemon-launch-helper m 4755 0 0'
# Verify payload, symlinks, modes and ownership against the original, not Git.
unsquashfs -no-progress -d "$work/check" "$sq"
diff --no-dereference -qr "$work/root" "$work/check"
metadata() {
    unsquashfs -lln "$1" | awk '{$3=$4=$5="";print}' | sort
}
metadata "$stock" > "$work/before"
metadata "$sq" > "$work/after"
grep -Eq '^-rwxr-xr-x 0/0 +squashfs-root/etc/init.d/S97disc-ssh$' "$work/after"
grep -v ' squashfs-root/etc/init.d/S97disc-ssh$' "$work/after" | diff -u "$work/before" -
size=$((0x08000000))
pad=$((size - $(stat -c %s "$sq")))
((pad > 0))
image=$work/rootfs_main_partition.bin
{ cat "$sq"; head -c "$pad" /dev/zero | tr '\000' '\377'; } > "$image"
[[ $(stat -c %s "$image") = "$size" && $(head -c4 "$image") = hsqs ]]
[[ $(tail -c "$pad" "$image" | tr -d '\377' | wc -c) = 0 ]]
cp "$hook" "$out/"
mv "$sq" "$image" "$out/"
(cd "$out" && sha256sum S97disc-ssh rootfs.squashfs rootfs_main_partition.bin > SHA256SUMS)
