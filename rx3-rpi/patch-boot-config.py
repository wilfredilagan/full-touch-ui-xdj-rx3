#!/usr/bin/env python3
"""Idempotently add the rx3-rpi settings to Raspberry Pi config.txt and cmdline.txt.

- replaces the marked block # >>> rx3-rpi >>> ... # <<< rx3-rpi <<<
  (works with both legacy firmware fbdev and KMS vc4-drm fbdev)
- leaves existing dtoverlay lines (including vc4-kms-v3d) untouched
- appends/replaces the cmdline tokens from rx3-rpi/cmdline.txt (single line)
- keeps a one-time backup <file>.rx3-bak of each boot file
"""
import argparse
import os
import re
import shutil
import sys

BEGIN = "# >>> rx3-rpi >>>"
END = "# <<< rx3-rpi <<<"


def backup_once(path):
    bak = path + ".rx3-bak"
    if os.path.exists(path) and not os.path.exists(bak):
        shutil.copy2(path, bak)


def patch_config(text, block):
    lines = text.splitlines()
    # drop an earlier marker block
    cleaned = []
    inside = False
    for line in lines:
        if line.strip() == BEGIN:
            inside = True
            continue
        if inside:
            if line.strip() == END:
                inside = False
            continue
        cleaned.append(line)
    while cleaned and not cleaned[-1].strip():
        cleaned.pop()
    block = block.strip("\n")
    if not re.search(r"^\[all\]\s*$", block, re.MULTILINE):
        block = "[all]\n" + block
    cleaned.extend(["", BEGIN, block, END])
    return "\n".join(cleaned) + "\n"


def patch_cmdline(text, extra):
    managed = [t for t in extra.split() if t]
    keys = {t.split("=", 1)[0] for t in managed}
    tokens = []
    for tok in text.split():
        key = tok.split("=", 1)[0]
        if key in keys or tok in managed:
            continue
        tokens.append(tok)
    for tok in managed:
        if tok not in tokens:
            tokens.append(tok)
    return " ".join(tokens) + "\n"


def main(argv=None):
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--config", required=True, help="Raspberry Pi config.txt")
    ap.add_argument("--cmdline", required=True, help="Raspberry Pi cmdline.txt")
    ap.add_argument("--config-block", default=os.path.join(here, "config.txt"))
    ap.add_argument("--cmdline-extra", default=os.path.join(here, "cmdline.txt"))
    args = ap.parse_args(argv)

    with open(args.config_block, "r", encoding="utf-8") as fh:
        block = fh.read()
    with open(args.cmdline_extra, "r", encoding="utf-8") as fh:
        extra = fh.read()

    with open(args.config, "r", encoding="utf-8", errors="replace") as fh:
        cfg = fh.read()
    with open(args.cmdline, "r", encoding="utf-8", errors="replace") as fh:
        cmd = fh.read()

    backup_once(args.config)
    backup_once(args.cmdline)
    new_cfg = patch_config(cfg, block)
    new_cmd = patch_cmdline(cmd, extra)
    with open(args.config, "w", encoding="utf-8") as fh:
        fh.write(new_cfg)
    with open(args.cmdline, "w", encoding="utf-8") as fh:
        fh.write(new_cmd)
    print("updated %s and %s" % (args.config, args.cmdline))
    return 0


if __name__ == "__main__":
    sys.exit(main())
