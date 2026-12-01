"""
Host test for the build-time PSRAM init fix (LAB-297).

Checks the text transform in fix_psram_init.py on small stand-ins for the
framework source, and on the real framework file when the pinned core is
installed in PlatformIO's package directory.

Run from repo root:
    python3 panel/tools/test_fix_psram_init.py
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import fix_psram_init as fix

# psram_init() as in arduino-pico core 5.5.1: clock read inside the direct-mode window.
BUGGY = (
    "size_t __no_inline_not_in_flash_func(psram_init)(uint cs_pin) {\n"
    "    gpio_set_function(cs_pin, GPIO_FUNC_XIP_CS1);\n"
    "\n"
    "    uint32_t intr_stash = save_and_disable_interrupts();\n"
    "\n"
    "    size_t psram_size = psram_detect();\n"
    "\n"
    "    qmi_hw->direct_csr = 10 << QMI_DIRECT_CSR_CLKDIV_LSB | \\\n"
    "                         QMI_DIRECT_CSR_EN_BITS | \\\n"
    "                         QMI_DIRECT_CSR_AUTO_CS1N_BITS;\n"
    "    const int max_psram_freq = RP2350_PSRAM_MAX_SCK_HZ;\n"
    "    const int clock_hz = clock_get_hz(clk_sys);\n"
    "    int divisor = (clock_hz + max_psram_freq - 1) / max_psram_freq;\n"
    "    qmi_hw->direct_csr = 0;\n"
    "    restore_interrupts(intr_stash);\n"
    "    return psram_size;\n"
    "}\n"
)

# The same function with the clock read already ahead of direct mode (newer cores).
ALREADY_FIXED = BUGGY.replace(fix.CLOCK_READ, "").replace(
    "    qmi_hw->direct_csr = 10 <<", fix.CLOCK_READ + "    qmi_hw->direct_csr = 10 <<")


def check_window(text):
    """True when the clock read is outside the direct-mode window."""
    read_at = text.index(fix.CLOCK_READ)
    return not text.index(fix.DIRECT_ON) < read_at < text.index(fix.DIRECT_OFF)


def test_buggy_source_is_patched():
    assert not check_window(BUGGY)
    fixed, status = fix.fix_source(BUGGY)
    assert status == fix.PATCHED
    assert fixed.count(fix.CLOCK_READ) == 1
    assert check_window(fixed)
    # The read now comes before interrupts are masked.
    assert fixed.index(fix.CLOCK_READ) < fixed.index("save_and_disable_interrupts")
    # Nothing else changed: removing the moved lines gives back the original minus the read.
    stripped = fixed.replace(fix.MOVED_COMMENT + fix.CLOCK_READ + "\n", "")
    assert stripped == BUGGY.replace(fix.CLOCK_READ, "")


def test_patch_is_idempotent():
    fixed, _ = fix.fix_source(BUGGY)
    again, status = fix.fix_source(fixed)
    assert status == fix.NOT_NEEDED
    assert again == fixed


def test_already_fixed_source_is_left_alone():
    assert check_window(ALREADY_FIXED)
    text, status = fix.fix_source(ALREADY_FIXED)
    assert status == fix.NOT_NEEDED
    assert text == ALREADY_FIXED


def test_unrecognized_source_is_rejected():
    for broken in (
        "",                                               # no landmarks at all
        BUGGY.replace(fix.CLOCK_READ, ""),                # clock read gone
        BUGGY + fix.CLOCK_READ,                           # two clock reads
        BUGGY.replace("uint32_t intr_stash", "auto s"),   # entry sequence changed
    ):
        try:
            fix.fix_source(broken)
        except fix.UnrecognizedPsramSource:
            continue
        raise AssertionError("unrecognized source was accepted")


def test_installed_framework_if_present():
    """The real psram.cpp must be either patchable or already fixed."""
    path = os.path.join(os.path.expanduser("~"), ".platformio", "packages",
                        "framework-arduinopico", "cores", "rp2040", "psram.cpp")
    if not os.path.isfile(path):
        print("  (framework-arduinopico not installed here; skipped)")
        return
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    fixed, status = fix.fix_source(text)
    print("  installed framework: {}".format(status))
    assert check_window(fixed)


def main():
    tests = [v for k, v in sorted(globals().items()) if k.startswith("test_") and callable(v)]
    for t in tests:
        print(t.__name__)
        t()
    print("OK: {} tests".format(len(tests)))


if __name__ == "__main__":
    main()
