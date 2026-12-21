#!/bin/bash
# rx3-rpi/install.sh — install the XDJ-RX3 player chroot on Raspberry Pi 3B+
# (Raspberry Pi OS Lite 32-bit; see README-RASPBERRY-PI.md, Polish).
#
# Run as root on the Pi, from a copy/clone of this repository:
#   sudo ./rx3-rpi/install.sh --firmware /path/to/rx3_v120/iso_root/images
#
# Options:
#   --firmware DIR     folder with rootfs.cramfs, pdj.tar.gz, gui.tar.gz, settings.tar.gz
#                      (or its parent containing images/; required unless --overlay-only)
#   --root DIR         chroot root (default /opt/rx3/rootfs)
#   --shims-dir DIR    use prebuilt shims from DIR instead of building (needs all .so)
#   --overlay-only     only update scripts/shims/configs in an existing chroot
#   --force            wipe an existing chroot before extracting
#   --skip-boot-config do not edit /boot/(firmware/)config.txt and cmdline.txt
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
FW=${RX3_FIRMWARE_DIR:-}
ROOT=/opt/rx3/rootfs
SHIMS_DIR=""
OVERLAY_ONLY=0
FORCE=0
SKIP_BOOT=0
SHIM_NAMES=(touchshim-rx3 knobshim-flx4 audioshim-rx3 uishim-rx3 fbshim-rpi g2dshim-rpi)

usage() {
    sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

log() { printf '\n=== %s ===\n' "$*"; }
warn() { printf 'WARN: %s\n' "$*" >&2; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --firmware) [ $# -ge 2 ] || die "--firmware needs a directory"; FW=$2; shift 2 ;;
        --root) [ $# -ge 2 ] || die "--root needs a directory"; ROOT=$2; shift 2 ;;
        --shims-dir) [ $# -ge 2 ] || die "--shims-dir needs a directory"; SHIMS_DIR=$2; shift 2 ;;
        --overlay-only) OVERLAY_ONLY=1; shift ;;
        --force) FORCE=1; shift ;;
        --skip-boot-config) SKIP_BOOT=1; shift ;;
        -h|--help) usage 0 ;;
        *) die "unknown option $1 (try --help)" ;;
    esac
done

[ "$(id -u)" -eq 0 ] || die "run as root: sudo $0 ..."
ARCH=$(uname -m)
echo "kernel arch: $ARCH (32-bit Pi OS images may ship an aarch64 kernel with 32-bit EL0 support)"
[ "$(getconf LONG_BIT 2>/dev/null || echo 32)" = "32" ] || warn "userland is not 32-bit; the RX3 chroot still runs its own 32-bit binaries (tested below)"
command -v systemctl >/dev/null 2>&1 || die "systemd/systemctl not found"
command -v chroot >/dev/null 2>&1 || die "chroot not found"

# ---- packages ----------------------------------------------------------------
ensure_pkgs() {
    local want=("$@") missing=() p
    for p in "${want[@]}"; do
        dpkg -s "$p" >/dev/null 2>&1 || missing+=("$p")
    done
    [ "${#missing[@]}" -eq 0 ] && return 0
    log "installing packages: ${missing[*]}"
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq || warn "apt-get update failed"
    for p in "${missing[@]}"; do
        apt-get install -y -qq "$p" || warn "could not install package $p"
    done
}
ensure_pkgs util-linux dosfstools exfat-fuse exfatprogs build-essential binutils python3 fbset evtest kmod
if ! command -v fsck.cramfs >/dev/null 2>&1; then
    ensure_pkgs util-linux-extra
fi
command -v fsck.cramfs >/dev/null 2>&1 || die "fsck.cramfs missing (install util-linux or util-linux-extra)"

