#!/bin/bash
# Build RX3 shims against the RX3 v1.20 rootfs glibc 2.13 and verify every import resolves there.
# Defaults to the musl cross compiler used on the PC; override for a native build on the Pi:
#   SHIM_CC="gcc -O2 -marm -march=armv5te -mfloat-abi=soft -fno-stack-protector -fPIC -shared -nostdlib" \
#   SHIM_OBJDUMP=arm-linux-gnueabihf-objdump SYSROOT_LIB=/opt/rx3/sysroot-lib \
#     ./build-shims.sh touchshim-rx3 knobshim-flx4 audioshim-rx3 uishim-rx3 fbshim-rpi g2dshim-rpi
set -e
cd "$(dirname "$0")"
LIB=${SYSROOT_LIB:-../sysroot-lib}
if [ -n "${SHIM_CC:-}" ]; then
  read -r -a CC_ARR <<< "$SHIM_CC"
else
  CC_ARR=(arm-linux-musleabihf-gcc -O2 -march=armv5t -mfloat-abi=soft -fno-stack-protector -fPIC -shared -nostdlib)
fi
OBJDUMP=${SHIM_OBJDUMP:-arm-linux-musleabihf-objdump}
LIBS="-L$LIB -Wl,-l:libc.so.6 -Wl,-l:libdl.so.2 -Wl,-l:libpthread.so.0 -Wl,-l:libgcc_s.so.1 -Wl,-rpath-link,$LIB"
for n in ${@:-touchshim-rx3}; do
  "${CC_ARR[@]}" -Wall -o "$n.so" "$n.c" $LIBS
  for s in $("$OBJDUMP" -T "$n.so" | awk '/\*UND\*/ && !/ w /{print $NF}'); do
    f=""
    for l in libc.so.6 libdl.so.2 libpthread.so.0 libgcc_s.so.1; do
      "$OBJDUMP" -T "$LIB/$l" | awk '!/\*UND\*/{print $NF}' | grep -qx "$s" && f=1 && break
    done
    [ -z "$f" ] && { echo "MISSING $s in $n"; exit 1; }
  done
  count=$("$OBJDUMP" -T "$n.so" | grep -c UND || true)
  echo "$n.so ok ($count imports)"
done
