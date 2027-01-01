"""
Host tests for the release tooling of the "G6 panel firmware" series:

  - .github/scripts/assemble_pages.py: the Pages site keeps the legacy catalog
    (panel-fw-v1.4.0) at its root and puts the new one under /g6-panel/, and
    stops on a wrong hash, a missing file or a wrong series;
  - g6_flash.newest_series_release(): g6-flash takes the newest g6-panel-v*
    release, never a panel-fw-v* one and never GitHub's "Latest";
  - build_release.discover_catalog(): a release build with a default panel
    type is refused, also one that comes from PLATFORMIO_BUILD_FLAGS, and
    every env that sets one carries the bench mark panel_types.h asks for;
  - set_panel_type: its type codes and checksums are those of
    src/panel_types.h; against a stand-in controller it never blanks or stops
    a display to read, stops before a write, keeps serial and date, and fails
    when a panel is not read or does not run its configuration; a position
    that gives no valid reply passes only when --expect is given and names
    neither it nor --set does, no other read fault passes, and what can be
    seen before a store stops the run before it.

Run from repo root:
    python3 panel/tools/test_release_tools.py
"""

import configparser
import contextlib
import copy
import datetime
import hashlib
import io
import json
import os
import re
import sys
import tempfile
import types
from pathlib import Path

HERE = Path(os.path.dirname(os.path.abspath(__file__)))
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(REPO / ".github" / "scripts"))

import assemble_pages  # noqa: E402
import build_release  # noqa: E402
import g6_flash  # noqa: E402
import set_panel_type  # noqa: E402


def make_catalog(folder: Path, version: str, files: dict) -> None:
    """A dist-like folder: the image files and a manifest naming them."""
    folder.mkdir(parents=True)
    art = {"rev": "v0.3.1", "variant": "production"}
    for kind, (name, data) in files.items():
        (folder / name).write_bytes(data)
        art[kind] = {"file": name, "sha256": hashlib.sha256(data).hexdigest()}
    (folder / "manifest.json").write_text(json.dumps({"version": version, "artifacts": [art]}))


def run_assemble(legacy: Path, incoming: Path, site: Path):
    """Returns None on success, the exit message on a refusal."""
    argv = sys.argv
    sys.argv = ["assemble_pages.py", str(legacy), str(incoming), str(site)]
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            assemble_pages.main()
        return None
    except SystemExit as e:
        return str(e.code)
    finally:
        sys.argv = argv


def test_assemble_pages():
    old = {"uf2": ("g6-panel-v0.3.1.uf2", b"old uf2"), "bin": ("g6-panel-v0.3.1.bin", b"old bin")}
    new = {"uf2": ("g6-panel-v0.3.1.uf2", b"new uf2"), "bin": ("g6-panel-v0.3.1.bin", b"new bin")}
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        make_catalog(t / "legacy", "panel-fw-v1.4.0", old)
        make_catalog(t / "incoming", "g6-panel-v0.9.0", new)
        assert run_assemble(t / "legacy", t / "incoming", t / "site") is None
        site = t / "site"
        # The root is the legacy catalog, byte for byte; the same file names
        # under /g6-panel/ are the new images.
        assert json.loads((site / "manifest.json").read_text())["version"] == "panel-fw-v1.4.0"
        assert (site / "manifest.json").read_bytes() == (t / "legacy" / "manifest.json").read_bytes()
        assert (site / "g6-panel-v0.3.1.uf2").read_bytes() == b"old uf2"
        assert (site / "g6-panel-v0.3.1.bin").read_bytes() == b"old bin"
        assert json.loads((site / "g6-panel" / "manifest.json").read_text())["version"] == "g6-panel-v0.9.0"
        assert (site / "g6-panel" / "g6-panel-v0.3.1.uf2").read_bytes() == b"new uf2"
        assert (site / "g6-panel" / "g6-panel-v0.3.1.bin").read_bytes() == b"new bin"
        assert "g6-panel-v0.9.0" in (site / "index.html").read_text()
        names = sorted(str(p.relative_to(site)) for p in site.rglob("*") if p.is_file())
        assert names == ["g6-panel-v0.3.1.bin", "g6-panel-v0.3.1.uf2", "g6-panel/g6-panel-v0.3.1.bin",
                         "g6-panel/g6-panel-v0.3.1.uf2", "g6-panel/manifest.json", "index.html",
                         "manifest.json"], names

        # A non-empty site folder is refused.
        assert "not empty" in run_assemble(t / "legacy", t / "incoming", t / "site")

        # A legacy image that is not the one its manifest names.
        (t / "legacy" / "g6-panel-v0.3.1.bin").write_bytes(b"something else")
        assert "sha256" in run_assemble(t / "legacy", t / "incoming", t / "site2")
        (t / "legacy" / "g6-panel-v0.3.1.bin").unlink()
        assert "missing" in run_assemble(t / "legacy", t / "incoming", t / "site3")

        # Not the legacy release; a tag of the old series as the new catalog.
        make_catalog(t / "legacy2", "panel-fw-v1.3.1", old)
        assert "expected 'panel-fw-v1.4.0'" in run_assemble(t / "legacy2", t / "incoming", t / "site4")
        make_catalog(t / "legacy3", "panel-fw-v1.4.0", old)
        make_catalog(t / "incoming2", "panel-fw-v1.5.0", new)
        assert "only a g6-panel-v" in run_assemble(t / "legacy3", t / "incoming2", t / "site5")
        make_catalog(t / "incoming3", "dev", new)   # an untagged build
        assert "only a g6-panel-v" in run_assemble(t / "legacy3", t / "incoming3", t / "site6")


