#!/opt/homebrew/bin/python3.14
"""Second version of the panel dimming page (2026-12-21 evening), for readers outside the bench work.

Takes the 10-10 session's page as it is (panel-dim-report-2026-12-21.html, not changed) and writes
panel-dim-report-2026-12-21-v2.html beside this script:
  - a plainer top: summary box, word list, reworded tiles;
  - the first figure replaced by 00_explainer_v2.png (explainer_fig_v2.py);
  - the read-backs figure and the Persistent / One-shot figure replaced (small_figs_v2.py): titles that ran into
    each other, and the step between two rows explained;
  - wording that only makes sense inside the bench sessions replaced;
  - results of the afternoon of 2026-12-21 added at the end of section 7.
Every replacement must match exactly once, or the script stops.

Run:  python3.14 make_page_v2.py [first edition .html]
(without the argument: panel-dim-report-2026-12-21.html in the folder above this one)
"""
import base64
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), "panel-dim-report-2026-12-21.html")
FIG = os.path.join(HERE, "00_explainer_v2.png")
DST = os.path.join(HERE, "panel-dim-report-2026-12-21-v2.html")

t = open(SRC, encoding="utf-8").read()


def need(ok, what):
    if not ok:
        raise SystemExit("make_page_v2: " + what)       # not an assert: python -O must not skip the checks


def rep(a, b, n=1):
    global t
    need(t.count(a) == n, f"{t.count(a)} matches, wanted {n}: {a[:70]!r}")
    t = t.replace(a, b)


def swap_figure(k, png, caption_starts):
    """put a new picture in place of image k, after checking by its caption that it is the figure meant"""
    global t
    need(t.count(ims[k]) == 1, f"image {k} is in the page {t.count(ims[k])} times")
    cap = t[t.index(ims[k]):].split("<figcaption>", 1)[1]
    need(cap.startswith(caption_starts), f"image {k} is not the figure expected: {cap[:60]!r}")
    t = t.replace(ims[k], "data:image/png;base64," + base64.b64encode(open(os.path.join(HERE, png), "rb").read()).decode())


# ------------------------------------------------------------------ head
rep("</title>", '</title><meta name="claude:search" content="Bench report on a dimming firmware for LED display panels. '
    'It explains how a range setting halves the light per step while keeping 15 gray levels, and shows what a light sensor '
    'and a fast photodetector measured: pulse shapes, range linearity, trigger timing and an overnight test. '
    'A single scrolling page with charts and tables; a lab measurement report or explainer.">')
rep("code{font-family:ui-monospace,Menlo,monospace;font-size:.92em}",
    "code{font-family:ui-monospace,Menlo,monospace;font-size:.92em}\n"
    ".box{background:var(--card);border:1px solid var(--line);border-left:4px solid var(--acc);border-radius:10px;padding:8px 20px 10px;margin:18px 0}\n"
    ".box h3{margin:8px 0 2px;font-size:18px}.box ul{margin:8px 0;padding-left:20px}.box li{margin:7px 0}\n"
    "details{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:10px 16px;margin:14px 0}\n"
    "summary{cursor:pointer;font-weight:600}details table{margin-top:10px}")

# ------------------------------------------------------------------ top
rep('<p class="sub">G6 arena 10-10 v2.1.2, 20 panels · panel test images from <code>mreiser/panel-dim-linear</code> · bench work 2026-12-20 and 21 · LAB-286</p>',
    '<p class="sub">G6 LED arena with 20 four-color panels of two versions (v0.5: violet, blue, yellow and orange-red LEDs; v0.4: violet, blue, green and yellow-orange) · bench measurements of 2026-12-20 and 21 · test firmware, not yet in a release</p>')

