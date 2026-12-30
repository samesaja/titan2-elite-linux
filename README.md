# Unihertz Titan 2 Elite — Mainline Linux 7.2 & postmarketOS Edge

Clean-room mainline Linux `7.2.0` kernel patches, out-of-tree hardware drivers, host unit tests, and RAM-only `tmpfs` boot tooling for the **Unihertz Titan 2 Elite** (`MT6878` Dimensity 7400, 12 GiB RAM, 256 GiB UFS, `1080×1200` `VTDR6130A` command-mode AMOLED).

This repository contains **source code and patches only**. No proprietary firmware, vendor kernel modules, stock boot images, device identifiers, or prebuilt binaries are included.

> **Read [docs/SAFETY.md](docs/SAFETY.md) before flashing anything.** Always keep a stock `boot_a.img` backup and only ever flash `boot_a`.

## Hardware Status Matrix

| Subsystem | Status | Notes |
| :--- | :--- | :--- |
| SMP CPU & RAM (`MT6878`) | **LIVE (Stage 3B)** | `aarch64` SMP, `11.1 GiB` usable (`~10.4 GiB` free at desktop idle) |
| USB-C ECM + ACM | **LIVE (Stage 3B)** | `172.16.42.1/24` (`usb0`, ~21 MiB/s), `ttyGS0` rescue serial |
| Zero-Button Fastboot | **LIVE (Stage 3B)** | Static ARM64 `t2e-reboot-bootloader` syscall helper (~9s to LK2) |
| AMOLED Display (`VTDR6130A`) | **LIVE (Stage 3B)** | `/dev/dri/card0` (`titan2-elite-lk-kms`), `1080×1200@60Hz`, DCS `0x51` backlight |
| Hardware EINT (`apirq@11ce0000`) | **LIVE (Stage 3B)** | 4 bases (`eint-e/s/w/c`), stock DT `mediatek,eint` phandle |
| I2C / SPI Buses | **LIVE (Stage 3B)** | 13 I2C buses + SPI controllers (`spi1.0`, `spi3.0` fixed 2 MHz clock) |
| Touch Rail (`MT6369 VTP`) | **LIVE (Stage 3B)** | SPMI PMIF helper enables 2.8 V (`vosel 0x04 -> 0x09`) |
| UFS 256 GiB + 77 GPT | **LIVE RO (Stage 3B)** | `sda`/`sdb`/`sdc` forced `ro=1` (0% UFS writes) |
| `systemd 263` + `OpenSSH` + `Weston 16` | **LIVE (Stage 3C)** | postmarketOS Edge (`Nura edge`), Pixman DRM, `weston-terminal` (stable at `scale=2`) |
| Volume Keys (`gpio-keys`) | **LIVE (Stage 3C)** | `mt-eint 54/55` tagged as Keyboard |
| Physical QWERTY (`TitanKey`, AW9523B) | **LIVE (Stage 3C)** | `A72map` default (`a72_keymap=1`, `A71` fallback), `poll_us=10000`, `irq_delay_us=1000`, `pm_qos_us=40`, `titan2elite` XKB (`Alt` numbers/symbols + `Shift+Alt` shell symbols, 8/8 `libxkbcommon` tests) |
| Front Touchscreen (`FT3383`, SPI3) | **LIVE (Stage 3C)** | Chip ID `0x5572`, `pv2` 8-byte decoder (`buf+4`, 84B) + stock 180° flip (`invert_x/y=1`, `swap_xy=0`), `test_ft3383` 9/9 ASan/UBSan |
| Keyboard Touchpad (`CST76xx`, I2C2) | **LIVE (Stage 3C)** | Stock 5-byte layout + `INPUT_MT_POINTER` + `BTN_LEFT` + res `15 units/mm`, `libinput` DWT paired with `TitanKey`, `test_cst76xx` 9/9 ASan/UBSan |
| Wi-Fi / BT / Audio / Battery (`MT6375`) / Mali GPU 3D / Camera / Modem | **PENDING** | Stage 4+ |
| Persistent UFS Dual-Boot | **PENDING** | Deferred until input and core peripherals mature |

## RAM-Only Boot Architecture

1. The Linux `7.2.0` `Image` embeds a minimal static BusyBox initramfs and packs into Android `bootimg` v4 (`boot_a` only).
2. At PID 1 boot, `/init` forces `blockdev --setro /dev/sd*`, brings up USB ECM (`172.16.42.1/24`) + ACM (`ttyGS0`), and watches `/run/switch_root_ready`.
3. A postmarketOS Edge rootfs tarball is streamed over USB ECM into a `2 GiB` RAM `tmpfs` at `/newroot`, followed by `switch_root /newroot /sbin/init` into `systemd` + `Weston` + `OpenSSH`.
4. Rebooting restores stock Android / BBOS cleanly once stock `boot_a.img` is flashed back.

## Repository Layout

- `kernel-patches/` — 5 subsystem patches against `MT6878-Mainline/linux` (`12f2e9f04`):
  - `0001`: pinctrl / `apirq` EINT phandle support
  - `0002`: MT6878 orphan clock parent fixes (`peri_ao`, `ufs_ao`, `ufs_pdn`, `imp_iic_wrap`)
  - `0003`: UFS PHY and LK-inherited regulator NULL guards
  - `0004`: USB `mtu3` / `xsphy` and MT6878 passthrough power domain
  - `0005`: I2C / SPI bring-up fixes
