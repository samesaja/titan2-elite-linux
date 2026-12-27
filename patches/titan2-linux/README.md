# Upstream `titan2-linux` Keyboard Patch

- **Upstream:** https://github.com/npushkarev/titan2-linux.git
- **Base commit:** `104fd43`
- **Patch:** `0001-keyboard-titan2-elite-a72-keymap-and-of-match.patch`

## Changes
1. Adds `of_match_table` `{ .compatible = "awinic,aw9523b" }` and guards `device_set_node()` so the driver binds directly to the stock `vendor_boot_a` device tree node on I2C6 (`6-0058`).
2. Sets the Titan 2 Elite `A72map` matrix table as the default (`a72_keymap=1`), keeping the non-Elite `A71map` as a runtime fallback (`a72_keymap=0`).
3. Remaps Android-only vendor codes to standard Linux evdev keycodes (`LEFTCTRL`, `ESC`, `LEFTMETA`, `RIGHTALT`, `LEFTALT`).
4. Removes the Lomiri-only tap-chord injection from `titan2_keyboard_event()` and adds an optional ratelimited `debug_keys` module parameter.
5. Adds host unit test `test_matrix_a72.c` covering A72/A71 lookups, all 26 letters, `logical_keys` deduplication, and `titan2_matrix_stop()` key release.
