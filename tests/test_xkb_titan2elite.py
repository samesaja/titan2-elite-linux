#!/usr/bin/env python3
"""Unit tests for the Titan 2 Elite (A72) XKB symbols file using libxkbcommon."""
import ctypes
import ctypes.util
import os
import pathlib
import shutil
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SYMBOLS = HERE.parent / "configs" / "xkb-symbols-titan2elite"

# Linux evdev codes as emitted by titan2-keyboard-dev (A72map); XKB = evdev + 8.
KEY = {
    "esc": 1, "ctrl": 29, "lshift": 42, "rshift": 54, "alt": 56, "space": 57, "ralt": 100, "enter": 28,
    "q": 16, "w": 17, "e": 18, "r": 19, "t": 20, "y": 21, "u": 22, "i": 23, "o": 24, "p": 25,
    "a": 30, "s": 31, "d": 32, "f": 33, "g": 34, "h": 35, "j": 36, "k": 37, "l": 38,
    "z": 44, "x": 45, "c": 46, "v": 47, "b": 48, "n": 49, "m": 50,
}

XKB_STATE_MODS_EFFECTIVE = 8


class RuleNames(ctypes.Structure):
    _fields_ = [
        ("rules", ctypes.c_char_p),
        ("model", ctypes.c_char_p),
        ("layout", ctypes.c_char_p),
        ("variant", ctypes.c_char_p),
        ("options", ctypes.c_char_p),
    ]


def load():
    name = ctypes.util.find_library("xkbcommon")
    if not name or not os.path.isdir("/usr/share/X11/xkb/rules"):
        raise unittest.SkipTest("no libxkbcommon or XKB data")
    lib = ctypes.CDLL(name)
    lib.xkb_context_new.restype = ctypes.c_void_p
    lib.xkb_context_new.argtypes = [ctypes.c_int]
    lib.xkb_context_include_path_append.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.xkb_context_include_path_append_default.argtypes = [ctypes.c_void_p]
    lib.xkb_keymap_new_from_names.restype = ctypes.c_void_p
    lib.xkb_keymap_new_from_names.argtypes = [ctypes.c_void_p, ctypes.POINTER(RuleNames), ctypes.c_int]
    lib.xkb_state_new.restype = ctypes.c_void_p
    lib.xkb_state_new.argtypes = [ctypes.c_void_p]
    lib.xkb_state_update_key.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_int]
    lib.xkb_state_key_get_utf8.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_size_t]
    lib.xkb_state_mod_name_is_active.restype = ctypes.c_int
    lib.xkb_state_mod_name_is_active.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    return lib


class Keyboard:
    def __init__(self, lib, keymap):
        self.lib = lib
        self.state = lib.xkb_state_new(keymap)

    def mod_active(self, name):
        return self.lib.xkb_state_mod_name_is_active(self.state, name.encode(), XKB_STATE_MODS_EFFECTIVE)

    def press(self, *names):
        text = ""
        for n in names:
            buf = ctypes.create_string_buffer(16)
            self.lib.xkb_state_key_get_utf8(self.state, KEY[n] + 8, buf, 16)
            text = buf.value.decode()
            self.lib.xkb_state_update_key(self.state, KEY[n] + 8, 1)
        for n in reversed(names):
            self.lib.xkb_state_update_key(self.state, KEY[n] + 8, 0)
        return text

    def type(self, *steps):
        return "".join(self.press(*(s if isinstance(s, tuple) else (s,))) for s in steps)