def test_newest_series_release():
    rels = [
        {"tag_name": "panel-fw-v1.4.0", "published_at": "2026-12-18T06:31:34Z"},
        {"tag_name": "g6-panel-v0.9.0", "prerelease": True, "published_at": "2027-01-05T10:00:00Z"},
        {"tag_name": "g6-panel-v0.9.1", "prerelease": True, "published_at": "2027-01-12T10:00:00Z"},
        {"tag_name": "g6-panel-v0.9.2", "draft": True, "published_at": None,
         "created_at": "2027-01-20T10:00:00Z"},
        # A later fix of the old line must not become the default.
        {"tag_name": "panel-fw-v1.4.1", "published_at": "2027-02-01T10:00:00Z"},
    ]
    assert g6_flash.newest_series_release(rels)["tag_name"] == "g6-panel-v0.9.1"
    assert g6_flash.newest_series_release(list(reversed(rels)))["tag_name"] == "g6-panel-v0.9.1"
    # The newest is the one published last, whatever its number.
    rels.append({"tag_name": "g6-panel-v0.8.9", "published_at": "2027-03-01T10:00:00Z"})
    assert g6_flash.newest_series_release(rels)["tag_name"] == "g6-panel-v0.8.9"
    assert g6_flash.newest_series_release([rels[0], rels[4]]) is None
    assert g6_flash.newest_series_release([]) is None

    # The tool never picks a series by itself, and v1 means the last release
    # of the older series.
    for argv in (["--rev", "v0.3.1"], ["--rev", "v0.3.1", "--dry-run"],
                 ["--rev", "v0.3.1", "--series", "g6", "--fw-version", "x"],
                 # A local file and a release: one source per run.
                 ["--rev", "v0.3.1", "--uf2", "x.uf2", "--series", "g6"],
                 ["--rev", "v0.3.1", "--uf2", "x.uf2", "--fw-version", "x"],
                 # The same option twice: a conflict, not "the last one wins".
                 ["--rev", "v0.3.1", "--series", "v1", "--series", "g6"],
                 ["--rev", "v0.3.1", "--series", "g6", "--series", "g6"]):
        with contextlib.redirect_stderr(io.StringIO()) as err:
            try:
                g6_flash.main(argv)
                raise AssertionError(f"accepted {argv}")
            except SystemExit as e:
                assert e.code == 2, (argv, e.code)
        assert "--series" in err.getvalue() or "not allowed with" in err.getvalue(), err.getvalue()
    assert g6_flash.FW_V1_LAST == "panel-fw-v1.4.0"
    toml = (REPO / "pixi.toml").read_text()
    assert 'flash31-g6-release     = "python panel/tools/g6_flash.py --rev v0.3.1 --series g6"' in toml
    assert 'flash31-v1-release     = "python panel/tools/g6_flash.py --rev v0.3.1 --series v1"' in toml
    assert "\nflash31-github-release" not in toml


