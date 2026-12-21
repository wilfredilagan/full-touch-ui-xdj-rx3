# Notes

The non-obvious facts behind [`BUILD.md`](BUILD.md). Anything not here can be worked out from the code.

## Stack

- Pioneer's GPL kernel 3.0.101 (NXP i.MX6 BSP) + Pioneer's initramfs + v1.20 root file system + Pioneer's
  unmodified `rbp` (md5 `4f2efcfc0c9e3f539289f863acfddcc6`), started by Pioneer's `apl_start` (`aplstart=on`).
- Why not Yocto / mainline: rbp's Vivante GPU userspace (4.6.9 build 9754) only works with the identical galcore,
  which only Pioneer's kernel has.
- Boot: SPL → mainline u-boot (ATAGs, machid 4412) → uImage with Pioneer's initramfs embedded → SD root.
  u-boot and Pioneer's `fw_printenv` share one env (MMC @ 0xC0000, 8 KB).

## Wandboard QuadPlus kernel fixes (in the patch)

Pioneer's kernel predates the QuadPlus. Symptoms and fixes:

| Symptom | Fix |
|---|---|
| hangs after "VFP support" | skip busfreq / dvfs-core on 6QP (Quad-only DDR code) |
| silent serial console | enable Pioneer's console output option (bring-up only) |
| reboots every ~2 min | u-boot: no watchdog autostart (RX3 userspace never pings it) |
| wrong timer speed, GPU hangs | report the 6QP as silicon rev 2.0 (fixes clock routing) |
| GPU 2D core wedges | `galcore.powerManagement=0` in bootargs; OpenVG core not registered |
| HDMI no signal | unblank fb0 at boot; enable the PRG0 clock on 6QP; panel DDC is on I2C2 |
| HDMI-audio crash | only register HDMI audio when enabled (audio goes to the FLX4) |

## Gotchas

- Stop rbp with `kill -9` only: SIGTERM makes the RX3 userspace reboot the system.
- `isolcpus=3`: rbp pins its audio thread to CPU 3 (real-time); keep the core free.
- Display: the panel takes CVT 1280×800@60; if the HDMI link drops, the driver falls back to 720p (watchdog in
  `wandboard.initd` restores 1280×800).
- Touch: the panel's USB HID touch needs hid-multitouch; DirectFB's linux_input must be disabled (it grabs it).
- USB: Pioneer's udev rules decide USB1/USB2 by hub port (`2-1.2` = USB1, `2-1.1` = USB2). Notices go to
  `/proc/udev_*`; rbp reads `/tmp` FIFOs (bridged and debounced by `usb-bridge.sh`).
- exFAT needs `fuse.ko` built from this kernel; udev runs before it loads, so init.d re-mounts missed sticks.
- DDJ-FLX4: has its own power and only reconnects after its USB port has been off ~10 s (init.d does that via
  `hubtool` on the MEGA4). Needs a keep-alive SysEx every 200 ms.
- MEGA4 hub must have its own 5 V supply, or the touch controller drops off and wedges.
- `/tmp` is a 512 KB tmpfs on the RX3 rootfs: keep logs small.

## What the shims supply (Pioneer's rbp on non-RX3 hardware)

| Without it | Cause | Shim fix |
|---|---|---|
| no UI timers, USB never registers | `PanelComPeerLinux::postMessage` waits for a panel-ready flag | touchshim sets the flag |
| no key works | `IKeyManager` waits for the panel CPUs' first key report | touchshim clears that mask |
| "USB Error. Remove the device." | over-current GPIOs 126/204 (active low) read 0 | touchshim reads them as 1 |
| decks never play | ALSA device choice depends on the board revision in `/proc/cpuinfo` | touchshim reports revision 0x700 |
| browse drag moves once | list scroll sends one step per touch | touchshim: 2-instruction in-memory change |
| no touch / panel / codec | RX3 hardware absent | touchshim (TSC2007, panel links), audioshim (codec → FLX4) |

Addresses for all of this are `#define`s at the top of each shim (rbp v1.20).

## Raspberry Pi 3B+ (Route B chroot)

- No Vivante GPU: DirectFB software (`system=fbdev`, `no-hardware`, no `gal`, no `linux_input`); CPU load
  is higher than on the Wandboard and the Pi 3B+ has 1 GB RAM.
- rbp is hard-wired to a 1280×800 16-bit framebuffer; the Waveshare 7" HDMI LCD (C) (SKU 11199,
  1024×600 IPS, USB-HID capacitive touch) is driven natively at 1024×600 (legacy: `hdmi_cvt=1024 600
  60 6 0 0 0`/`framebuffer_*`; KMS/Bookworm: `video=HDMI-A-1:1024x600@60`). `fbshim-rpi` gives rbp a
  virtual 1280×800 `/dev/fb0` and scales every frame in software to the real framebuffer (any mode,
  16/24/32 bpp), so DirectFB never runs `FBIOPUT_VSCREENINFO`/`FBIOPAN_DISPLAY` on `vc4drmfb` or legacy
  `fbdev`. It must be first in `/etc/ld.so.preload`; it chains open/ioctl/close/mmap to `touchshim-rx3`.
- A current 32-bit Pi OS image may run a 64-bit (aarch64) kernel with 32-bit EL0; the chroot's armel
  binaries and own loader still work. The installer tests `chroot $ROOT /bin/sh -c true` rather than
  judging `uname -m`.
- `libg2d` from Pioneer's rootfs is replaced by `g2dshim-rpi` (returns errors; rbp falls back for album
  art), and `/dev/mem` is blocked with the `mmap(MAP_SHARED, fd=-1)` fix from Route B.
- USB sticks: no Pioneer kernel `/proc/udev_usb*`; `rx3-usb-daemon` mounts FAT32/exFAT sticks under
  `/opt/rx3/rootfs/media/usb{1,2}/<dev>` (mapped from Pi hub ports, default `1-1.1`/`1-1.2`), accepts
  only sticks with `PIONEER/rekordbox/export.pdb`, sends `umount` then `mount` to the chroot
  `/tmp/udev_*` FIFOs and re-notifies until rbp's fd shows `export.pdb` open. It never writes to
  `udev_usbctn*`. `/etc/mtab` → `/proc/mounts`; `snd-seq` and vfat/exFAT nls modules are loaded on the
  Pi at install and session start. `rbp-restart.sh` on the Pi only kills rbp; `rx3-session` restarts it.
- Touch: `touchshim-rx3` reads the panel's evdev (hid-multitouch), auto-uses its ABS range, and in
  `TSC_RPI=1` mode uses zero calibration offsets; swap/invert/offsets are tunable in
  `/etc/default/rx3-rpi`. See [`README-RASPBERRY-PI.md`](../README-RASPBERRY-PI.md).

## On-screen buttons (uishim)

rbp draws with DirectFB and presents each frame with the primary surface's `Flip`. uishim wraps that one function
pointer and draws its buttons into the back buffer just before the real `Flip`, so they are part of every frame
(no overlay, no flicker). The current screen comes from rbp's `browseMode` (1 deck, 2 timer, 3 browse,
4 tag list, 5 INFO, 7 utility, 10 shortcut, 12 source, 13 playlist, 14 search); touches are offered to uishim
first by touchshim and only reach rbp if no button claims them. Taps send RX3 key codes through knobshim.
