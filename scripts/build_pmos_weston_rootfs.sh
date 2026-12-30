#!/bin/bash
set -euo pipefail

BASE="${BASE:-$(pwd)}"
PMOS_ROOT_PASS="${PMOS_ROOT_PASS:-changeme}"
APK="$BASE/tools/apk.static"
ROOTFS="$BASE/out/pmos-rootfs"
TAR_OUT="$BASE/out/t2e-pmos-edge-systemd-weston.tar.gz"
DRV="$BASE/drivers"
KBD_KO="$BASE/src/titan2-linux/platform-driver/native-keyboard-dev/keyboard/titan2-keyboard-dev.ko"

REPO_SYS="http://mirror.nura.eco/postmarketos/extra-repos/systemd/main"
REPO_PMOS="http://mirror.nura.eco/postmarketos/main"
REPO_MAIN="https://dl-cdn.alpinelinux.org/alpine/edge/main"
REPO_COMM="https://dl-cdn.alpinelinux.org/alpine/edge/community"

echo "=== Cleaning rootfs dir ==="
rm -rf "$ROOTFS"
mkdir -p "$ROOTFS"

echo "=== Bootstrapping postmarketOS Edge (systemd + Weston) aarch64 ==="
"$APK" --arch aarch64 --root "$ROOTFS" --initdb --allow-untrusted \
  -X "$REPO_SYS" \
  -X "$REPO_PMOS" \
  -X "$REPO_MAIN" \
  -X "$REPO_COMM" \
  add \
  alpine-base alpine-keys postmarketos-keys postmarketos-baselayout \
  systemd systemd-udevd systemd-logind systemd-networkd systemd-journald \
  dbus util-linux iproute2 openssh-server bash shadow kbd evtest \
  weston weston-backend-drm weston-shell-desktop weston-terminal weston-clients \
  foot font-dejavu libinput xkeyboard-config seatd

echo "=== Verify /usr/lib/systemd/systemd & /sbin/init ==="
ls -la "$ROOTFS/usr/lib/systemd/systemd" "$ROOTFS/sbin/init" 2>&1 || true
if [ -x "$ROOTFS/usr/lib/systemd/systemd" ]; then
  mkdir -p "$ROOTFS/sbin"
  ln -sf ../usr/lib/systemd/systemd "$ROOTFS/sbin/init"
else
  echo "ERROR: /usr/lib/systemd/systemd missing!"
  exit 1
fi

echo "=== Check /etc/os-release ==="
cat "$ROOTFS/etc/os-release" 2>/dev/null || echo "NO os-release"

echo "=== Detect blockdev path inside rootfs ==="
BLOCKDEV_BIN="/sbin/blockdev"
if [ -e "$ROOTFS/usr/sbin/blockdev" ]; then
  BLOCKDEV_BIN="/usr/sbin/blockdev"
elif [ -e "$ROOTFS/sbin/blockdev" ]; then
  BLOCKDEV_BIN="/sbin/blockdev"
elif [ -e "$ROOTFS/usr/bin/blockdev" ]; then
  BLOCKDEV_BIN="/usr/bin/blockdev"
elif [ -e "$ROOTFS/bin/blockdev" ]; then
  BLOCKDEV_BIN="/bin/blockdev"
fi
echo "BLOCKDEV_BIN=$BLOCKDEV_BIN"

echo "=== Stage Titan 2 Elite .ko modules & helpers ==="
mkdir -p "$ROOTFS/lib/modules/titan2-elite" "$ROOTFS/usr/local/bin"
cp "$DRV/titan2-elite-lk-kms/titan2-elite-lk-kms.ko" "$ROOTFS/lib/modules/titan2-elite/"
cp "$DRV/titan2-elite-touchpad/titan2-elite-touchpad.ko" "$ROOTFS/lib/modules/titan2-elite/"
cp "$DRV/titan2-elite-ft3383/titan2-elite-ft3383.ko" "$ROOTFS/lib/modules/titan2-elite/"
cp "$KBD_KO" "$ROOTFS/lib/modules/titan2-elite/"
cp "$DRV/t2e-touch-rail-vtp/t2e-touch-rail-vtp.ko" "$ROOTFS/lib/modules/titan2-elite/"
mkdir -p "$ROOTFS/usr/share/X11/xkb/symbols"
cp "$BASE/configs/xkb-symbols-titan2elite" "$ROOTFS/usr/share/X11/xkb/symbols/titan2elite"