def test_release_build_has_no_default_type():
    ini = """
[common]
board = x

[env:pico_v031]
extends = common
build_flags =
    -DPANEL_REV=31
{extra}

[env:pico_v031_bankwin]
extends = env:pico_v031
build_flags =
    ${{env:pico_v031.build_flags}}
    -DPANEL_CONSOLE=1
    -DPANEL_TYPE_DEFAULT=103
"""
    saved = build_release.PLATFORMIO_INI
    with tempfile.TemporaryDirectory() as t:
        try:
            build_release.PLATFORMIO_INI = Path(t) / "platformio.ini"
            build_release.PLATFORMIO_INI.write_text(ini.format(extra=""))
            cat = build_release.discover_catalog()      # a bench build may have one
            assert [(e["env"], e["group"]) for e in cat] == [("pico_v031", "release"),
                                                            ("pico_v031_bankwin", "diag")], cat
            build_release.PLATFORMIO_INI.write_text(ini.format(extra="    -DPANEL_TYPE_DEFAULT=205"))
            try:
                build_release.discover_catalog()
                raise AssertionError("a release build with a default panel type was accepted")
            except SystemExit as e:
                assert "PANEL_TYPE_DEFAULT" in str(e.code)
        finally:
            build_release.PLATFORMIO_INI = saved
    # The real file: one release build, and it has no default type.
    cwd = os.getcwd()
    os.chdir(REPO)
    try:
        cat = build_release.discover_catalog()
    finally:
        os.chdir(cwd)
    assert [e["env"] for e in cat if e["group"] == "release"] == ["pico_v031"], cat

    # A default type that comes from the shell is refused for a release build,
    # not for a bench build.
    release = [e for e in cat if e["group"] == "release"]
    diag = [e for e in cat if e["group"] == "diag"]
    for name in ("PLATFORMIO_BUILD_FLAGS", "PLATFORMIO_BUILD_SRC_FLAGS"):   # both reach every env
        saved_env = os.environ.get(name)
        try:
            os.environ[name] = "-DPANEL_BENCH_BUILD=1 -DPANEL_TYPE_DEFAULT=205"
            build_release.refuse_type_flags_from_environment(diag)
            try:
                build_release.refuse_type_flags_from_environment(release)
                raise AssertionError(f"a default panel type from {name} was accepted")
            except SystemExit as e:
                assert name in str(e.code)
            os.environ[name] = "-DSOMETHING_ELSE=1"
            build_release.refuse_type_flags_from_environment(release)
        finally:
            if saved_env is None:
                os.environ.pop(name, None)
            else:
                os.environ[name] = saved_env

    # panel_types.h stops a compile with a default type and no bench mark, so
    # every env of the real file that sets one must carry the mark.
    header = (REPO / "panel" / "src" / "panel_types.h").read_text()
    assert "#if PANEL_TYPE_DEFAULT != 0 && !defined(PANEL_BENCH_BUILD)\n#error" in header
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.read(REPO / "panel" / "platformio.ini")
    with_default = []
    for section in cfg.sections():
        own = cfg.get(section, "build_flags", fallback="")
        if "PANEL_TYPE_DEFAULT" in own:
            with_default.append(section)
            assert "-DPANEL_BENCH_BUILD=1" in own, section
            assert cfg.get(section, "extends", fallback="") != "common", section
    assert len(with_default) == 3, with_default