class Titan2EliteLayout(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load()
        cls.dir = tempfile.mkdtemp()
        os.mkdir(os.path.join(cls.dir, "symbols"))
        shutil.copy(SYMBOLS, os.path.join(cls.dir, "symbols", "titan2elite"))
        ctx = cls.lib.xkb_context_new(1)
        cls.lib.xkb_context_include_path_append(ctx, cls.dir.encode())
        cls.lib.xkb_context_include_path_append_default(ctx)
        names = RuleNames(b"evdev", b"pc105", b"titan2elite", b"", b"")
        cls.keymap = cls.lib.xkb_keymap_new_from_names(ctx, ctypes.byref(names), 0)
        assert cls.keymap, "titan2elite keymap failed to compile"

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def kb(self):
        return Keyboard(self.lib, self.keymap)

    def test_plain_letters(self):
        self.assertEqual(self.kb().type(*list("qwertyuiopasdfghjklzxcvbnm")), "qwertyuiopasdfghjklzxcvbnm")

    def test_shift_hold_tap_double_tap_on_rshift(self):
        self.assertEqual(self.kb().type(("rshift", "q"), "w"), "Qw")
        self.assertEqual(self.kb().type("rshift", "q", "w"), "Qw")
        self.assertEqual(self.kb().type("rshift", "rshift", "q", "w", "rshift", "e"), "QWe")

    def test_alt_hold_exact_a72_kcm_legends(self):
        expected = {
            "q": "0", "w": "1", "e": "2", "r": "3", "t": "(", "y": ")", "u": "_", "i": "-", "o": "+", "p": "@",
            "a": "*", "s": "4", "d": "5", "f": "6", "g": "/", "h": ":", "j": "#", "k": "\x27", "l": "\"",
            "z": "7", "x": "8", "c": "9", "v": "?", "b": "!", "n": ",", "m": ".",
        }
        got = self.kb().type(*[("alt", k) for k in expected])
        self.assertEqual(got, "".join(expected.values()))

    def test_alt_tap_and_double_tap_latch_lock(self):
        self.assertEqual(self.kb().type("alt", "w", "q", "alt", "q", "q"), "1q0q")
        self.assertEqual(self.kb().type("alt", "alt", "w", "e", "r", "alt", "w"), "123w")

    def test_lalt_does_not_activate_mod1(self):
        k = self.kb()
        self.lib.xkb_state_update_key(k.state, KEY["alt"] + 8, 1)
        self.assertEqual(k.mod_active("Mod1"), 0, "Mod1 must NOT be active while <LALT> is held")
        self.assertEqual(k.mod_active("Mod5"), 1, "Mod5 should be active while <LALT> is held")
        self.lib.xkb_state_update_key(k.state, KEY["alt"] + 8, 0)
        # Latch state right after tap: Mod1 must still be 0
        self.assertEqual(k.mod_active("Mod1"), 0, "Mod1 must NOT be active when <LALT> is latched")
        self.assertEqual(k.mod_active("Mod5"), 1, "Mod5 should be active when <LALT> is latched")

    def test_ralt_func3_provides_mod1(self):
        k = self.kb()
        self.lib.xkb_state_update_key(k.state, KEY["ralt"] + 8, 1)
        self.assertEqual(k.mod_active("Mod1"), 1)
        self.lib.xkb_state_update_key(k.state, KEY["ralt"] + 8, 0)

    def test_shift_alt_level4_shell_symbols(self):
        k = self.kb()
        expected = {
            "q": "~", "w": "`", "e": "=", "r": "$", "t": "[", "y": "]", "u": "{", "i": "}", "o": "|", "p": "\\",
            "a": "%", "s": "^", "d": "&", "f": ";", "g": "\\", "h": ";", "j": "$", "k": "`", "l": "~",
            "z": "<", "x": ">", "c": "=", "v": "|", "b": "!", "n": "<", "m": ">",
        }
        got = k.type(*[("rshift", "alt", key) for key in expected])
        self.assertEqual(got, "".join(expected.values()))
        # Also verify order-independent Alt+Shift
        self.assertEqual(self.kb().type(("alt", "rshift", "e"), ("alt", "rshift", "r"), ("alt", "rshift", "o")), "=$|")

    def test_ctrl_modifier_still_works(self):
        k = self.kb()
        self.lib.xkb_state_update_key(k.state, KEY["ctrl"] + 8, 1)
        self.assertEqual(k.mod_active("Control"), 1)
        self.lib.xkb_state_update_key(k.state, KEY["ctrl"] + 8, 0)


if __name__ == "__main__":
    unittest.main()
