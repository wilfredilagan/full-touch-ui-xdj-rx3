#!/usr/bin/env python3
"""rx3-usb-daemon — USB stick bridge for the Raspberry Pi 3B+ RX3 chroot port.

Replaces Pioneer's kernel /proc/udev_usb{1,2} queues and the RX3 udev rules on the Pi:
watches USB mass-storage partitions, maps the physical LAN9514 USB port to RX3 slot
USB1/USB2, mounts FAT32/exFAT sticks under <root>/media/<slot>/<dev> and announces
"mount /media/<slot>/<dev>" / "umount ..." to rbp through the chroot's /tmp/udev_* FIFOs.

Slot -> port mapping comes from /etc/default/rx3-rpi:
  RX3_USB1_PORT=1-1.1   (default: hub port 1)
  RX3_USB2_PORT=1-1.2   (default: hub port 2)
An empty value disables that slot.
"""
import errno
import glob
import logging
import os
import queue
import re
import signal
import subprocess
import sys
import threading
import time

CONF_FILE = "/etc/default/rx3-rpi"
PORT_RE = re.compile(r"^\d+-\d+(?:\.\d+)*$")
SUPPORTED_FS = {"vfat", "exfat"}
SETTLE_SECONDS = 2.5
RENOTIFY_SECONDS = 8.0
RENOTIFY_MAX = 15

log = logging.getLogger("rx3-usb")


def load_conf(path=CONF_FILE):
    """Load KEY=value lines for variables not already in the environment."""
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            for raw in fh:
                line = raw.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                key, val = line.split("=", 1)
                key = key.strip()
                val = val.split(" #", 1)[0].strip()
                if len(val) >= 2 and val[0] in "'\"" and val[-1] == val[0]:
                    val = val[1:-1]
                if key and key not in os.environ:
                    os.environ[key] = val
    except FileNotFoundError:
        pass
    except OSError as exc:
        log.warning("cannot read %s: %s", path, exc)


def usb_port_of(sysfs_path):
    """Deepest USB device token in a sysfs path, e.g. .../usb1/1-1/1-1.2/... -> 1-1.2."""
    parts = os.path.realpath(sysfs_path).split("/")
    hits = [p for p in parts if PORT_RE.match(p)]
    return hits[-1] if hits else ""


def decode_mount_path(text):
    return re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), text)