- `patches/titan2-linux/` — patch against `npushkarev/titan2-linux` (`104fd43`) adding `awinic,aw9523b` OF match, Titan 2 Elite `A72map`, and host unit tests.
- `drivers/` — out-of-tree kernel modules (`titan2-elite-lk-kms`, `titan2-elite-ft3383`, `titan2-elite-touchpad`, `t2e-touch-rail-vtp`, and `titan2-elite-dropin` build wrapper).
- `tools/` — static ARM64 `t2e-reboot-bootloader` and DRM `t2e_display_test`.
- `scripts/` — initramfs builder, postmarketOS Edge Weston rootfs builder, and `bootimg` v4 packer (all path/password values parameterized via environment variables).
- `configs/` — minimal Kconfig fragment (`titan2-elite-pmos.fragment`), `xkb-symbols-titan2elite`, and `90-titan2-elite-input.rules` (Disable-While-Typing group).
- `tests/` — `libxkbcommon` unit tests for `titan2elite` XKB symbols (`test_xkb_titan2elite.py`).
- `docs/SAFETY.md` — flashing safety rules and 1-command restore procedure.

## Key Hardware Notes (Stage 3C)

- **MT6878 Deep Idle (`mcusysoff-l` / `system-vcore`) vs `TitanKey` I2C6:** With `cpuidle` `state3` (`mcusysoff-l`) and `state4` (`system-vcore`) enabled on mainline `7.2.0`, `TitanKey` (`6-0058`, `mt-eint 12`) stalls 300–400 ms and drops keys when the touchscreen is idle. Adding `cpu_latency_qos(40 us)` around active IRQ/scan cycles (matching stock `aw9523_key.ko`) and disabling `state3`/`state4` in `t2e-hw-init.sh` yields crisp, zero-drop typing.
- **`titan2elite` XKB Symbols (`Alt` Numbers & Shell Symbols):** Physical `Alt` (`<LALT>`, evdev `56`) is remapped to `ISO_Level3_Latch` (`Mod5`) and detached from `Mod1` so terminals never see `ESC`-prefixed chords when typing digits (`Q..P` -> `0123()_-+@`, `A..L` -> `*456/:#'"`, `Z..M` -> `789?!,.`). `Shift+Alt` provides Level 4 shell symbols (`~` `` ` `` `=$[]{}|\%^&;<>`). Physical `FUNC3` (`<RALT>`, evdev `100`) exposes standard `Alt_L` (`Mod1`).
- **Disable-While-Typing (DWT):** Because `CST76xx` sits directly under the physical QWERTY keycaps, `configs/90-titan2-elite-input.rules` pairs `TitanKey` and `titan2-elite-touchpad` into `LIBINPUT_DEVICE_GROUP="titan2-elite-kb"`.
- **Weston `scale=2`:** `foot 1.29` crashes on Weston 16 with `surface size (9x16) was not an integer multiple of scale (2)`; `t2e-weston-welcome.sh` launches `weston-terminal` instead.

## Host Unit Tests (No Cross-Compiler Required)

```bash
make -C drivers/titan2-elite-ft3383 test
make -C drivers/titan2-elite-touchpad test
python3 tests/test_xkb_titan2elite.py -v
```

Both compile with `-fsanitize=address,undefined -Wall -Wextra -Werror`.

## Building Patches & Modules

1. Clone `https://github.com/MT6878-Mainline/linux.git` at `12f2e9f040d0049f3f5ce5a7e53bf5ef27b46422` into `src/linux-mt6878-7.2` and apply `kernel-patches/*.patch` in order (`SERIES`).
2. Merge `configs/titan2-elite-pmos.fragment` into your ARM64 kernel config and build `Image` into `out/kbuild`.
3. Clone `https://github.com/npushkarev/titan2-linux.git` at `104fd43` into `src/titan2-linux` and apply `patches/titan2-linux/0001-*.patch`.
4. Build out-of-tree modules:
   ```bash
   for d in titan2-elite-lk-kms titan2-elite-ft3383 titan2-elite-touchpad t2e-touch-rail-vtp titan2-elite-dropin; do
     make -C "drivers/$d" KDIR="$(pwd)/out/kbuild" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
   done
   ```
5. Build static ARM64 tools (`make -C tools`), initramfs (`BASE=$(pwd) ./scripts/build_initramfs.sh`), repack `boot_a` (`BASE=$(pwd) python3 ./scripts/pack_boot_v4.py`), and generate the rootfs tarball with your own SSH password:
   ```bash
   BASE="$(pwd)" PMOS_ROOT_PASS="your-strong-password" sudo -E ./scripts/build_pmos_weston_rootfs.sh
   ```

## License & Credits

- Licensed under `GPL-2.0-only` (see [LICENSE](LICENSE)).
- Based on upstream work by [MT6878-Mainline/linux](https://github.com/MT6878-Mainline/linux), [npushkarev/titan2-linux](https://github.com/npushkarev/titan2-linux), and [postmarketOS](https://postmarketos.org/).
