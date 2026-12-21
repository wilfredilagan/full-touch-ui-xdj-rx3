#!/bin/sh
# /usr/local/sbin/rx3-session — runs Pioneer's rbp on a Raspberry Pi 3B+ from the
# RX3 root file system as a chroot (docs/PORTING.md route B, no GPU acceleration).
# Started by rx3-session.service. Keeps rbp supervised (kill -9 / restart-Button
# restarts it) and re-announces mounted USB sticks like Pioneer's apl_start.
set -u

CONF=${RX3_CONF:-/etc/default/rx3-rpi}
# shellcheck disable=SC1090
[ -f "$CONF" ] && . "$CONF"
ROOT=${RX3_ROOT:-/opt/rx3/rootfs}
WAND="$ROOT/root/wand"
EDB_PID=""

log() { printf '%s rx3-session: %s\n' "$(date '+%Y-%m-%d %H:%M:%S' 2>/dev/null || echo '-')" "$*"; }
die() { log "ERROR: $*"; exit 1; }

[ -d "$ROOT" ] || die "rootfs $ROOT missing (run rx3-rpi/install.sh first)"
[ -x "$ROOT/root/pdj/rbp" ] || die "$ROOT/root/pdj/rbp missing"
mkdir -p "$ROOT/dev" "$ROOT/proc" "$ROOT/sys" "$ROOT/tmp" \
         "$ROOT/media/usb1" "$ROOT/media/usb2" "$WAND" || die "mkdir failed"

log "rootfs $ROOT"

# Modules that were built into Pioneer's RX3 kernel: snd-seq is needed by ALSA
# sequencer users, and the FAT/exFAT nls helpers turn mount EINVALs into working sticks.
for m in snd-seq snd-usb-audio vfat exfat nls_cp437 nls_iso8859-1 nls_utf8; do
    modprobe "$m" 2>/dev/null || true
done

# wait for the fbdev device (legacy bcm2708_fb or KMS vc4drmfb)
for _fb in $(seq 1 60); do [ -e /dev/fb0 ] && break; sleep 0.5; done

# ---- bind mounts and RX3 device stand-ins ------------------------------------
if ! mountpoint -q "$ROOT/proc"; then
    mount -t proc proc "$ROOT/proc" || log "WARN: cannot mount /proc"
fi
if ! mountpoint -q "$ROOT/sys"; then
    mount --bind /sys "$ROOT/sys" || log "WARN: cannot bind /sys"
    mount -o remount,ro,bind "$ROOT/sys" 2>/dev/null || true
fi

if ! mountpoint -q "$ROOT/dev"; then
    mount -t tmpfs -o mode=755,size=16M tmpfs "$ROOT/dev" || die "cannot mount chroot /dev"
    mkdir -p "$ROOT/dev/pts" "$ROOT/dev/shm" "$ROOT/dev/input" "$ROOT/dev/snd"
    for d in null zero full random urandom tty console; do
        if [ -e "/dev/$d" ]; then
            : > "$ROOT/dev/$d"
            chmod 666 "$ROOT/dev/$d" 2>/dev/null || true
            mount --bind "/dev/$d" "$ROOT/dev/$d" 2>/dev/null || rm -f "$ROOT/dev/$d"
        fi
    done
    [ -d /dev/pts ] && mount --bind /dev/pts "$ROOT/dev/pts" 2>/dev/null || true
    ln -sf pts/ptmx "$ROOT/dev/ptmx" 2>/dev/null || true
    if [ -e /dev/fb0 ]; then
        : > "$ROOT/dev/fb0"
        mount --bind /dev/fb0 "$ROOT/dev/fb0" || log "WARN: cannot bind /dev/fb0"
    else
        log "WARN: /dev/fb0 not present (legacy fbdev / config.txt not active?)"
    fi
    [ -d /dev/input ] && mount --bind /dev/input "$ROOT/dev/input" 2>/dev/null || true
    [ -d /dev/snd ] && mount --bind /dev/snd "$ROOT/dev/snd" 2>/dev/null || true
    if [ -d /dev/bus ]; then mkdir -p "$ROOT/dev/bus"; mount --bind /dev/bus "$ROOT/dev/bus" 2>/dev/null || true; fi
    mount -t tmpfs -o mode=1777,size=64M tmpfs "$ROOT/dev/shm" 2>/dev/null || true
    # rbp's non-RX3 stand-in nodes (docs/PORTING.md route B, as refined by the Pi ports):
    # polled SPI/hid links are FIFOs, ioctl-only devices are regular files.
    : > "$ROOT/dev/printkdrv0"; chmod 666 "$ROOT/dev/printkdrv0"
    : > "$ROOT/dev/tsc2007_2-0048"; chmod 666 "$ROOT/dev/tsc2007_2-0048"
    : > "$ROOT/dev/gpiodrv"; chmod 666 "$ROOT/dev/gpiodrv"
    for f in subucom_spi1.0 subucom_spi2.0 subucom_spi_rdy3.0 subucom_spi_rdy4.0 hidg0; do
        rm -f "$ROOT/dev/$f"
        mkfifo -m 666 "$ROOT/dev/$f" 2>/dev/null || true
    done
    rm -f "$ROOT/dev/paudiog0"
fi

if ! mountpoint -q "$ROOT/tmp"; then
    mount -t tmpfs -o mode=1777,size=64M tmpfs "$ROOT/tmp" || die "cannot mount chroot /tmp"
fi
chmod 1777 "$ROOT/tmp" 2>/dev/null || true
for n in usb1 usb2 usbctn1 usbctn2; do
    [ -p "$ROOT/tmp/udev_$n" ] || { rm -f "$ROOT/tmp/udev_$n"; mkfifo -m 666 "$ROOT/tmp/udev_$n"; }
