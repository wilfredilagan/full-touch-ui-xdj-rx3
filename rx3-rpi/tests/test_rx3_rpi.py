import importlib.util
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
RPI_DIR = os.path.dirname(HERE)


def load_module(name, filename):
    path = os.path.join(RPI_DIR, filename)
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


patch = load_module("patch_boot_config", "patch-boot-config.py")
usb = load_module("rx3_usb_daemon", "rx3-usb-daemon.py")


class TestPatchBootConfig(unittest.TestCase):
    def setUp(self):
        with open(os.path.join(RPI_DIR, "config.txt"), encoding="utf-8") as f:
            self.block = f.read()
        with open(os.path.join(RPI_DIR, "cmdline.txt"), encoding="utf-8") as f:
            self.extra = f.read()

    def test_config_keeps_kms_and_appends_all(self):
        src = "dtparam=audio=on\ndtoverlay=vc4-kms-v3d\n[pi4]\nmax_framebuffers=2\n"
        out = patch.patch_config(src, self.block)
        self.assertIn("\ndtoverlay=vc4-kms-v3d\n", out)
        self.assertIn(patch.BEGIN, out)
        self.assertIn("[all]", out)
        self.assertIn("framebuffer_width=1024", out)
        self.assertIn("hdmi_cvt=1024 600 60 6 0 0 0", out)
        # block sits after the [pi4] section so [all] applies to a Pi 3B+
        self.assertLess(out.index("[pi4]"), out.index(patch.BEGIN))

    def test_config_idempotent(self):
        once = patch.patch_config("dtparam=audio=on\n", self.block)
        twice = patch.patch_config(once, self.block)
        self.assertEqual(once, twice)
        self.assertEqual(twice.count(patch.BEGIN), 1)

    def test_cmdline_adds_and_dedupes(self):
        src = "console=serial0,115200 console=tty1 root=/dev/mmcblk0p2 rootwait isolcpus=2\n"
        out = patch.patch_cmdline(src, self.extra)
        self.assertEqual(out.count("\n"), 1)
        self.assertIn("root=/dev/mmcblk0p2", out)
        self.assertIn("isolcpus=3", out)
        self.assertNotIn("isolcpus=2", out)
        self.assertIn("consoleblank=0", out)
        self.assertIn("usbcore.autosuspend=-1", out)
        self.assertIn("video=HDMI-A-1:1024x600@60", out)
        self.assertEqual(out, patch.patch_cmdline(out, self.extra))


class TestUsbHelpers(unittest.TestCase):
    def test_usb_port_of_pi_path(self):
        path = "/sys/devices/platform/soc/3f980000.usb/usb1/1-1/1-1.2/1-1.2:1.0/host0/target0:0:0/0:0:0:0/block/sda/sda1"
        self.assertEqual(usb.usb_port_of(path), "1-1.2")

    def test_usb_port_of_root_hub_port(self):
        self.assertEqual(usb.usb_port_of("/sys/devices/platform/soc/usb1/1-1/1-1.4/block/sdb/sdb1"), "1-1.4")

    def test_decode_mount_path(self):
        self.assertEqual(usb.decode_mount_path("/media/usb1/a\\040b"), "/media/usb1/a b")


if __name__ == "__main__":
    unittest.main()