cp "$BASE/out/t2e-reboot-bootloader" "$ROOTFS/usr/local/bin/t2e-reboot-bootloader"
cp "$BASE/out/t2e-display-test" "$ROOTFS/usr/local/bin/t2e-display-test"
cp "$BASE/src/busybox-aarch64-static" "$ROOTFS/usr/local/bin/busybox-rescue"
chmod 0755 "$ROOTFS/usr/local/bin/t2e-reboot-bootloader" "$ROOTFS/usr/local/bin/t2e-display-test" "$ROOTFS/usr/local/bin/busybox-rescue"

echo "=== Configure base system (hostname, fstab, udev RO rule, network, ssh) ==="
echo "titan2-elite-pmos" > "$ROOTFS/etc/hostname"
cat > "$ROOTFS/etc/hosts" << "EOF"
127.0.0.1   localhost titan2-elite-pmos
::1         localhost titan2-elite-pmos
EOF

cat > "$ROOTFS/etc/fstab" << "EOF"
# RAM-only tmpfs boot on Unihertz Titan 2 Elite (0% UFS mounts / writes)
EOF

mkdir -p "$ROOTFS/etc/udev/rules.d"
cat > "$ROOTFS/etc/udev/rules.d/10-t2e-ufs-readonly.rules" << EOF
# Keep all UFS LUNs & partitions strictly read-only in RAM Stage 3C
SUBSYSTEM=="block", KERNEL=="sd*", RUN+="$BLOCKDEV_BIN --setro /dev/%k"
EOF

cp "$BASE/configs/90-titan2-elite-input.rules" "$ROOTFS/etc/udev/rules.d/90-titan2-elite-input.rules"

mkdir -p "$ROOTFS/etc/ssh/sshd_config.d"
cat > "$ROOTFS/etc/ssh/sshd_config.d/99-t2e.conf" << "EOF"
PermitRootLogin yes
PasswordAuthentication yes
EOF

mkdir -p "$ROOTFS/etc/systemd/network"
cat > "$ROOTFS/etc/systemd/network/10-usb0.network" << "EOF"
[Match]
Name=usb0

[Network]
Address=172.16.42.1/24
ConfigureWithoutCarrier=yes
KeepConfiguration=yes
EOF

mkdir -p "$ROOTFS/etc/xdg/weston"
cat > "$ROOTFS/etc/xdg/weston/weston.ini" << "EOF"
[core]
backend=drm
shell=desktop-shell.so
idle-time=0

[output]
name=DSI-1
scale=2

[shell]
background-color=0xff0b0f14
panel-color=0xff11161d
panel-position=top
clock-format=seconds-24h
locking=false

[launcher]
icon=/usr/share/weston/terminal.png
path=/usr/bin/weston-terminal

[terminal]
font=DejaVu Sans Mono
font-size=12

[keyboard]
keymap_layout=titan2elite
EOF

echo "=== Chroot setup: users, passwords, SSH host keys ==="
chroot "$ROOTFS" /bin/sh -c "
  set -e
  echo \"root:${PMOS_ROOT_PASS}\" | chpasswd
  for g in video input render wheel seat; do
    getent group \"\$g\" >/dev/null 2>&1 || addgroup -S \"\$g\" 2>/dev/null || groupadd -r \"\$g\" 2>/dev/null || true
  done
  if ! id user >/dev/null 2>&1; then
    adduser -D -s /bin/bash user 2>/dev/null || useradd -m -s /bin/bash user 2>/dev/null
  fi
  echo \"user:${PMOS_ROOT_PASS}\" | chpasswd
  for g in video input render wheel seat; do
    addgroup user \"\$g\" 2>/dev/null || usermod -aG \"\$g\" user 2>/dev/null || true
  done
  /bin/busybox --install -s /usr/bin
  ssh-keygen -A
"

echo "=== Create helper scripts inside rootfs ==="
cat > "$ROOTFS/usr/local/bin/t2e-hw-init.sh" << EOF
#!/bin/sh
for blk in /dev/sd*; do
  [ -b "\$blk" ] && $BLOCKDEV_BIN --setro "\$blk" 2>/dev/null || true
done