done

# ---- take the framebuffer away from the kernel console ------------------------
for v in /sys/class/vtconsole/vtcon*; do
    [ -r "$v/name" ] || continue
    if grep -qi 'frame buffer' "$v/name" 2>/dev/null; then
        echo 0 > "$v/bind" 2>/dev/null || true
    fi
done
[ -w /sys/class/graphics/fb0/blank ] && echo 0 > /sys/class/graphics/fb0/blank 2>/dev/null || true
[ -w /sys/class/graphics/fbcon/cursor_blink ] && echo 0 > /sys/class/graphics/fbcon/cursor_blink 2>/dev/null || true

# ---- environment passed into the chroot --------------------------------------
export TSC_RPI=1
export TSC_OFF_X="${TSC_OFF_X:-0}"
export TSC_OFF_Y="${TSC_OFF_Y:-0}"
export TSC_SWAP_XY="${TSC_SWAP_XY:-0}"
export TSC_INVERT_X="${TSC_INVERT_X:-0}"
export TSC_INVERT_Y="${TSC_INVERT_Y:-0}"
for var in TSC_RAW_XMIN TSC_RAW_XMAX TSC_RAW_YMIN TSC_RAW_YMAX TSC_EVDEV TSC_TOUCH_NAME TSC_LOG; do
    eval "val=\${$var:-}"
    [ -n "$val" ] && export "$var=$val"
done
export FBSHIM_SCALE_MS="${FBSHIM_SCALE_MS:-40}"
export FBSHIM_VSYNC_MS="${FBSHIM_VSYNC_MS:-16}"
export FBSHIM_FILTER="${FBSHIM_FILTER:-nearest}"
export FBSHIM_LOG="${FBSHIM_LOG:-0}"
export AUDIO_CPU="${AUDIO_CPU:-3}"
export AUDIO_DEV="${AUDIO_DEV:-hw:DDJFLX4,0}"
export EDB_BIN=/usr/bin
export HOME=/root

send_fifo() { # slot message
    timeout 30 sh -c 'printf "%s" "$2" > "$1"' sh "$ROOT/tmp/udev_$1" "$2" 2>/dev/null || true
}

reannounce() {
    # Sticks mounted by rx3-usb-daemon show up in /proc/mounts as host paths
    # ending in /media/usb1/<dev>; rbp expects the chroot path in the FIFO.
    for n in usb1 usb2; do
        grep -o "/media/$n/[^ ]*" /proc/mounts 2>/dev/null | sort -u | while IFS= read -r d; do
            [ -n "$d" ] || continue
            send_fifo "$n" "umount $d"
            send_fifo "$n" "mount $d"
            log "announced $d"
        done
    done
    if grep -q '/media/usb1/' /proc/mounts 2>/dev/null; then
        det=""
        for i in $(seq 1 45); do
            p=$(pidof rbp 2>/dev/null | awk '{print $1}')
            [ -n "$p" ] || break
            det=$(dd if="/proc/$p/mem" bs=4 skip=$((0x03256888 / 4)) count=1 2>/dev/null | od -An -tu4 2>/dev/null | tr -d ' ')
            [ "$det" = "2" ] && break
            sleep 2
        done
        if [ "$det" = "2" ]; then
            printf '0x0209 9 1\n' > "$ROOT/tmp/flx4-inject"
            log "USB1 registered, selected"
        else
            log "USB1 still not registered"
        fi
    fi
}

cleanup() {
    [ -n "$EDB_PID" ] && kill "$EDB_PID" 2>/dev/null || true
    [ -n "${ANN_PID:-}" ] && kill "$ANN_PID" 2>/dev/null || true
}
trap 'cleanup; exit 0' TERM INT
trap cleanup EXIT

EDB_MISSING=0
start_edb() {
    edb=""
    for cand in /usr/bin/edb_streamd /usr/sbin/edb_streamd /root/pdj/edb_streamd; do
        if [ -x "$ROOT$cand" ]; then edb=$cand; break; fi
    done
    if [ -z "$edb" ]; then
        [ "$EDB_MISSING" = 0 ] && log "WARN: edb_streamd not found in rootfs (continuing)"
        EDB_MISSING=1
        return 0
    fi
    if [ -n "$EDB_PID" ] && kill -0 "$EDB_PID" 2>/dev/null; then return 0; fi
    if pidof edb_streamd >/dev/null 2>&1; then return 0; fi
    log "starting edb_streamd"
    chroot "$ROOT" /bin/sh -c "cd /root/pdj && exec $edb" >>"$WAND/edb.log" 2>&1 &
    EDB_PID=$!
}

log "session start"
start_edb

while :; do
    rm -f "$ROOT/tmp/guard_LocalDBServer" "$ROOT/tmp/req_LocalDBServer"
    start_edb
    # keep the log from filling the rootfs forever
    if [ -f "$WAND/rbp.log" ] && [ "$(wc -c < "$WAND/rbp.log" 2>/dev/null || echo 0)" -gt 4194304 ]; then
        mv -f "$WAND/rbp.log" "$WAND/rbp.log.1" 2>/dev/null || true
    fi
    log "starting rbp"
    chroot "$ROOT" /bin/sh -c 'cd /root/pdj && exec /root/pdj/rbp -r' >>"$WAND/rbp.log" 2>&1 &
    RB_PID=$!
    ( sleep 20; reannounce ) &
    ANN_PID=$!
    wait "$RB_PID"
    RC=$?
    kill "$ANN_PID" 2>/dev/null || true
    ANN_PID=""
    log "rbp exited ($RC), restarting in 3 s"
    sleep 3
done