# ---- firmware / root file system --------------------------------------------
if [ "$OVERLAY_ONLY" = 0 ]; then
    [ -n "$FW" ] || die "no firmware directory: use --firmware /path/to/images (or --overlay-only)"
    [ -d "$FW" ] || die "firmware directory $FW not found"
    if [ ! -f "$FW/rootfs.cramfs" ] && [ -d "$FW/images" ]; then
        FW="$FW/images"
    fi
    for f in rootfs.cramfs pdj.tar.gz gui.tar.gz settings.tar.gz; do
        [ -f "$FW/$f" ] || die "missing $FW/$f"
    done

    if [ -e "$ROOT" ] && [ -n "$(ls -A "$ROOT" 2>/dev/null || true)" ]; then
        if [ "$FORCE" = 1 ]; then
            log "removing existing $ROOT (--force)"
            rm -rf "$ROOT"
        else
            die "$ROOT already exists; use --force to re-extract or --overlay-only to update"
        fi
    fi
    log "[1/6] extracting RX3 rootfs, pdj, gui and settings"
    mkdir -p "$ROOT"
    fsck.cramfs --extract="$ROOT" "$FW/rootfs.cramfs"
    mkdir -p "$ROOT/root/gui" "$ROOT/root/settings"
    tar -xzf "$FW/pdj.tar.gz" -C "$ROOT/root"
    tar -xzf "$FW/gui.tar.gz" -C "$ROOT/root/gui"
    tar -xzf "$FW/settings.tar.gz" -C "$ROOT/root/settings"
else
    log "[1/6] overlay-only: keeping existing $ROOT"
fi
[ -f "$ROOT/root/pdj/rbp" ] || die "$ROOT/root/pdj/rbp missing (run without --overlay-only first)"
# exec bits may be lost on a vfat copy; restore the ones the loader and rbp need
chmod 755 "$ROOT/lib/ld-2.13.so" "$ROOT/lib/ld-linux.so.3" 2>/dev/null || true
chmod -R 755 "$ROOT/bin" "$ROOT/sbin" "$ROOT/usr/bin" "$ROOT/usr/sbin" 2>/dev/null || true
# The authoritative check is executing a 32-bit armel binary in the chroot (a
# current 32-bit Pi OS image can run a 64-bit kernel with 32-bit EL0 support).
if ! chroot "$ROOT" /bin/sh -c 'exit 0' >/dev/null 2>&1; then
    die "cannot execute the 32-bit RX3 rootfs /bin/sh in the chroot (kernel lacks 32-bit EL0/CONFIG_COMPAT, or the extracted rootfs is incomplete)"
fi
echo "chroot 32-bit execution ok"
RBP_MD5=$(md5sum "$ROOT/root/pdj/rbp" | awk '{print $1}')
echo "rbp md5: $RBP_MD5"
case "$RBP_MD5" in
    4f2efcfc0c9e3f539289f863acfddcc6|3706c68f7242779d46afa09f35a39acf) ;;
    *) warn "rbp is not Pioneer v1.20 or the PrimeBox build; the shims' addresses target v1.20" ;;
esac

# ---- shims -------------------------------------------------------------------
SRC_SHIMS="$REPO_DIR/rx3-rootfs/shims"
if [ -n "$SHIMS_DIR" ]; then
    SRC_SHIMS=$SHIMS_DIR
    for n in "${SHIM_NAMES[@]}"; do
        [ -f "$SRC_SHIMS/$n.so" ] || die "--shims-dir $SHIMS_DIR is missing $n.so"
    done