need(t.count('<p class="lead">') == 1 and t.count('<nav>') == 1, "the first edition's top is not one lead paragraph before one <nav>")
i = t.index('<p class="lead">'); j = t.index('<nav>')
need(i < j and t[i:j].count("<p") == 1, "more than the lead paragraph stands between the title and <nav>")
t = t[:i] + '''<p class="lead">Until now a G6 panel could not be made very dim and still show correct gray levels: below a certain brightness the light was no longer proportional to the setting. The new panel firmware adds one brightness setting per frame, the <b>range</b>. Each range step cuts the light to about half, from full brightness down to about 1/64, and all 15 gray levels stay available at every step.</p>
<div class="box"><h3>In short</h3>
<ul>
<li><b>What is new.</b> One number per frame, the range, from 0 (full brightness) to 6 (about 1/64). The gray level of each pixel (0 to 15) works the same way in every range.</li>
<li><b>Why the duty cycle goes away.</b> Until now every frame carried a duty cycle (0 to 255) beside the gray levels. That was intuitive, but both settings changed the same thing, how long an LED is lit, so they overlapped far too much, and at low duty the gray levels were no longer proportional. The range replaces the duty cycle and gives a more straightforward scheme: the gray level sets the contrast inside the pattern, pixel by pixel, and the range sets the brightness of the whole frame.</li>
<li><b>How much brightness control.</b> In the typical setting (One-shot mode at one frame rate) gray level and range together span about <b>1 : 960</b> in brightness: 15 gray levels × 64, the factor between range 0 and range 6. Pushed to the extremes, with Persistent mode at the bright end and One-shot at a low frame rate at the dim end, the span is about <b>1 : 10,000</b>. The dimmest step measured so far (range 6, gray level 1, 200 frames a second) is 1/939 of the brightest frame at the same frame rate, which is about 1/4,700 of normal full brightness (Persistent mode shows a frame five times as often). It is still visible by eye in all four colors (one observer; violet is very dim). At 100 frames a second it would be about 1/9,400 (computed, not measured).</li>
<li><b>How exact the steps are.</b> At ranges 1 to 4 the light, summed over the four colors, is within 5 % of the exact value (1/2, 1/4, 1/8 and 1/16 of range 0) on both versions of the panel, and the gray levels stay proportional within 2 % (light sensor, Persistent mode). On the photodetector the panel gives the light that the firmware's timing predicts within 1.5 % (ranges 1 and 4, a v0.5 panel). One color alone can be further off at range 4: violet reads about 10 % low on the v0.5 panels.</li>
<li><b>Ranges 5 and 6: more dimming, somewhat less linear.</b> Ranges 5 and 6 (1/32 and 1/64) are offered because they give more dimming, and they are somewhat less linear: summed over the colors, range 5 is within 2 % and range 6 is 6 to 11 % too bright; one color alone is up to 12 % off at range 5 and up to about 25 % off at range 6 (v0.5 panels). The reason is the length of the light pulses. The first 13 to 39 ns of a pulse give almost no light (the dead time, different for each color), and at these ranges the useful part after that is only 7 to 33 ns on the v0.5 panels, one to five steps of the panel's 6.67 ns clock. A pulse can only be a whole number of clock steps long, so an exact halving is no longer possible, and the rounding differs by color. The v0.4 panels show this most in violet, which has the shortest pulses of all: 23 % low, 31 % low and 36 % high at ranges 4, 5 and 6.</li>
<li><b>Timing.</b> For two-photon imaging a panel can be lit only in short bursts that follow a trigger signal (Triggered mode). After each trigger edge one row is lit, typically until the set time plus about 1.3 µs, and then the panel is dark until the next edge. A few rows in a thousand start 2 to 5 µs late and end that much later, so the trigger period needs a margin (<a href="#pd">section 4</a>).</li>
<li><b>Reliability.</b> In a night of mixed use on all 20 panels, 1,080 test trials ran on the first test build (ranges 0 to 4): every trial passed its limit, the largest deviation from the expected light was 3.5 %, and no panel reported an error. The newer build, which adds ranges 5 and 6, runs on all 20 panels since but has not had its overnight test yet.</li>
<li><b>Status.</b> This is test firmware on one arena. The arena controller and Arena Studio do not send a range yet, so it is not in a release. Known limits are in <a href="#open">section 7</a>.</li>
</ul></div>
<details><summary>Words used on this page</summary>
<div class="tw"><table><tbody>
<tr><td><b>Panel</b></td><td>A board of 20 × 20 LEDs in four colors.</td></tr>
<tr><td><b>Row</b></td><td>The panel is lit one row at a time. A row here is the group of 20 LEDs that are driven together, 5 of each color; on the board they sit in a band two LED lines high. The four colors of a row are lit one after the other.</td></tr>
<tr><td><b>Gray level</b></td><td>The brightness of one pixel, 0 to 15, set by the pattern.</td></tr>
<tr><td><b>Range</b></td><td>The new brightness setting for a whole frame, 0 to 6. Each step is about half the light.</td></tr>
<tr><td><b>Table</b></td><td>Four numbers, one per LED color: how long that color is lit in each row at full brightness. It balances the colors. Triggered mode can use a shorter table.</td></tr>
<tr><td><b>Display modes</b></td><td><b>Persistent</b>: the frame is shown again and again, 1000 times a second. <b>One-shot</b>: each frame is shown once, so brightness follows the frame rate. <b>Triggered</b>: one row is shown per edge of a trigger signal (for two-photon line sync). <b>Gated</b>: the panel is lit while a gate signal is high; a row that has started is finished, so light can go on for up to about 50 µs after the gate falls.</td></tr>
<tr><td><b>Normal full brightness</b></td><td>Persistent mode, range 0, gray level 15.</td></tr>
<tr><td><b>Model</b></td><td>The light that the firmware's timing predicts. "Within 1.5 % of the model" means the panel does what the firmware intends.</td></tr>
<tr><td><b>Dead time</b></td><td>The first 13 to 39 ns of a pulse, in which an LED gives almost no light. It is a value fitted from the light measurements, it differs by color, and the firmware allows for it.</td></tr>
<tr><td><b>range2, floor2</b></td><td>Names of the two test builds of the firmware. <code>range2</code> has ranges 0 to 4; <code>floor2</code>, the newer one, has ranges 0 to 6.</td></tr>
</tbody></table></div></details>
''' + t[j:]