MODDIR=/lib/modules/titan2-elite
if [ ! -e /dev/dri/card0 ]; then
  /usr/local/bin/busybox-rescue insmod "\$MODDIR/titan2-elite-lk-kms.ko" || true
fi
if [ -w /sys/class/titan2-backlight/titan2-front/brightness ]; then
  echo 255 > /sys/class/titan2-backlight/titan2-front/brightness || true
fi

/usr/local/bin/busybox-rescue insmod "\$MODDIR/titan2-keyboard-dev.ko" 2>/dev/null || true
/usr/local/bin/busybox-rescue insmod "\$MODDIR/titan2-elite-touchpad.ko" 2>/dev/null || true
/usr/local/bin/busybox-rescue insmod "\$MODDIR/t2e-touch-rail-vtp.ko" enable=1 2>/dev/null || true
/usr/local/bin/busybox-rescue rmmod t2e_touch_rail_vtp 2>/dev/null || true
/usr/local/bin/busybox-rescue insmod "\$MODDIR/titan2-elite-ft3383.ko" 2>/dev/null || true

# Keep MT6878 mcusysoff-l (state3) and system-vcore (state4) disabled so TitanKey I2C6/IRQ wakes cleanly
for f in /sys/devices/system/cpu/cpu*/cpuidle/state[34]/disable; do
  [ -w "\$f" ] && echo 1 > "\$f" || true
done

udevadm trigger --subsystem-match=drm --subsystem-match=input || true
udevadm settle --timeout=5 || true
EOF
chmod 0755 "$ROOTFS/usr/local/bin/t2e-hw-init.sh"

cat > "$ROOTFS/usr/local/bin/t2e-welcome-shell.sh" << "EOF"
#!/bin/sh
clear
echo "=================================================="
echo "  TITAN 2 ELITE - postmarketOS Edge"
echo "  systemd + Wayland (Weston 16 / Pixman DRM)"
echo "=================================================="
uname -a
grep -E "^(PRETTY_NAME|NAME|VERSION)=" /etc/os-release 2>/dev/null || true
echo ""
echo "--- Memory ---"
free -h 2>/dev/null || free
echo "--- UFS Read-Only Safety ---"
for b in /sys/block/sd*; do
  [ -e "$b/ro" ] && echo "  $(basename "$b"): ro=$(cat "$b/ro")"
done
echo ""
echo "SSH: root@172.16.42.1 (password set via PMOS_ROOT_PASS)"
echo "Reboot to Fastboot: t2e-reboot-bootloader"
echo "=================================================="
exec /bin/bash -l
EOF
chmod 0755 "$ROOTFS/usr/local/bin/t2e-welcome-shell.sh"

cat > "$ROOTFS/usr/local/bin/t2e-weston-welcome.sh" << "EOF"
#!/bin/sh
for i in $(seq 1 30); do
  for d in /run/user/0 /run/weston; do
    for s in wayland-0 wayland-1; do
      if [ -S "$d/$s" ]; then
        export XDG_RUNTIME_DIR="$d"
        export WAYLAND_DISPLAY="$s"
        sleep 1
        exec /usr/bin/weston-terminal
      fi
    done
  done
  sleep 0.5
done
echo "ERROR: Wayland socket not found in /run/user/0 or /run/weston" >&2
exit 1
EOF
chmod 0755 "$ROOTFS/usr/local/bin/t2e-weston-welcome.sh"

echo "=== Create systemd units ==="
mkdir -p "$ROOTFS/etc/systemd/system/multi-user.target.wants" \
         "$ROOTFS/etc/systemd/system/graphical.target.wants"

cat > "$ROOTFS/etc/systemd/system/t2e-rescue-nc.service" << EOF
[Unit]
Description=Titan 2 Elite RAM Rescue Shell (usb0 :2323)
After=systemd-udevd.service local-fs.target
Wants=systemd-udevd.service

[Service]
Type=simple
ExecStartPre=/bin/sh -c "for b in /dev/sd*; do [ -b \"\$b\" ] && $BLOCKDEV_BIN --setro \"\$b\" 2>/dev/null || true; done; ip link show usb0 >/dev/null 2>&1 && (ip addr replace 172.16.42.1/24 dev usb0; ip link set usb0 up) || true"
ExecStart=/usr/local/bin/busybox-rescue nc -lk -p 2323 -e /bin/sh
Restart=always
RestartSec=1

[Install]
WantedBy=multi-user.target
EOF

