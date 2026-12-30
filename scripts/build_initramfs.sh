#!/bin/bash
set -euo pipefail

BASE="${BASE:-$(pwd)}"
ROOT="$BASE/out/initramfs/root"
CPIO_OUT="$BASE/out/initramfs/initramfs.cpio"
BB="$BASE/src/busybox-aarch64-static"
DRV="$BASE/drivers"
KBD_KO="$BASE/src/titan2-linux/platform-driver/native-keyboard-dev/keyboard/titan2-keyboard-dev.ko"

rm -rf "$ROOT"
mkdir -p "$ROOT"/{bin,sbin,etc,proc,sys,dev/pts,run,tmp,root,usr/local/bin,lib/modules/titan2-elite}

cp "$BB" "$ROOT/bin/busybox"
chmod 0755 "$ROOT/bin/busybox"

# Populate minimal busybox applet symlinks
for app in sh ash mount umount mkdir rmdir mknod ln ls cat echo dmesg insmod rmmod lsmod \
           ip ifconfig nc blockdev sleep reboot poweroff halt grep awk sed \
           find head tail ps top vi stty setsid cttyhack getty cp mv rm chmod chown \
           readlink basename dirname wc tr cut sort uniq uname date id kill tee dd sync switch_root tar gunzip gzip zcat chroot mountpoint pkill killall touch; do
  ln -sf /bin/busybox "$ROOT/bin/$app"
done

# Stage verified Titan 2 Elite kernel modules
cp "$DRV/titan2-elite-lk-kms/titan2-elite-lk-kms.ko" "$ROOT/lib/modules/titan2-elite/"
cp "$DRV/titan2-elite-touchpad/titan2-elite-touchpad.ko" "$ROOT/lib/modules/titan2-elite/"
cp "$DRV/titan2-elite-ft3383/titan2-elite-ft3383.ko" "$ROOT/lib/modules/titan2-elite/"
cp "$KBD_KO" "$ROOT/lib/modules/titan2-elite/"
cp "$DRV/t2e-touch-rail-vtp/t2e-touch-rail-vtp.ko" "$ROOT/lib/modules/titan2-elite/"
cp "$BASE/out/t2e-display-test" "$ROOT/usr/local/bin/t2e-display-test"
chmod 0755 "$ROOT/usr/local/bin/t2e-display-test"

# Minimal DHCP config for USB ECM (172.16.42.1/24)
cat > "$ROOT/etc/udhcpd.conf" <<'EOF'
start           172.16.42.2
end             172.16.42.10
interface       usb0
max_leases      8
lease_file      /run/udhcpd.leases
pidfile         /run/udhcpd.pid
option subnet   255.255.255.0
option lease    864000
EOF

# Helper scripts
cat > "$ROOT/usr/local/bin/t2e-probe" <<'EOF'
#!/bin/sh
echo "=== UNAME ==="
uname -a
echo "=== CMDLINE ==="
cat /proc/cmdline
echo "=== UDC ==="
ls -la /sys/class/udc/ 2>&1
echo "=== I2C DEVICES ==="
ls /sys/bus/i2c/devices/ 2>&1
echo "=== SPI DEVICES ==="
ls /sys/bus/spi/devices/ 2>&1
echo "=== DRM ==="
ls -la /sys/class/drm/ 2>&1
echo "=== INPUT DEVICES ==="
cat /proc/bus/input/devices 2>&1
echo "=== BLOCK RO CHECK ==="
for b in /sys/block/sd*; do
  [ -e "$b/ro" ] && echo "$(basename "$b"): ro=$(cat "$b/ro")"
done
echo "=== DMESG TAIL ==="
dmesg | tail -n 80
EOF

cat > "$ROOT/usr/local/bin/t2e-load-display" <<'EOF'
#!/bin/sh
echo "Loading titan2-elite-lk-kms.ko (VTDR6130A 1080x1200 CMD + 12-bit DCS 0x51)..."
insmod /lib/modules/titan2-elite/titan2-elite-lk-kms.ko || echo "insmod failed: $?"
ls -la /sys/class/drm/ 2>&1
dmesg | tail -n 25
EOF

cat > "$ROOT/usr/local/bin/t2e-load-input" <<'EOF'
#!/bin/sh
for m in titan2-keyboard-dev.ko titan2-elite-touchpad.ko; do
  echo "Loading $m..."
  insmod "/lib/modules/titan2-elite/$m" || echo "$m insmod returned $?"
done
echo "Enabling MT6369 VTP 2.8V rail..."
insmod /lib/modules/titan2-elite/t2e-touch-rail-vtp.ko enable=1 || echo "vtp insmod returned $?"
rmmod t2e_touch_rail_vtp 2>/dev/null || true
echo "Loading titan2-elite-ft3383.ko..."
insmod /lib/modules/titan2-elite/titan2-elite-ft3383.ko || echo "ft3383 insmod returned $?"
cat /proc/bus/input/devices 2>&1
dmesg | tail -n 25
EOF

cp "$BASE/out/t2e-reboot-bootloader" "$ROOT/usr/local/bin/t2e-reboot-bootloader"
chmod 0755 "$ROOT/usr/local/bin/t2e-reboot-bootloader"

chmod 0755 "$ROOT/usr/local/bin/"*

# RAM-only PID 1 /init
cat > "$ROOT/init" <<'EOF'
#!/bin/sh
export PATH=/usr/local/bin:/bin:/sbin

mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev || true
mkdir -p /dev/pts /run /tmp
mount -t devpts devpts /dev/pts || true
mount -t tmpfs tmpfs /run
mount -t tmpfs tmpfs /tmp
mount -t configfs configfs /sys/kernel/config || true

