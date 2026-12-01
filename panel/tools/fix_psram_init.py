"""
Build-time fix for a boot lockup in the arduino-pico PSRAM init (LAB-297).

The problem
-----------
arduino-pico core 5.5.1 (the version panel/platformio.ini pins) sets up the
PSRAM in `psram_init()` (cores/rp2040/psram.cpp), a RAM-resident function that
runs from runtime_init, before main() and before core 1 starts. It

  1. masks interrupts,
  2. puts the QMI (the flash/PSRAM interface) in direct mode,
  3. calls `clock_get_hz(clk_sys)`,          <-- lives in FLASH
  4. programs the PSRAM timing and leaves direct mode.

While direct mode is on, a memory-mapped flash access that is not already in
the XIP cache gets a bus error. With interrupts masked the bus fault escalates
to HardFault, the HardFault handler is in flash too, and core 0 locks up: no
USB, no SPI answer, dark panel, core 1 never launched. Whether the first bytes
of `clock_get_hz` happen to be cached depends on the link layout and on what
read flash earlier in the boot, so the hang comes and goes between builds and
between storage states. Captured over SWD on 2026-12-01 (stacked PC =
clock_get_hz, LR in psram_init, CFSR IBUSERR, QMI direct_csr EN set).

The fix
-------
Read the clock before interrupts are masked and before direct mode is entered.
Upstream arduino-pico (master) made the same kind of change ("Read clock speed
before entering direct mode"); core 5.5.1 does not have it, and bumping the
core means re-validating every panel image (see the pin comment in
platformio.ini).

How it is applied
-----------------
As a PlatformIO `pre:` extra script this file reads the framework's psram.cpp,
moves the one line, writes the result under the build directory, and swaps the
compiled file with a build middleware. The framework package itself is never
modified.

  * Framework already reads the clock outside the direct-mode window (a newer
    core): nothing is patched, and this script can then be deleted.
  * Framework source is not recognized: the build FAILS, on purpose. A silent
    fallback would ship an image that can hang at boot.

Only the RAM-resident psram_init changes; the flash (.text) layout of the
image is the same as without the fix.

Host test: python3 panel/tools/test_fix_psram_init.py
"""

import os

# The flash call that must not run in direct mode.
CLOCK_READ = "    const int clock_hz = clock_get_hz(clk_sys);\n"
# First statements of psram_init(): the clock read is moved in front of these.
ENTRY = (
    "    uint32_t intr_stash = save_and_disable_interrupts();\n"
    "\n"
    "    size_t psram_size = psram_detect();\n"
)
# Start and end of the direct-mode window in psram_init().
DIRECT_ON = "    qmi_hw->direct_csr = 10 << QMI_DIRECT_CSR_CLKDIV_LSB"
DIRECT_OFF = "    qmi_hw->direct_csr = 0;\n"

MOVED_COMMENT = (
    "    // G6 build-time fix (LAB-297, panel/tools/fix_psram_init.py): read the clock\n"
    "    // here, before interrupts are masked and before QMI direct mode. clock_get_hz()\n"
    "    // lives in flash, and flash is not readable while direct mode is on.\n"
)

PATCHED = "patched"
NOT_NEEDED = "not-needed"


class UnrecognizedPsramSource(Exception):
    """The framework's psram.cpp does not look like any version this fix knows."""


def fix_source(text):
    """Return (new_text, status) for the contents of the framework's psram.cpp.

    status is PATCHED when the clock read was moved out of the direct-mode
    window, or NOT_NEEDED when it is already outside it (text is returned
    unchanged). Raises UnrecognizedPsramSource when the landmarks are missing
    or ambiguous.
    """
    for name, needle in (("clock read", CLOCK_READ), ("direct-mode enable", DIRECT_ON),
                         ("direct-mode disable", DIRECT_OFF)):
        n = text.count(needle)
        if n != 1:
            raise UnrecognizedPsramSource(
                "expected exactly one '{}' line in psram.cpp, found {}".format(name, n))

    read_at = text.index(CLOCK_READ)
    on_at = text.index(DIRECT_ON)
    off_at = text.index(DIRECT_OFF)
    if not on_at < off_at:
        raise UnrecognizedPsramSource("direct mode is disabled before it is enabled")
    if not on_at < read_at < off_at:
        return text, NOT_NEEDED

    if text.count(ENTRY) != 1:
        raise UnrecognizedPsramSource(
            "expected exactly one psram_init() entry sequence, found {}".format(text.count(ENTRY)))
    entry_at = text.index(ENTRY)
    if not entry_at < on_at:
        raise UnrecognizedPsramSource("psram_init() entry sequence is not before direct mode")

    without_read = text.replace(CLOCK_READ, "")
    fixed = without_read.replace(ENTRY, MOVED_COMMENT + CLOCK_READ + "\n" + ENTRY)
    return fixed, PATCHED


def _write_if_changed(path, text):
    """Write text to path unless it already holds it (keeps incremental builds quiet)."""
    try:
        with open(path, "r", encoding="utf-8") as f:
            if f.read() == text:
                return
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def _install(env):
    """Hook the fix into a PlatformIO build (called when run as an extra script)."""
    package_dir = env.PioPlatform().get_package_dir("framework-arduinopico")
    if not package_dir:
        return  # not an arduino-pico build
    original = os.path.join(package_dir, "cores", "rp2040", "psram.cpp")
    try:
        with open(original, "r", encoding="utf-8") as f:
            text = f.read()
        fixed, status = fix_source(text)
    except (OSError, UnrecognizedPsramSource) as exc:
        print("fix_psram_init: cannot apply the LAB-297 PSRAM init fix to {}: {}".format(original, exc))
        print("fix_psram_init: refusing to build an image that may lock up at boot. "
              "Check the framework version and update panel/tools/fix_psram_init.py.")
        env.Exit(1)
        return

    if status == NOT_NEEDED:
        print("fix_psram_init: framework already reads the clock outside QMI direct mode; "
              "nothing to patch (this script can be removed).")
        return

    patched = os.path.join(env.subst("$PROJECT_BUILD_DIR"), env.subst("$PIOENV"),
                           "lab297_psram_fix", "psram.cpp")
    _write_if_changed(patched, fixed)
    print("fix_psram_init: compiling {} in place of the framework's psram.cpp (LAB-297)".format(patched))

    def use_patched(env, node):
        return env.File(patched)

    env.AddBuildMiddleware(use_patched, "*/cores/rp2040/psram.cpp")


# PlatformIO `extra_scripts` entry: SCons provides Import("env"). Under plain
# Python (the host test) Import does not exist and this block is skipped.
try:
    Import("env")  # noqa: F821  (provided by PlatformIO/SCons)
except NameError:
    pass
else:
    _install(env)  # noqa: F821