def mounted_paths():
    out = set()
    try:
        with open("/proc/mounts", "r", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                fields = line.split()
                if len(fields) >= 2:
                    out.add(decode_mount_path(fields[1]))
    except OSError:
        pass
    return out


def run_cmd(cmd, timeout=30):
    try:
        return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              text=True, timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as exc:
        log.warning("command failed: %s (%s)", " ".join(cmd), exc)
        return None


def fs_type(dev):
    res = run_cmd(["blkid", "-p", "-s", "TYPE", "-o", "value", dev], timeout=10)
    if res and res.returncode == 0:
        return res.stdout.strip().lower()
    return ""


class FifoSlot:
    """Ordered non-blocking writer to the chroot /tmp/udev_<slot> FIFO."""

    def __init__(self, name, root, stop_event):
        self.name = name
        self.path = os.path.join(root, "tmp", "udev_" + name)
        self.stop_event = stop_event
        self.items = queue.Queue()
        self.thread = threading.Thread(target=self._run, name="fifo-" + name, daemon=True)
        self.thread.start()

    def send(self, msg):
        self.items.put(msg)

    def _run(self):
        warned = False
        while not self.stop_event.is_set():
            try:
                msg = self.items.get(timeout=0.5)
            except queue.Empty:
                continue
            data = msg.encode("utf-8")
            while not self.stop_event.is_set():
                try:
                    fd = os.open(self.path, os.O_WRONLY | os.O_NONBLOCK)
                except OSError as exc:
                    if exc.errno in (errno.ENXIO, errno.ENOENT):
                        if not warned:
                            log.info("%s: waiting for rbp to read %s", self.name, self.path)
                            warned = True
                        time.sleep(0.1)
                        continue
                    log.warning("%s: cannot open %s: %s", self.name, self.path, exc)
                    break
                done = False
                try:
                    off = 0
                    while off < len(data):
                        try:
                            off += os.write(fd, data[off:])
                        except InterruptedError:
                            continue
                        except OSError as exc:
                            if exc.errno == errno.EAGAIN:
                                time.sleep(0.05)
                                continue
                            if exc.errno == errno.EPIPE:
                                break       # reader went away: reopen and retry
                            raise
                    else:
                        done = True
                finally:
                    try:
                        os.close(fd)
                    except OSError:
                        pass
                if done:
                    warned = False
                    log.info("%s: -> %s", self.name, msg)
                    break


class UsbDaemon:
    def __init__(self):
        load_conf()
        self.root = os.environ.get("RX3_ROOT", "/opt/rx3/rootfs").rstrip("/")
        self.port_map = {}
        for slot, var in (("usb1", "RX3_USB1_PORT"), ("usb2", "RX3_USB2_PORT")):
            port = os.environ.get(var, "").strip()
            if port:
                self.port_map[port] = slot
        self.stop_event = threading.Event()
        self.senders = {n: FifoSlot(n, self.root, self.stop_event) for n in ("usb1", "usb2")}
        self.known = {}          # dev name (sda1) -> dict
        self.ignored = set()     # dev names currently present but not to be mounted
        self.failures = {}       # dev name -> consecutive mount failures
        self.warned_ports = set()
        self.announced = {"usb1": None, "usb2": None}
        self.rbp_pid = self.find_rbp_pid()

    def slot_for_port(self, port):
        return self.port_map.get(port)

    @staticmethod
    def find_rbp_pid():
        for entry in os.listdir("/proc"):
            if not entry.isdigit():
                continue
            try:
                with open("/proc/%s/comm" % entry, "r", encoding="utf-8", errors="replace") as fh:
                    if fh.read().strip() == "rbp":
                        return int(entry)
            except OSError:
                continue
        return None

    def slot_export_open(self, slot, name):
        """True once rbp has the slot's rekordbox export.pdb open (DeviceSQL up)."""
        needle = "/media/%s/%s/" % (slot, name)
        pid = self.rbp_pid
        if not pid:
            return False
        fd_dir = "/proc/%d/fd" % pid
        try:
            fds = os.listdir(fd_dir)
        except OSError:
            return False
        for fd in fds:
            try:
                target = os.readlink(os.path.join(fd_dir, fd))
            except OSError:
                continue
            if needle in target and target.endswith("export.pdb"):
                return True
        return False

    def notify(self, slot, chroot_path):
        # umount first resets rbp's PathDecider so the mount is a fresh attach
        self.send(slot, "umount " + chroot_path)
        self.send(slot, "mount " + chroot_path)
        self.announced[slot] = chroot_path

    def send(self, slot, msg):
        self.senders[slot].send(msg)

    def post_mount(self, chroot_path):
        pdj = os.path.join(self.root, "root", "pdj")
        for script, args in (("write_serialnum.sh", ["0"]), ("decrypt_autoexec.sh", [])):
            path = os.path.join(pdj, script)
            if not os.access(path, os.X_OK):
                continue
            quoted = " ".join(args)
            cmd = f'cd /root/pdj && ./{script} "$1" {quoted}'.rstrip()
            res = run_cmd(["chroot", self.root, "/bin/sh", "-c", cmd, "sh", chroot_path], timeout=20)
            if res and res.returncode != 0:
                log.debug("%s %s exited %d: %s", script, chroot_path, res.returncode,
                          res.stderr.strip()[:200])

    def mount_partition(self, dev, host_path, fstype):
        os.makedirs(host_path, exist_ok=True)
        attempts = []
        if fstype == "vfat":
            rx3_opts = "rw,noatime,flush,shortname=mixed,dmask=000,fmask=000,usefree"
            attempts.append(["mount", "-t", "vfat", "-o", rx3_opts + ",utf8=1", dev, host_path])
            attempts.append(["mount", "-t", "vfat", "-o", rx3_opts, dev, host_path])
            attempts.append(["mount", "-t", "vfat", "-o", "rw,noatime", dev, host_path])
        elif fstype == "exfat":
            attempts.append(["mount", "-t", "exfat", "-o",
                             "rw,noatime,uid=0,gid=0,umask=000,iocharset=utf8", dev, host_path])
            attempts.append(["mount", "-t", "exfat", "-o",
                             "rw,noatime,uid=0,gid=0,umask=000", dev, host_path])
            attempts.append(["mount.exfat-fuse", "-o",
                             "rw,noatime,uid=0,gid=0,umask=000", dev, host_path])
        for cmd in attempts:
            res = run_cmd(cmd, timeout=30)
            if res and res.returncode == 0:
                return True
            if res:
                log.warning("mount failed: %s: %s", " ".join(cmd), res.stderr.strip()[:200])
        return False

    def unmount_path(self, host_path):
        for _ in range(5):
            if host_path not in mounted_paths():
                return True
            res = run_cmd(["umount", host_path], timeout=15)
            if res and res.returncode == 0:
                return True
            time.sleep(0.5)
        res = run_cmd(["umount", "-l", host_path], timeout=15)
        return bool(res and res.returncode == 0)

    def scan(self):
        entries = []
        for sysdir in sorted(glob.glob("/sys/class/block/sd*")):
            name = os.path.basename(sysdir)
            is_part = os.path.exists(os.path.join(sysdir, "partition"))
            try:
                with open(os.path.join(sysdir, "size"), "r") as sfh:
                    size_sectors = int(sfh.read().strip() or "0")
            except (OSError, ValueError):
                size_sectors = 0
            if size_sectors <= 0:
                continue
            entries.append((name, sysdir, is_part))
        # A superfloppy (filesystem directly on /dev/sda, no partition table) is
        # accepted; a disk that has partitions is represented by its partitions only.
        whole_with_parts = set()
        for name, _sysdir, is_part in entries:
            if not is_part and any(o != name and o.startswith(name) for o, _s, _p in entries):
                whole_with_parts.add(name)
        present = {}
        for name, sysdir, is_part in entries:
            if not is_part and name in whole_with_parts:
                continue
            port = usb_port_of(sysdir)
            slot = self.slot_for_port(port)
            if not slot:
                key = port or name
                if key not in self.warned_ports:
                    log.info("ignoring /dev/%s on unmapped USB port %r (see RX3_USB*_PORT)", name, port or "?")
                    self.warned_ports.add(key)
                continue
            present[name] = (slot, port)
        return present

    def tick(self):
        now = time.time()
        current_pid = self.find_rbp_pid()
        if current_pid != self.rbp_pid:
            self.rbp_pid = current_pid
            for info in self.known.values():
                info["witness"] = False
                info["notify_count"] = 0
                info["next_notify"] = now + 2.0
            if current_pid:
                log.info("rbp started (pid %d), will re-notify live sticks", current_pid)

        present = self.scan()
        present_names = set(present.keys())

        for name in list(self.ignored):
            if name not in present_names:
                self.ignored.discard(name)
                self.failures.pop(name, None)

        # disappearances first
        for name in list(self.known.keys()):
            if name in present_names:
                continue
            info = self.known.pop(name)
            slot = info["slot"]
            if info["host_path"] in mounted_paths():
                self.unmount_path(info["host_path"])
            if self.announced.get(slot) == info["chroot_path"]:
                self.send(slot, "umount " + info["chroot_path"])
                self.announced[slot] = None
            self.ignored.discard(name)
            self.failures.pop(name, None)
            log.info("%s removed (%s)", name, slot)

        for name, (slot, _port) in present.items():
            if name in self.ignored:
                continue
            host_path = os.path.join(self.root, "media", slot, name)
            chroot_path = "/media/%s/%s" % (slot, name)
            info = self.known.get(name)
            if info is None:
                dev = "/dev/" + name
                if not os.path.exists(dev):
                    continue
                fst = fs_type(dev)
                if fst not in SUPPORTED_FS:
                    log.info("%s: unsupported filesystem %r (need FAT32/exFAT)", name, fst or "?")
                    self.ignored.add(name)
                    continue
                already = host_path in mounted_paths()
                if not already and not self.mount_partition(dev, host_path, fst):
                    self.failures[name] = self.failures.get(name, 0) + 1
                    if self.failures[name] >= 3:
                        log.error("%s: mount failed 3 times, ignoring until replug", name)
                        self.ignored.add(name)
                    continue
                self.failures.pop(name, None)
                export_file = os.path.join(host_path, "PIONEER", "rekordbox", "export.pdb")
                if not os.path.isfile(export_file):
                    log.info("%s: no PIONEER/rekordbox/export.pdb, not a rekordbox stick; unmounting", name)
                    self.unmount_path(host_path)
                    self.ignored.add(name)
                    continue
                if not already:
                    self.post_mount(chroot_path)
                self.known[name] = {
                    "slot": slot, "host_path": host_path, "chroot_path": chroot_path,
                    "fstype": fst, "announced": False, "witness": False,
                    "notify_count": 0, "next_notify": 0.0,
                    "due": now + (0.2 if already else SETTLE_SECONDS),
                }
                log.info("%s (%s) mounted at %s", name, fst, chroot_path)
                continue

            if info["host_path"] not in mounted_paths():
                if self.announced.get(slot) == chroot_path:
                    self.send(slot, "umount " + chroot_path)
                    self.announced[slot] = None
                del self.known[name]
                self.ignored.add(name)
                log.info("%s unmounted (ejected), waiting for removal", name)
                continue

            if not info["announced"]:
                if now >= info["due"] and name in present_names:
                    old = self.announced.get(slot)
                    if old and old != chroot_path:
                        self.send(slot, "umount " + old)
                    self.notify(slot, chroot_path)
                    info["announced"] = True
                    info["notify_count"] = 1
                    info["next_notify"] = now + RENOTIFY_SECONDS
                continue

            if info.get("witness"):
                continue
            if self.slot_export_open(slot, name):
                info["witness"] = True
                log.info("%s: rbp opened export.pdb (%s ready)", name, slot)
                continue
            if now >= info["next_notify"] and info["notify_count"] < RENOTIFY_MAX:
                # rbp's DeviceSQL takes seconds to come up and drops early FIFO
                # notices; re-send umount+mount until its fd shows export.pdb.
                self.notify(slot, chroot_path)
                info["notify_count"] += 1
                info["next_notify"] = now + RENOTIFY_SECONDS
                log.debug("%s: re-notified %s (%d/%d)", name, slot,
                          info["notify_count"], RENOTIFY_MAX)

    def run(self):
        log.info("root=%s USB1_PORT=%s USB2_PORT=%s", self.root,
                 os.environ.get("RX3_USB1_PORT", ""), os.environ.get("RX3_USB2_PORT", ""))
        if not self.port_map:
            log.warning("no USB port mapping configured; sticks will be ignored")
        # rx3-session mounts the chroot tmpfs and creates the FIFOs; wait for it so
        # post-mount scripts and chroot access (e.g. /bin/sh, /dev/null) are ready.
        fifo1 = os.path.join(self.root, "tmp", "udev_usb1")
        waited = 0
        while not self.stop_event.is_set() and not os.path.exists(fifo1) and waited < 120:
            if waited == 0:
                log.info("waiting for %s", fifo1)
            self.stop_event.wait(0.5)
            waited += 1
        while not self.stop_event.is_set():
            try:
                self.tick()
            except Exception as exc:  # keep the service alive
                log.exception("tick failed: %s", exc)
            self.stop_event.wait(1.0)
        log.info("stopping")

    def stop(self, *_args):
        self.stop_event.set()


def main():
    logging.basicConfig(level=logging.INFO,
                        format="%(asctime)s rx3-usb: %(message)s",
                        datefmt="%Y-%m-%d %H:%M:%S")
    daemon = UsbDaemon()
    signal.signal(signal.SIGTERM, daemon.stop)
    signal.signal(signal.SIGINT, daemon.stop)
    daemon.run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