rep("<div class=\"card\"><b>7 ranges × 15 levels</b><span>Range 0 to 6 (full to 1/64). The number of gray levels does not shrink at dim ranges.</span></div>",
    "<div class=\"card\"><b>7 ranges × 15 gray levels</b><span>Range 0 to 6 (full to about 1/64). The number of gray levels does not shrink at dim ranges.</span></div>")
rep("<div class=\"card\"><b>1,080 trials, 0 out</b><span>Overnight soak of all display modes on 20 panels; none outside the 5 % limit, no panel error counter moved.</span></div>",
    "<div class=\"card\"><b>1,080 trials, none out of limit</b><span>Overnight test of all display modes on 20 panels, on the first test build (ranges 0 to 4): every trial within its limit (largest deviation 3.5 %), no panel error counter moved.</span></div>")
rep("<div class=\"card\"><b>Within 1.5 % of design</b><span>Measured light against the panel's design model at ranges 1 and 4; 3.5 % at range 5. Range 6: violet and blue 16 to 20 % high.</span></div>",
    "<div class=\"card\"><b>Light as predicted, within 1.5 %</b><span>Measured light against what the firmware's timing predicts, at ranges 1 and 4; within 3.5 % at range 5. At range 6 violet and blue are 16 to 20 % brighter than predicted.</span></div>")
rep("<div class=\"card\"><b>Dark between rows</b><span>In Triggered mode a row is lit",
    "<div class=\"card\"><b>Dark between trigger edges</b><span>In Triggered mode a row is lit")

# ------------------------------------------------------------------ section 1
rep("<li><b>Table</b> (Triggered mode): the base pulse width for each of the four LED colors. A shorter table makes the whole row shorter, so a faster trigger fits.</li>",
    "<li><b>Table</b>: the base pulse width for each of the four LED colors (four numbers, set once for a type of panel). It balances the colors. Triggered mode can use a shorter table, which makes the whole row shorter so that a faster trigger fits.</li>")
rep("so a lower frame rate gives proportionally less light.</p>",
    "so a lower frame rate gives proportionally less light.</p>"
    "<p><b>How to read the figure.</b> Panel A is the light of <b>one row</b> of the panel after one trigger edge: the same short pattern, a slot, 15 times. A row is a group of 20 LEDs that are driven together; the test pattern lit up to 10 of them. "
    "Panel B zooms in on two slots: inside a slot the four LED colors are lit one after the other, never together, and that gives the four heights. "
    "Panels C, D and E show what the gray level, the range and the table each change, with the yellow LEDs alone.</p>")