cat > "$ROOTFS/etc/systemd/system/t2e-hardware.service" << "EOF"
[Unit]
Description=Titan 2 Elite Display & Input Modules (RO UFS safe)
After=systemd-udevd.service local-fs.target
Before=weston.service
Wants=systemd-udevd.service

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/local/bin/t2e-hw-init.sh

[Install]
WantedBy=multi-user.target
EOF

cat > "$ROOTFS/etc/systemd/system/weston.service" << "EOF"
[Unit]
Description=Weston Wayland Compositor (Titan 2 Elite DRM Pixman)
After=t2e-hardware.service systemd-logind.service dbus.service seatd.service
Wants=t2e-hardware.service dbus.service
Conflicts=getty@tty1.service

[Service]
Type=simple
User=root
PAMName=login
TTYPath=/dev/tty1
TTYReset=yes
TTYVHangup=yes
StandardInput=tty
StandardOutput=journal
StandardError=journal
Environment=XDG_RUNTIME_DIR=/run/weston
Environment=WAYLAND_DISPLAY=wayland-0
ExecStartPre=/bin/sh -c "mkdir -p /run/weston && chmod 700 /run/weston"
ExecStart=/usr/bin/weston --backend=drm --use-pixman --continue-without-input --config=/etc/xdg/weston/weston.ini --log=/run/weston.log
Restart=on-failure
RestartSec=2

[Install]
WantedBy=graphical.target
EOF

cat > "$ROOTFS/etc/systemd/system/t2e-weston-welcome.service" << "EOF"
[Unit]
Description=Titan 2 Elite Weston Welcome Terminal
After=weston.service
Wants=weston.service

[Service]
Type=simple
User=root
Environment=XDG_RUNTIME_DIR=/run/weston
Environment=WAYLAND_DISPLAY=wayland-0
Environment=HOME=/root
ExecStart=/usr/local/bin/t2e-weston-welcome.sh
Restart=on-failure
RestartSec=2

[Install]
WantedBy=graphical.target
EOF

echo "=== Inspect installed systemd unit names ==="
ls "$ROOTFS/usr/lib/systemd/system/" | grep -E "^(sshd|ssh|dbus|seatd|systemd-networkd|systemd-logind)" || true

enable_unit() {
  local unit="$1"
  local target_wants="$2"
  local found=""
  for p in "/etc/systemd/system/$unit" "/usr/lib/systemd/system/$unit"; do
    if [ -e "$ROOTFS$p" ]; then
      found="$p"
      break
    fi
  done
  if [ -n "$found" ]; then
    ln -sf "$found" "$ROOTFS/etc/systemd/system/$target_wants/$unit"
    echo "ENABLED: $unit -> $target_wants"
  else
    echo "WARN: unit not found: $unit"
  fi
}

enable_unit systemd-networkd.service multi-user.target.wants
enable_unit systemd-logind.service multi-user.target.wants
enable_unit dbus.service multi-user.target.wants
enable_unit dbus-broker.service multi-user.target.wants
enable_unit sshd.service multi-user.target.wants
enable_unit seatd.service multi-user.target.wants
enable_unit t2e-rescue-nc.service multi-user.target.wants
enable_unit t2e-hardware.service multi-user.target.wants
enable_unit weston.service graphical.target.wants
enable_unit t2e-weston-welcome.service graphical.target.wants

# Mask units that interfere with tty1 / RAM-only boot
for m in getty@tty1.service systemd-firstboot.service systemd-timesyncd.service; do
  ln -sf /dev/null "$ROOTFS/etc/systemd/system/$m"
done

# Default target = graphical.target
ln -sf /usr/lib/systemd/system/graphical.target "$ROOTFS/etc/systemd/system/default.target"

# Populate /etc/machine-id empty so systemd generates one on boot in tmpfs
: > "$ROOTFS/etc/machine-id"

# Verify weston terminal icon fallback
ls -la "$ROOTFS/usr/share/weston/terminal.png" 2>/dev/null || echo "INFO: no terminal.png"

echo "=== Packing GNU tar.gz ==="
rm -f "$TAR_OUT"
tar --numeric-owner --format=gnu -czf "$TAR_OUT" -C "$ROOTFS" .
ls -lh "$TAR_OUT"
sha256sum "$TAR_OUT"
echo "ROOTFS_BUILD_OK"
