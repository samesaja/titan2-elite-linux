# Hardware Safety Guardrails

This bring-up intentionally runs **100% in RAM (`tmpfs`) with zero UFS writes** so the stock Android / BBOS installation and radio calibration partitions are never modified.

## Non-Negotiable Rules

1. **ONLY ever flash `boot_a` via `fastboot`.**
   Never flash, erase, or modify `preloader`, `lk_a`, `logo_a`, `vendor_boot_a`, `dtbo_a`, `init_boot_a`, `super`, `userdata`, `modem`, `tee_a`, `nvram`, `nvdata`, `nvcfg`, `protect1`, `protect2`, `proinfo`, or the GPT.
2. **Never write via `mtkclient` DA2.**
   Only use read-only inspection or `shutdown(bootmode=2)` if recovery is ever needed.
3. **Never run `cat /sys/kernel/debug/clk/clk_summary` on MT6878.**
   Reading that debugfs node triggers a synchronous external abort / hard reboot on this platform.
4. **Keep UFS strictly read-only (`ro=1`).**
   The initramfs and `t2e-hw-init.sh` force `blockdev --setro /dev/sd*` before and after asynchronous LUN discovery and never mount `/dev/sd*`.
5. **Always keep a verified stock `boot_a.img` backup before testing.**

## One-Command Restore to Stock OS

From a live Linux session over USB ECM:

```bash
ssh root@172.16.42.1 /usr/local/bin/t2e-reboot-bootloader
```

Wait ~9 seconds for the device to enumerate in `fastboot devices`, then restore your backed-up stock `boot_a.img`:

```bash
fastboot flash boot_a /path/to/stock-backup/boot_a.img && fastboot reboot
```