# first figure: new picture, new words
ims = re.findall(r'data:image/png;base64,[A-Za-z0-9+/=]+', t)
need(len(ims) == 18, f"{len(ims)} images in the first edition, wanted 18")
old12 = "For comparison: the same row in Persistent and One-shot mode (scope triggered on the light itself)."
# the explainer (index 0), the read-backs figure (2) and the Persistent / One-shot figure (12)
swap_figure(0, os.path.basename(FIG), "One trigger edge, one row.")
swap_figure(2, "02_soak_temps_counters_v2.png", "Run 3. Left: panel temperatures")
swap_figure(12, "13_pd_persistent_oneshot_v2.png", old12)
new12 = ("For comparison: two rows that follow each other, in Persistent and in One-shot mode (scope triggered on the light itself; "
         "the Persistent record was chosen to start on a row of the same height as the One-shot record). "
         "The step of 7 % after 46 µs is the change from one row to the next row of the same panel: other LEDs, which the detector does not see equally well. "
         "It is not a change in the light of one LED, and no other panel was lit. The record ends before the second row does.")
rep("<figcaption>" + old12 + "</figcaption>", "<figcaption>" + new12 + "</figcaption>")
m = re.search(r'<img alt="For comparison: the same row in Persistent[^"]*"', t)
need(m and t.count(m.group(0)) == 1, "alt text of the Persistent / One-shot figure")
t = t.replace(m.group(0), '<img alt="Two rows of panel 3 that follow each other, in Persistent and in One-shot mode: 15 pulses of one row, then the first 11 pulses of the next row, 7 % lower"')
old_cap = "One trigger edge, one row. Every trace is a real measurement on panel 3: A, a full row with all colors; B, each color's pulse inside a slot; C, gray level; D, range; E, table."
new_cap = ("How one row is lit. Every trace is a single real measurement on panel 3 (of each set of records, the one with the most light; time zero is computed from the signal generator, the trigger line was not recorded). A: one trigger edge lights one row (a group of 20 LEDs; up to 10 of them lit by this test pattern) as 15 equal slots. "
           "B: two slots of the same record, zoomed; the four LED colors are lit one after the other, which gives the four heights. C: gray level. D: range. E: table.")
rep("<figcaption>" + old_cap + "</figcaption>", "<figcaption>" + new_cap + "</figcaption>")
m = re.search(r'<img alt="One trigger edge, one row\.[^"]*"', t)
need(m and t.count(m.group(0)) == 1, "alt text of the first figure")
t = t.replace(m.group(0), '<img alt="How one row of the panel is lit after a trigger edge, and what gray level, range and table change (five measured panels A to E)"')

rep("<tr><td>On which image</td><td>all</td><td>all</td><td>all</td><td>all</td><td>all</td><td>floor2 only</td><td>floor2 only</td><td></td></tr>",
    "<tr><td>In which test build</td><td>both</td><td>both</td><td>both</td><td>both</td><td>both</td><td>newer (floor2)</td><td>newer (floor2)</td><td></td></tr>")

# ------------------------------------------------------------------ sections 2 to 5
rep("<th>Panel image</th>", "<th>Firmware build</th>")
rep("<p>All 20 panels ran the range image for six hours", "<p>All 20 panels ran the first range build (<code>range2</code>, ranges 0 to 4) for six hours")
rep("<td>a bug in my script (read-back while a frame showed)</td>", "<td>a bug in the test script, not the panel (read-back while a frame showed)</td>")
rep("<td>a bug in my script (frame-pacing race)</td>", "<td>a bug in the test script, not the panel (frame-pacing race)</td>")
rep("<h3>3.2 This morning: the brightness ladder on panel 3 (One-shot)</h3><p>With the floor2 image on panel 3,",
    "<h3>3.2 The brightness ladder on panel 3 (One-shot, morning of Dec 21)</h3><p>With the newer build (<code>floor2</code>) on panel 3,")
rep("<td>1/939 of One-shot 200 /s at range 0, level 15; about 1/4,700 of Persistent at range 0, level 15</td>",
    "<td>1/939 of One-shot 200 /s at range 0, level 15; about 1/4,700 of Persistent at range 0, level 15 (Persistent shows the frame 1000 times a second, five times as often)</td>")