# Safety first: force every UFS block device strictly READ-ONLY (never touch IMEI/Android)
for blk in /dev/sd*; do
  [ -b "$blk" ] && blockdev --setro "$blk" 2>/dev/null || true
done

# Configure USB Composite Gadget (ACM serial + ECM Ethernet)
G=/sys/kernel/config/usb_gadget/g1
if [ -d /sys/kernel/config/usb_gadget ]; then
  mkdir -p "$G"
  echo 0x18d1 > "$G/idVendor"
  echo 0xd001 > "$G/idProduct"
  echo 0x0100 > "$G/bcdDevice"
  echo 0x0200 > "$G/bcdUSB"
  echo 0xEF > "$G/bDeviceClass"
  echo 0x02 > "$G/bDeviceSubClass"
  echo 0x01 > "$G/bDeviceProtocol"
  mkdir -p "$G/strings/0x409"
  echo "TITAN2ELITE-PMOS" > "$G/strings/0x409/serialnumber"
  echo "Unihertz" > "$G/strings/0x409/manufacturer"
  echo "Titan 2 Elite Linux 7.2 Rescue" > "$G/strings/0x409/product"
  mkdir -p "$G/configs/c.1/strings/0x409"
  echo "ECM+ACM" > "$G/configs/c.1/strings/0x409/configuration"
  echo 500 > "$G/configs/c.1/MaxPower"
  mkdir -p "$G/functions/acm.GS0"
  mkdir -p "$G/functions/ecm.usb0"
  ln -sf "$G/functions/acm.GS0" "$G/configs/c.1/"
  ln -sf "$G/functions/ecm.usb0" "$G/configs/c.1/"

  i=0
  UDC=""
  while [ "$i" -lt 20 ]; do
    UDC=$(ls /sys/class/udc 2>/dev/null | head -n 1 || true)
    [ -n "$UDC" ] && break
    sleep 1
    i=$((i + 1))
  done
  if [ -n "$UDC" ]; then
    echo "t2e-init: binding UDC=$UDC" > /dev/kmsg 2>/dev/null || true
    echo "$UDC" > "$G/UDC" 2>/dev/null || echo "t2e-init: UDC bind FAILED" > /dev/kmsg 2>/dev/null || true
    echo "t2e-init: UDC state=$(cat $G/UDC 2>/dev/null)" > /dev/kmsg 2>/dev/null || true
  else
    echo "t2e-init: NO UDC FOUND" > /dev/kmsg 2>/dev/null || true
  fi
fi

# Bring up USB Ethernet & services
sleep 1
# Safety: re-lock any asynchronously discovered UFS LUNs/partitions strictly RO=1
for blk in /dev/sd*; do
  [ -b "$blk" ] && blockdev --setro "$blk" 2>/dev/null || true
done
if ip link show usb0 >/dev/null 2>&1; then
  ip addr add 172.16.42.1/24 dev usb0 2>/dev/null || true
  ip link set usb0 up 2>/dev/null || true
  nc -lk -p 23 -s 172.16.42.1 -e /bin/sh >/dev/null 2>&1 &
  NC1_PID=$!
  nc -lk -p 2323 -e /bin/sh >/dev/null 2>&1 &
  NC2_PID=$!
  echo "t2e-init: usb0 UP 172.16.42.1 nc:23/2323" > /dev/kmsg 2>/dev/null || true
fi

# Interactive serial shell loop on /dev/ttyGS0
(
  while true; do
    if [ -c /dev/ttyGS0 ]; then
      {
        echo ""
        echo "====================================================="
        echo " Unihertz Titan 2 Elite - Linux 7.2 RAM Rescue Shell"
        echo " $(uname -a)"
        echo " All /dev/sd* forced RO=1 (IMEI & BBOS 11 untouched)"
        echo " USB ECM: 172.16.42.1 (nc :23 / :2323)"
        echo " Helpers: t2e-probe | t2e-load-display | t2e-load-input | t2e-reboot-bootloader"
        echo "====================================================="
      } > /dev/ttyGS0 2>/dev/null || true
      getty -L -n -l /bin/sh 115200 ttyGS0 vt100 || true
    fi
    sleep 1
  done
) &
GETTY_PID=$!

# Keep PID 1 alive and support live RAM switch_root to postmarketOS systemd
while true; do
  if [ -f /run/switch_root_ready ] && [ -x /newroot/sbin/init ]; then
    echo "t2e-init: switching root to /newroot/sbin/init" > /dev/kmsg 2>/dev/null || true
    kill "$NC1_PID" "$NC2_PID" "$GETTY_PID" 2>/dev/null || true
    killall nc getty 2>/dev/null || true
    sleep 1
    for blk in /dev/sd*; do
      [ -b "$blk" ] && blockdev --setro "$blk" 2>/dev/null || true
    done
    mkdir -p /newroot/dev /newroot/proc /newroot/sys /newroot/run /newroot/tmp
    mount --move /dev /newroot/dev || true
    mount --move /proc /newroot/proc || true
    mount --move /sys /newroot/sys || true
    umount /tmp 2>/dev/null || true
    umount /run 2>/dev/null || true
    exec /bin/busybox switch_root /newroot /sbin/init
  fi
  sleep 1
done
EOF
chmod 0755 "$ROOT/init"

# Validate syntax of /init and all helper scripts
sh -n "$ROOT/init"
for s in "$ROOT/usr/local/bin/"*; do
  if head -c 2 "$s" | grep -q "#!"; then sh -n "$s"; fi
done
echo "SH_SYNTAX_OK"

# Pack deterministic newc cpio archive
(
  cd "$ROOT"
  find . -print | sort | cpio -H newc -o --owner=0:0 > "$CPIO_OUT"
)
ls -lh "$CPIO_OUT"
echo "INITRAMFS_BUILT_OK"