def test_type_codes_match_the_firmware_table():
    header = (REPO / "panel" / "src" / "panel_types.h").read_text()
    consts = dict(re.findall(r"constexpr uint16_t (k\w+)\s*=\s*(\d+);", header))
    consts.pop("kNone")
    neutral_ns = consts.pop("kNeutralWindowNs")
    rows = re.search(r"constexpr Row kRows\[\] = \{(.*?)\n\};", header, re.S).group(1)
    # A row starts a line with its code and its scan mode: {kName, 0 or 1,
    row_codes = sorted(int(consts[name]) for name in re.findall(r"^\s*\{(k\w+), [01],", rows, re.M))
    assert row_codes == sorted(int(v) for v in consts.values()), (row_codes, consts)
    assert row_codes == sorted(set_panel_type.PANEL_TYPES), (row_codes, set_panel_type.PANEL_TYPES)
    assert row_codes == [103, 204, 205, 900], row_codes

    # The checksum of a panel that runs its type's own row (page 2, 26 bytes:
    # bank_store_logic.h), computed here from the rows of the header.
    def crc16(data: bytes) -> int:
        crc = 0xFFFF
        for b in data:
            crc ^= b << 8
            for _ in range(8):
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
        return crc

    text = rows.replace("kNeutralWindowNs", neutral_ns)
    found = re.findall(r"\{(k\w+), ([01]),\s*\{([^}]*)\},\s*\{([^}]*)\}\}", text)
    assert len(found) == 4, found
    for name, mode, windows, dead in found:
        std = [int(v) for v in windows.split(",")]
        dead_ns = [int(v) for v in dead.split(",")]
        trig = [(2 * w + 3) // 6 for w in std]            # derived Triggered table: a third, to the nearest ns
        body = bytes([int(mode)]) + b"".join(v.to_bytes(2, "little") for v in std) + bytes([0])
        body += b"".join(v.to_bytes(2, "little") for v in trig + dead_ns)
        assert len(body) == 26
        code = int(consts[name])
        assert crc16(body) == set_panel_type.TYPE_CHECKSUMS[code], (code, hex(crc16(body)))
    assert sorted(set_panel_type.TYPE_CHECKSUMS) == row_codes


class _Label:
    def __init__(self, panel_type=None, serial=None, date=None, checksum=0x2251, applied=True):
        self.chip_id = "0123456789ABCDEF"
        self.has_label = panel_type is not None
        self.panel_type, self.serial, self.date = panel_type, serial, date
        self.checksum, self.applied, self.store_failed = checksum, applied, False


class _FakeCommandError(Exception):
    """As the library's CommandError: opcode, status and the controller's
    text, which for a panel query ends with the 24 bytes it received."""

    def __init__(self, received=b"\x00" * 24, status=1, text="no valid reply", opcode=0xDC):
        self.opcode, self.status, self.message = opcode, status, f"{text}:{received.hex()}"
        super().__init__(f"command 0x{opcode:02x} failed with status {status}: {self.message}")


class _FakeDevice:
    """Stands in for arena_interface.Device: labels of 3 panels, a log of calls."""
    last = None

    old_firmware = False
    raises_on = None
    no_reply_on = None
    store_failed_on = None
    forgets_on = None
    forgets_to = None                 # what the panel reads as after it forgets (default: no label)
    empty = ()                        # positions with no panel: the controller reports no valid reply
    wrong_page = ()                   # panels that answer with another page (a ProtocolError in the library)
    garbled = ()                      # positions whose reply fails the check: bytes came, not all zero
    odd_reply = None                  # keyword arguments of the error every position in `garbled` raises
    recovery_fails = ()               # empty positions after which the library's dark frame failed (a note)
    gone_after_set = None             # a panel that stops answering once its label is stored and read back
    lost_after_set = None             # the link is lost once this panel's label is stored and read back
    dies_after_set = None             # (victim, panel): the victim is silent once that panel's label is stored

    def __init__(self, running, never_applied):
        self.forget_after = None
        self.gone_at = None
        self.lost_at = None
        self.lost = False
        self.panel_count = 3
        self.firmware_version = "fake"
        self.running = running                # a display runs: label reads are refused
        self.never_applied = never_applied    # a panel that never runs its configuration
        self.log = []
        self.labels = {1: _Label(5, 1001, None), 2: _Label(), 3: _Label(205, 1003, datetime.date(2026, 12, 19),
                                                                   checksum=0x7BB8)}
        if self.store_failed_on:
            # A failed store: the panel reports no label and the failure.
            self.labels[self.store_failed_on] = _Label()
            self.labels[self.store_failed_on].store_failed = True
        self.panels = self
        _FakeDevice.last = self

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.log.append("close")

    def all_off(self):
        self.log.append("all_off")
        self.running = False

    def stop(self):                 # zeros the outputs too: the tool must not call it
        self.log.append("stop")
        self.running = False

    def label(self, panel):
        self.log.append(f"label {panel}")
        if self.running:
            raise RuntimeError("a display runs")
        if self.lost:
            raise ConnectionError("the serial connection was lost")
        if self.dies_after_set and panel == self.dies_after_set[0] and any(
                c.startswith(f"set {self.dies_after_set[1]} ") for c in self.log):
            raise _FakeCommandError()
        if panel in self.recovery_fails:
            exc = _FakeCommandError()       # as Exception.add_note() leaves it (Python 3.11)
            exc.__notes__ = ["ALL_OFF after the panel query failed: DeviceTimeout"]
            raise exc
        if panel in self.garbled:
            raise _FakeCommandError(**(self.odd_reply or {"received": b"\x00" * 20 + b"\x5a\x00\x00\x01"}))
        if panel in self.empty:
            raise _FakeCommandError()
        if panel in self.wrong_page:
            raise ValueError("the panel answered with another page")
        if panel == self.gone_after_set and self.gone_at is not None:
            if len([c for c in self.log if c == f"label {panel}"]) > self.gone_at:
                raise _FakeCommandError()
        if panel != self.lost_after_set and self.lost_at is not None:
            self.lost = True                    # the first read of another panel after it
            raise ConnectionError("the serial connection was lost")
        if panel == self.forgets_on and self.forget_after is not None:
            if len([c for c in self.log if c == f"label {panel}"]) > self.forget_after:
                return self.forgets_to(self.labels[panel]) if self.forgets_to else _Label()
        return self.labels[panel]

    def set_label(self, panel, code, serial, date):
        self.log.append(f"set {panel} {code} {serial} {date}")
        if panel == self.raises_on:
            raise TimeoutError("no reply")
        if panel == self.no_reply_on:       # the library returns this, it does not raise
            return types.SimpleNamespace(ok=False, failed={panel: "NO_REPLY"})
        # Firmware with the type table answers with the checksum of the type's
        # row. Older firmware (old_firmware) stores the label and keeps its
        # own checksum: what the library's simulator does today.
        checksum = 0x5790 if self.old_firmware else set_panel_type.TYPE_CHECKSUMS.get(
            code, set_panel_type.NEUTRAL_CHECKSUM)
        if panel == self.forgets_on:        # confirmed and read back once, then gone
            self.forget_after = len([c for c in self.log if c == f"label {panel}"]) + 1
        if panel == self.gone_after_set:
            self.gone_at = len([c for c in self.log if c == f"label {panel}"]) + 1
        if panel == self.lost_after_set:
            self.lost_at = len(self.log)
        self.labels[panel] = _Label(code, serial, date, checksum, applied=not self.never_applied)
        return types.SimpleNamespace(ok=True, failed={})


def _run_tool(argv, running=False, never_applied=False):
    opened = {}

    def open_(port=None, **kwargs):
        opened.update(kwargs)
        return _FakeDevice(running, never_applied)

    fake = types.ModuleType("arena_interface")
    fake.Device = types.SimpleNamespace(open=open_)
    saved, saved_sleep = sys.modules.get("arena_interface"), set_panel_type.time.sleep
    sys.modules["arena_interface"] = fake
    set_panel_type.time.sleep = lambda _s: None
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            try:
                code = set_panel_type.main(argv)
            except SystemExit as e:              # argparse, or a refused assignment
                code = e.code
    finally:
        set_panel_type.time.sleep = saved_sleep
        if saved is None:
            del sys.modules["arena_interface"]
        else:
            sys.modules["arena_interface"] = saved
    return code, out.getvalue(), _FakeDevice.last, opened


def test_set_panel_type_tool():
    # Reading never blanks the arena on close and never stops a display.
    code, text, dev, opened = _run_tool(["--show"])
    assert code == 0 and opened["all_off_on_close"] is False, (code, opened)
    quiet = lambda d: "stop" not in d.log and "all_off" not in d.log   # noqa: E731
    assert quiet(dev) and "NOT a type of this firmware" in text, text
    code, text, dev, opened = _run_tool(["--show"], running=True)
    assert code == 1 and "3 panel(s) NOT read" in text and quiet(dev), text
    code, text, dev, opened = _run_tool(["--set", "1-3=205"], running=True)
    assert code == 1 and "Nothing was written" in text and quiet(dev), text
    assert not [c for c in dev.log if c.startswith("set ")], dev.log

    # A dry run writes nothing.
    code, text, dev, opened = _run_tool(["--set", "1-2=204", "3=205"])
    assert code == 0 and "Dry run" in text and "[already so]" in text, text
    assert quiet(dev) and not [c for c in dev.log if c.startswith("set ")], dev.log

    # A write blanks the arena before the first read (all-off, not Stop: the
    # analog and digital outputs stay), keeps serial and date
    # (a label with no date keeps none), dates a new label and skips a panel
    # that is already so, which is still read back.
    code, text, dev, opened = _run_tool(["--set", "1-2=204", "3=205", "--write"], running=True)
    assert code == 0 and "All labels are as asked" in text, text
    assert dev.log[0] == "all_off" and "stop" not in dev.log, dev.log
    today = datetime.date.today()
    assert [c for c in dev.log if c.startswith("set ")] == [
        "set 1 204 1001 None", f"set 2 204 0 {today}"], dev.log
    assert (dev.labels[3].panel_type, dev.labels[3].serial) == (205, 1003)

    # A panel that does not run its configuration fails the run.
    code, text, dev, opened = _run_tool(["--set", "2=204", "--write"], never_applied=True)
    assert code == 1 and "does not run the configuration" in text and "FAILED on panel(s) 2" in text, text

    # The checksum must be the one of the type's own table: that is what
    # shows that the firmware has the type table and took the type. Older
    # firmware stores the label and keeps its checksum: the run fails.
    code, text, dev, opened = _run_tool(["--set", "3=205", "--write"])
    assert code == 0 and "NOTE" not in text, text
    _FakeDevice.old_firmware = True
    try:
        code, text, dev, opened = _run_tool(["--set", "2=204", "--write"])
        assert code == 1 and "NOT as asked: checksum 0x5790 is not the checksum" in text, text
        assert "FAILED on panel(s) 2" in text and "All labels" not in text, text
        # A panel that keeps a stored table: named, not failed, when allowed;
        # and the run says that the firmware's type table was then not checked.
        code, text, dev, opened = _run_tool(["--set", "2=204", "--write", "--allow-other-table"])
        assert code == 1 and "needs a library that reports the panel's type flags" in text, text
        assert "All labels" not in text and "FAILED on panel(s) 2" in text, text
        # ... and it stops a run of several panels at the first one.
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write", "--allow-other-table"])
        assert code == 1 and "Stopped at panel 1. Not tried: 2, 3." in text, text
        assert [c.split()[1] for c in dev.log if c.startswith("set ")] == ["1"], dev.log
        # With a library that reports the type flags, older firmware fails
        # even then.
        saved_label_init = _Label.__init__

        def label_with_flags(self, *a, **k):
            saved_label_init(self, *a, **k)
            self.has_type_table, self.type_known = False, False

        _Label.__init__ = label_with_flags
        try:
            code, text, dev, opened = _run_tool(["--set", "2=204", "--write", "--allow-other-table"])
        finally:
            _Label.__init__ = saved_label_init
        assert code == 1 and "no type table in its firmware" in text, text
        # The waiver at work: the flags say the firmware has the table and
        # knows the type, the checksum is another one (a stored table).

        def label_with_good_flags(self, *a, **k):
            saved_label_init(self, *a, **k)
            self.has_type_table, self.type_known = True, True

        _Label.__init__ = label_with_good_flags
        try:
            code, text, dev, opened = _run_tool(["--set", "2=204", "--write", "--allow-other-table"])
            assert code == 0 and "NOTE: panel(s) 2 do not run" in text, text
            code, text, dev, opened = _run_tool(["--set", "2=204", "--write"])
            assert code == 1 and "checksum 0x5790 is not the checksum" in text, text
        finally:
            _Label.__init__ = saved_label_init
    finally:
        _FakeDevice.old_firmware = False
    # A panel that is already labeled so is judged the same way.
    saved_init = _FakeDevice.__init__

    def init_other(self, running, never_applied):
        saved_init(self, running, never_applied)
        self.labels[3].checksum = 0x1234

    _FakeDevice.__init__ = init_other
    try:
        code, text, dev, opened = _run_tool(["--set", "3=205", "--write"])
    finally:
        _FakeDevice.__init__ = saved_init
    assert code == 1 and "FAILED on panel(s) 3" in text, text

    # An error in the middle of a run: no further write, every panel listed,
    # and the run fails.
    _FakeDevice.raises_on = 2
    try:
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write"])
    finally:
        _FakeDevice.raises_on = None
    assert code == 1 and "panel  2: ERROR, its label is NOT known" in text, text
    assert "Stopped at panel 2. Not tried: 3." in text and "FAILED on panel(s) 2" in text, text
    assert [c.split()[1] for c in dev.log if c.startswith("set ")] == ["1", "2"], dev.log
    assert "Chip id" in text.split("Stopped at panel 2")[1], text      # the listing follows
    # A write the controller does not confirm is as uncertain: the same stop.
    _FakeDevice.no_reply_on = 1
    try:
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write"])
    finally:
        _FakeDevice.no_reply_on = None
    assert code == 1 and "write NOT confirmed" in text and "Not tried: 2, 3." in text, text
    assert [c.split()[1] for c in dev.log if c.startswith("set ")] == ["1"], dev.log

    # An arena with empty positions (bench 10-10: 40 positions, 20 panels): a
    # position with no panel gives no valid reply, all bytes zero. Every
    # position must answer unless --expect names the fitted panels, for
    # --show and for a write alike (a fitted panel that is dead reads the
    # same as an empty position).
    stores = lambda d: [c.split()[1] for c in d.log if c.startswith("set ")]   # noqa: E731
    _FakeDevice.empty = (3,)
    try:
        code, text, dev, opened = _run_tool(["--show"])
        assert code == 1 and "name the panels that are fitted with --expect" in text, text
        code, text, dev, opened = _run_tool(["--show", "--expect", "1-2"])
        assert code == 0 and "1 position(s) outside --expect gave no answer" in text, text
        code, text, dev, opened = _run_tool(["--show", "--expect", "1-3"])
        assert code == 1 and "1 panel(s) gave no answer: position(s) 3." in text, text
        # A write with no --expect: the silent position stops it before a store.
        code, text, dev, opened = _run_tool(["--set", "1-2=204", "--write"])
        assert code == 1 and not stores(dev) and "Without --expect every position must answer" in text, text
        code, text, dev, opened = _run_tool(["--set", "1-2=204", "--write", "--expect", "1-2"])
        assert code == 0 and stores(dev) == ["1", "2"], text
        assert "1 position(s) outside --set and --expect gave no answer" in text, text
        assert "All labels are as asked" in text, text
        # Fewer panels written than fitted: the others must answer, before and after.
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write", "--expect", "1-2"])
        assert code == 0 and "The 1 other panel(s) of --expect answered; their labels were not checked." in text, text
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write", "--expect", "1-3"])
        assert code == 1 and not stores(dev) and "named in --expect and gives no answer" in text, text
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write", "--expect", "1-3"])
        assert code == 1 and not stores(dev), text
        # An empty position and a named panel that answers no more at the end:
        # both are said, the run fails, and it does not claim success.
        _FakeDevice.gone_after_set = 2
        try:
            code, text, dev, opened = _run_tool(["--set", "1-2=204", "--write", "--expect", "1-2"])
        finally:
            _FakeDevice.gone_after_set = None
        assert code == 1 and "Position(s) 2 gave NO ANSWER" in text, text
        assert "1 position(s) outside --set and --expect gave no answer" in text, text
        assert "All labels are as asked" not in text, text
        # A panel that answers wrongly is not an empty position, expected or not.
        _FakeDevice.wrong_page = (2,)
        try:
            code, text, dev, opened = _run_tool(["--show", "--expect", "1"])
            assert code == 1 and "READ FAULT" in text and "1 panel(s) NOT read: position(s) 2." in text, text
        finally:
            _FakeDevice.wrong_page = ()
    finally:
        _FakeDevice.empty = ()
    # A fitted panel that stops answering after the only panel named passed
    # (a return path lost downstream: all bytes zero) fails a write with no
    # --expect, and one whose --expect names it.
    _FakeDevice.gone_after_set = 1                  # panel 1 itself: named, gone at the end
    try:
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write"])
    finally:
        _FakeDevice.gone_after_set = None
    assert code == 1 and "Position(s) 1 gave NO ANSWER" in text, text
    # A fitted panel that is NOT named and stops answering once another
    # panel's label is stored (a return path lost downstream) fails the run
    # with no --expect and with an --expect that names it; it passes only
    # when --expect leaves it out.
    _FakeDevice.dies_after_set = (2, 1)
    try:
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write"])
        assert code == 1 and stores(dev) == ["1"] and "Position(s) 2 gave NO ANSWER" in text, text
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write", "--expect", "1-2"])
        assert code == 1 and "Position(s) 2 gave NO ANSWER" in text, text
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write", "--expect", "1", "--expect", "3"])
        assert code == 0 and "1 position(s) outside --set and --expect gave no answer" in text, text
    finally:
        _FakeDevice.dies_after_set = None
    # A panel named in --set and not in --expect must answer as well.
    _FakeDevice.gone_after_set = 3
    try:
        code, text, dev, opened = _run_tool(["--set", "3=204", "--write", "--expect", "1-2"])
    finally:
        _FakeDevice.gone_after_set = None
    assert code == 1 and stores(dev) == ["3"] and "Position(s) 3 gave NO ANSWER" in text, text
    # A link lost after the only panel named passed its check: the listing
    # cannot prove the others, and the run fails.
    _FakeDevice.lost_after_set = 1
    try:
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write"])
        assert code == 1 and "Read FAULT in the listing above" in text, text
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write", "--expect", "1"])
        assert code == 1 and "Read FAULT in the listing above" in text, text
    finally:
        _FakeDevice.lost_after_set = None
    with contextlib.redirect_stderr(io.StringIO()):
        code, text, dev, opened = _run_tool(["--set", "1=204", "--expect", "1"])
    assert code == 2, (code, text)                       # --expect goes with --show or --write
    # Not an empty position: bytes that came and fail the check (a damaged
    # return path), another count of zero bytes, another status or command,
    # and a silent position after which the library's recovery failed. Each
    # fails, also outside --expect and as the last position.
    odd = [None, {"received": b"\x00"}, {"received": b"\x00" * 23}, {"received": b"\x00" * 25},
           {"status": 2}, {"opcode": 0xD6}, {"text": "no reply"}]
    for kwargs in odd:
        _FakeDevice.garbled, _FakeDevice.odd_reply = (3,), kwargs
        try:
            code, text, dev, opened = _run_tool(["--show", "--expect", "1-2"])
            assert code == 1 and "READ FAULT" in text and "position(s) 3." in text, (kwargs, text)
            code, text, dev, opened = _run_tool(["--set", "1-2=204", "--write", "--expect", "1-2"])
            assert code == 1 and not stores(dev) and "Nothing was written" in text, (kwargs, text)
            assert "panel  3: not read" in text, (kwargs, text)
        finally:
            _FakeDevice.garbled, _FakeDevice.odd_reply = (), None
    _FakeDevice.recovery_fails = (3,)
    try:
        code, text, dev, opened = _run_tool(["--show", "--expect", "1-2"])
        assert code == 1 and "ALL_OFF after the panel query failed" in text, text   # the note is printed
        code, text, dev, opened = _run_tool(["--set", "1-2=204", "--write", "--expect", "1-2"])
        assert code == 1 and not stores(dev) and "ALL_OFF after the panel query failed" in text, text
    finally:
        _FakeDevice.recovery_fails = ()
    _FakeDevice.recovery_fails = (1,)                # on the panel named: the note is still printed
    try:
        code, text, dev, opened = _run_tool(["--set", "1=204", "--write"])
        assert code == 1 and not stores(dev) and "ALL_OFF after the panel query failed" in text, text
    finally:
        _FakeDevice.recovery_fails = ()
    # A range that is cut short or reversed is refused, not read as less.
    for bad in ("1-", "-2", "2-1", "1-2-3", "0-2", "1-4", "x"):
        code, text, dev, opened = _run_tool(["--show", "--expect", bad])
        assert code not in (0, 1) and not [c for c in dev.log if c.startswith("label ")], (bad, code, dev.log)
    # Several --expect add up: a silent panel of the first one still fails.
    code, text, dev, opened = _run_tool(["--show", "--expect", "1", "--expect", "2-3"])
    assert code == 0, text
    _FakeDevice.empty = (1,)
    try:
        code, text, dev, opened = _run_tool(["--show", "--expect", "1", "--expect", "2-3"])
        assert code == 1 and "position(s) 1." in text, text
    finally:
        _FakeDevice.empty = ()

    # A panel that does not prove its type stops the run as well: the arena
    # may run the wrong firmware, and more writes would not help.
    _FakeDevice.old_firmware = True
    try:
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write"])
    finally:
        _FakeDevice.old_firmware = False
    assert code == 1 and "Stopped at panel 1. Not tried: 2, 3." in text, text
    assert [c.split()[1] for c in dev.log if c.startswith("set ")] == ["1"], dev.log

    # A code without a row (--allow-unknown-code): the panel must then run
    # the neutral scan, and --allow-other-table does not waive that.
    code, text, dev, opened = _run_tool(["--set", "2=304", "--write", "--allow-unknown-code"])
    assert code == 0 and "checksum 0x2251" in text and "NOTE" not in text, text
    _FakeDevice.old_firmware = True
    try:
        code, text, dev, opened = _run_tool(["--set", "2=304", "--write", "--allow-unknown-code",
                                             "--allow-other-table"])
    finally:
        _FakeDevice.old_firmware = False
    assert code == 1 and "not the checksum of the neutral scan" in text, text

    # The final listing is compared with what was asked: a panel that passed
    # its check and reads otherwise at the end fails the run.
    _FakeDevice.forgets_on = 2
    try:
        code, text, dev, opened = _run_tool(["--set", "2=204", "--write"])
    finally:
        _FakeDevice.forgets_on = None
    assert code == 1 and "the listing reads otherwise: no label" in text, text
    assert "FAILED on panel(s) 2" in text and "All labels" not in text, text

    # The final check is the whole check: the label intact, but another
    # checksum, type flags that say no, or another chip, fail the run too.
    def changed(**fields):
        def make(label):
            new = copy.copy(label)
            for k, v in fields.items():
                setattr(new, k, v)
            return new
        return make

    # With the waiver, a checksum that is right at the check and another one
    # in the listing is not proven (no type flags from the library): failed.
    _FakeDevice.forgets_on, _FakeDevice.forgets_to = 2, staticmethod(changed(checksum=0x5790))
    try:
        code, text, dev, opened = _run_tool(["--set", "2=204", "--write", "--allow-other-table"])
    finally:
        _FakeDevice.forgets_on, _FakeDevice.forgets_to = None, None
    assert code == 1 and "the listing reads otherwise: checksum 0x5790" in text, text
    assert "All labels" not in text and "FAILED on panel(s) 2" in text, text

    for change, says in ((changed(checksum=0x2251), "checksum 0x2251 is not the checksum"),
                         (changed(has_type_table=True, type_known=False),
                          "the panel reports the type as not known"),
                         (changed(chip_id="FFFFFFFFFFFFFFFF"), "another chip answers")):
        _FakeDevice.forgets_on, _FakeDevice.forgets_to = 2, staticmethod(change)
        try:
            code, text, dev, opened = _run_tool(["--set", "2=204", "--write"])
        finally:
            _FakeDevice.forgets_on, _FakeDevice.forgets_to = None, None
        assert code == 1 and "the listing reads otherwise: " + says in text, (says, text)
        assert "FAILED on panel(s) 2" in text and "All labels" not in text, text

    # A panel that reports a failed store: nothing is written at all (its
    # label is not known, and a new one would replace serial and date).
    _FakeDevice.store_failed_on = 2
    try:
        code, text, dev, opened = _run_tool(["--set", "1-3=204", "--write"])
    finally:
        _FakeDevice.store_failed_on = None
    assert code == 1 and "reports a FAILED store" in text and "Nothing was written" in text, text
    assert not [c for c in dev.log if c.startswith("set ")], dev.log

    # --set given twice adds up (and a panel named twice is still refused).
    code, text, dev, opened = _run_tool(["--set", "1=204", "--set", "2=204"])
    assert code == 0 and "panel  1:" in text and "panel  2:" in text, text
    code, text, dev, opened = _run_tool(["--set", "1=204", "--set", "1=205"])
    assert "named twice" in str(code), code

    # Unclear requests are refused before anything is opened for writing.
    code, text, dev, opened = _run_tool(["--set", "1=304", "--write"])
    assert code not in (0, None) and "304 is not a panel type" in str(code), code
    for argv in (["--show", "--set", "1=205"], ["--show", "--write"], [], ["--sh"],
                 ["--set", "1=205", "--wr"]):
        with contextlib.redirect_stderr(io.StringIO()):
            code, text, dev, opened = _run_tool(argv)
        assert code == 2, (argv, code)


def main():
    tests = [test_assemble_pages, test_newest_series_release,
             test_release_build_has_no_default_type, test_type_codes_match_the_firmware_table,
             test_set_panel_type_tool]
    for t in tests:
        t()
        print("ok  " + t.__name__)
    print("OK: {} tests".format(len(tests)))


if __name__ == "__main__":
    main()