else
    need_build=0
    shims_missing=0
    for n in "${SHIM_NAMES[@]}"; do
        if [ ! -f "$SRC_SHIMS/$n.so" ]; then
            need_build=1
            shims_missing=1
        elif [ "$SRC_SHIMS/$n.c" -nt "$SRC_SHIMS/$n.so" ]; then
            need_build=1
        fi
    done
    if [ "$need_build" = 1 ]; then
        log "[2/6] building shims for the RX3 rootfs glibc 2.13"
        SYSLIB=${RX3_SYSROOT_LIB:-$REPO_DIR/rx3-rootfs/sysroot-lib}
        mkdir -p "$SYSLIB"
        for l in libc.so.6 libdl.so.2 libpthread.so.0 libgcc_s.so.1; do
            got=""
            for d in "$ROOT/lib" "$ROOT/usr/lib"; do
                if [ -e "$d/$l" ]; then
                    cp -Lf "$d/$l" "$SYSLIB/$l"
                    got=1
                    break
                fi
            done
            if [ -z "$got" ]; then
                hit=$(find "$ROOT" -maxdepth 5 -name "$l" 2>/dev/null | head -1 || true)
                [ -n "$hit" ] && cp -Lf "$hit" "$SYSLIB/$l"
            fi
        done
        [ -f "$SYSLIB/libc.so.6" ] || die "cannot find libc.so.6 in $ROOT/lib"
        built=0
        if command -v arm-linux-musleabihf-gcc >/dev/null 2>&1; then
            if SYSROOT_LIB="$SYSLIB" "$SRC_SHIMS/build-shims.sh" "${SHIM_NAMES[@]}"; then built=1; fi
        fi
        if [ "$built" = 0 ] && command -v gcc >/dev/null 2>&1; then
            objdump_bin=$(command -v arm-linux-gnueabihf-objdump || command -v objdump || true)
            if [ -n "$objdump_bin" ] && SYSROOT_LIB="$SYSLIB" SHIM_OBJDUMP="$objdump_bin" \
               SHIM_CC="gcc -O2 -marm -march=armv5te -mfloat-abi=soft -fno-stack-protector -fPIC -shared -nostdlib" \
               "$SRC_SHIMS/build-shims.sh" "${SHIM_NAMES[@]}"; then
                built=1
            fi
        fi
        if [ "$built" = 0 ]; then
            if [ "$shims_missing" = 0 ]; then
                warn "shim rebuild failed; using the existing prebuilt .so files"
            else
                die "could not build shims. Build them on a PC with rx3-rootfs/shims/build-shims.sh (see docs/BUILD.md / README-RASPBERRY-PI.md) and copy the .so files into rx3-rootfs/shims/ (or pass --shims-dir DIR)."
            fi
        fi
    fi
    for n in "${SHIM_NAMES[@]}"; do
        [ -f "$SRC_SHIMS/$n.so" ] || die "missing $n.so after build"
    done
fi

# ---- chroot overlay ----------------------------------------------------------
log "[3/6] installing shims, DirectFB config and RX3 runtime files"
mkdir -p "$ROOT/usr/lib" "$ROOT/usr/etc" "$ROOT/root/wand" "$ROOT/etc" \
         "$ROOT/media/usb1" "$ROOT/media/usb2" "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" "$ROOT/tmp"
for n in "${SHIM_NAMES[@]}"; do
    install -m 755 "$SRC_SHIMS/$n.so" "$ROOT/usr/lib/$n.so"
done
install -m 644 "$SCRIPT_DIR/directfbrc" "$ROOT/usr/etc/directfbrc"
install -m 755 "$REPO_DIR/rx3-rootfs/rbp-restart.sh" "$ROOT/root/wand/rbp-restart.sh"
install -m 755 "$REPO_DIR/rx3-rootfs/usb-bridge.sh" "$ROOT/root/wand/usb-bridge.sh"
: > "$ROOT/root/wand/rpi-mode"
[ -f "$ROOT/root/wand/audioshim.mgain" ] || echo 6 > "$ROOT/root/wand/audioshim.mgain"
[ -f "$ROOT/root/wand/audioshim.hpgain" ] || echo 0 > "$ROOT/root/wand/audioshim.hpgain"

# fbshim MUST be first: it chains open/open64/ioctl/close/mmap to the next preload
# library, and touchshim-rx3 needs to see the RX3 hardware paths behind it.
echo "/usr/lib/fbshim-rpi.so /usr/lib/touchshim-rx3.so /usr/lib/knobshim-flx4.so /usr/lib/audioshim-rx3.so /usr/lib/uishim-rx3.so" > "$ROOT/etc/ld.so.preload"

# localhost must resolve (Pioneer's LocalDB socket); hostname like the Wandboard image
touch "$ROOT/etc/hosts"
grep -qE '^[[:space:]]*127\.0\.0\.1[[:space:]].*localhost' "$ROOT/etc/hosts" || echo "127.0.0.1 localhost" >> "$ROOT/etc/hosts"
grep -qE '^[[:space:]]*127\.0\.1\.1[[:space:]]' "$ROOT/etc/hosts" || echo "127.0.1.1 rx3" >> "$ROOT/etc/hosts"
echo rx3 > "$ROOT/etc/hostname"
# glibc 2.13's getmntent() reads /etc/mtab as a regular file
ln -sf /proc/mounts "$ROOT/etc/mtab"

# No Vivante G2D on a Pi: replace Pioneer's libg2d.so* with the stub (originals kept)
STUB="$ROOT/usr/lib/g2dshim-rpi.so"
while IFS= read -r f; do
    [ -n "$f" ] || continue
    [ "$(basename "$f")" = "g2dshim-rpi.so" ] && continue
    [ -f "$f.pioneer" ] || cp -a "$f" "$f.pioneer"
    cp -f "$STUB" "$f"
    echo "libg2d stub -> ${f#$ROOT}"