rep("<td>Ranges 0 to 4 on floor2 against the range2 image</td>", "<td>Ranges 0 to 4 on the newer build (floor2) against the first (range2)</td>")
rep("<td>Derived, falling edge</td>", "<td>Table at 1/3 (\"derived\"), falling edge</td>")
rep("<td>Standard, falling edge</td>", "<td>Standard table, falling edge</td>")
rep("<td>TB, falling edge</td>", "<td>Short test table, falling edge</td>")
rep("<td>TB, rising edge</td>", "<td>Short test table, rising edge</td>")
rep("<h3>4.6 The panel session's own analysis</h3><p>The session that writes the panel firmware analyzed the same records independently, row by row, against its design model. Its numbers are the reference where they exist; the two analyses agree within 2 %.</p>",
    "<h3>4.6 A second, independent analysis</h3><p>The same records were analyzed a second time, independently, on the firmware side of the project: row by row against the firmware's timing model. Those numbers are the reference where they exist; the two analyses agree within 2 %.</p>")
rep("<th>Design model</th>", "<th>Model (what the firmware's timing predicts)</th>")
rep("\"Model\" is what the panel image is designed to give.</p>", "\"Model\" is what the firmware's timing predicts.</p>")

# ------------------------------------------------------------------ section 7
rep("<li><b>A capture fault in my script spoiled about half of each timing set.</b>", "<li><b>A fault in the capture script spoiled about half of each timing set.</b>")
rep("The panel session reads the cause in the panel source: the panel polls the trigger pin for at most 1 ms at a time, and an edge that comes between two polls (about 25 µs, their estimate) is lost.",
    "The cause was found in the panel firmware source: the panel polls the trigger pin for at most 1 ms at a time, and an edge that comes between two polls (about 25 µs, an estimate) is lost.")
rep("this was not tested with a changed panel image. Not fixed (Linear LAB-237); a fix needs a new panel image. Figure: <code>report-2026-12-21/panel-session-pd-results/trig-sweep.png</code>.</li>",
    "A changed build that reads the pin's edge latch was tried once on one panel later that day: with its option switched on it lost no edge at any of 135 trigger periods. That change is set aside for now and is not in the test builds; the issue is filed as known (panel firmware issue 42, Linear LAB-237). In a running 8 kHz trigger train no missed edge was seen; the first edge after a pause can be lost.</li>")
rep("so they show dark on these test images. The controller command", "so they show dark on these test builds. The controller command")
rep('<p class="note">Sources:',
    '<h3>Added later on 2026-12-21, after the measurements above</h3>\n<ul>\n'
    '<li><b>All 20 panels now run the newer build</b> (<code>floor2</code>), on both versions of the four-color panel (LED sets v0.4 and v0.5). With the standard tables, the summed light in Persistent and Gated mode is within 5 % of an exact halving down to range 5 and 6 to 11 % too bright at range 6 (light sensor, one panel of each version).</li>\n'
    '<li><b>Triggered mode with a short table: use ranges 0 to 4.</b> With the table at 1/3 the pulses are already close to the LEDs\' dead time, so at ranges 5 and 6 they cannot get shorter and the light is 1.2 to 2.7 times the halving. The color balance moves from range 4 on, so use ranges 0 to 3 where color matters. This is documented as a known limit and will not be changed.</li>\n'
    '<li><b>Whole arena lit at once: only a short run so far.</b> 15 of 40 planned mixed trials ran, all 15 within their light limits. The first attempt stopped at its own 3 % check (One-shot read 3.3 % brighter than expected from Persistent; not explained), and that one limit was set to 5 % for the second attempt. In 5 of the last 8 trials the sending computer was late with many frames, and the panels\' error counters were not read after the trials. The overnight test has not been repeated on the newer build.</li>\n'
    '<li>The firmware change is open for review as panel firmware pull request 43 (branch <code>mreiser/panel-dim-linear</code>).</li>\n'
    '</ul>\n<p class="note">Sources:')
rep("Text version: <code>panel-dim-report-2026-12-21.md</code>.</p>",
    "Text version of the first edition: <code>panel-dim-report-2026-12-21.md</code>. "
    "Second edition, 2026-12-21 evening: plainer summary at the top, first figure redrawn (<code>explainer_fig_v2.py</code>), two more figures redrawn (<code>small_figs_v2.py</code>), wording, and the later results in section 7.</p>")

open(DST, "w", encoding="utf-8").write(t)
print("wrote", DST, len(t), "bytes")
left = [w for w in ("my script", "panel session", "LAB-286", "panel image", "session that") if w in t]
print("left over:", left)