done < <(find "$ROOT/usr/lib" "$ROOT/lib" -maxdepth 4 -type f -name 'libg2d*.so*' 2>/dev/null)
# disable Pioneer's DirectFB Vivante graphics driver module too (directfbrc already does)
while IFS= read -r f; do
    [ -n "$f" ] || continue
    [ -f "$f.pioneer" ] || mv "$f" "$f.pioneer"
done < <(find "$ROOT/usr/lib" "$ROOT/lib" -maxdepth 5 -type f -name 'libdirectfb_gal*.so*' 2>/dev/null)

chown -R root:root "$ROOT/root/wand" "$ROOT/usr/etc" 2>/dev/null || true

# ---- host scripts, services, boot config ------------------------------------
log "[4/6] installing host scripts and systemd units"
install -m 755 "$SCRIPT_DIR/rx3-session.sh" /usr/local/sbin/rx3-session
install -m 755 "$SCRIPT_DIR/rx3-usb-daemon.py" /usr/local/sbin/rx3-usb-daemon
if [ ! -f /etc/default/rx3-rpi ]; then
    install -m 644 "$SCRIPT_DIR/rx3-rpi.conf" /etc/default/rx3-rpi
else
    echo "keeping existing /etc/default/rx3-rpi"
fi
install -m 644 "$SCRIPT_DIR/rx3-session.service" /etc/systemd/system/rx3-session.service
install -m 644 "$SCRIPT_DIR/rx3-usb.service" /etc/systemd/system/rx3-usb.service
mkdir -p /etc/modules-load.d
cat > /etc/modules-load.d/rx3-rpi.conf <<'MODULES'
snd-seq
snd-usb-audio
vfat
exfat
nls_cp437
nls_iso8859-1
nls_utf8
MODULES
for m in snd-seq vfat exfat nls_cp437 nls_iso8859-1 nls_utf8; do modprobe "$m" 2>/dev/null || true; done
mkdir -p /opt/rx3
[ -f "$REPO_DIR/README-RASPBERRY-PI.md" ] && install -m 644 "$REPO_DIR/README-RASPBERRY-PI.md" /opt/rx3/README-RASPBERRY-PI.md || true

if [ "$SKIP_BOOT" = 0 ]; then
    log "[5/6] updating boot configuration (Waveshare 1024x600 + legacy fbdev)"
    if [ -f /boot/firmware/config.txt ]; then
        BOOT=/boot/firmware
    elif [ -f /boot/config.txt ]; then
        BOOT=/boot
    else
        die "neither /boot/firmware/config.txt nor /boot/config.txt found"
    fi
    [ -f "$BOOT/cmdline.txt" ] || die "$BOOT/cmdline.txt not found"
    python3 "$SCRIPT_DIR/patch-boot-config.py" --config "$BOOT/config.txt" --cmdline "$BOOT/cmdline.txt"
else
    log "[5/6] skipping boot configuration (--skip-boot-config)"
fi

log "[6/6] enabling systemd services"
systemctl daemon-reload
systemctl enable rx3-session.service rx3-usb.service >/dev/null
# keep the console off the framebuffer; rbp owns /dev/fb0
systemctl disable --now getty@tty1.service >/dev/null 2>&1 || true
systemctl disable triggerhappy.service >/dev/null 2>&1 || true
# a desktop storage stack must not grab the USB sticks before rx3-usb mounts them
if systemctl cat udisks2.service >/dev/null 2>&1; then
    systemctl mask udisks2.service >/dev/null 2>&1 || true
    systemctl stop udisks2.service >/dev/null 2>&1 || true
fi
sync

cat <<EOF

Instalacja zakończona / installation finished.

  chroot:       $ROOT
  konfiguracja: /etc/default/rx3-rpi
  logi:         journalctl -u rx3-session -u rx3-usb -f
  pliki w chroot: $ROOT/root/wand/ i $ROOT/tmp/

Zrestartuj Raspberry Pi:  sudo reboot
Po restarcie odtwarzacz startuje automatycznie (ok. 30-60 s).
EOF
