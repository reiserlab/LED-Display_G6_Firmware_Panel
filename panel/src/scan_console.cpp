// LAB-286 — USB console commands for the bank-window scan mode. See
// scan_console.h.

#include "scan_console.h"

#include <stdlib.h>
#include "scan_config.h"
#include "bank_store.h"
#include "display.h"
#include "display_scan_twopio.h"
#include "scan_build.h"
#if PANEL_CONSOLE
#include <string.h>
#include <pico/time.h>
#include "message.h"
#include "protocol.h"
#endif

// The LED type of a bank depends on the panel type (v0.4: violet, blue,
// green, yellow-orange; v0.5: violet, blue, yellow, orange-red), so the
// console names banks by number (T0..T3).

static void print_scan_config() {
    const ScanConfig &cfg = scan_config_requested();
    Serial.print("type code in use: ");
    Serial.println(scan_config_requested().type_code);
    Serial.println(BankStore::type_known() ? "panel type: known (a row of panel_types.h is in use)"
                                           : "panel type: NONE (neutral scan; frames get PE06)");
    Serial.print("dead times (ns):");
    for (int k = 0; k < Bank::kNumBanks; k++) { Serial.print(' '); Serial.print(cfg.dead_ns[k]); }
    Serial.println();
    Serial.print("scan mode: ");
    Serial.print(cfg.mode == ScanMode::BankWindows ? "bank windows" : "one LED type (all columns in every window)");
    Serial.println(scan_config_applied() ? "" : " (pending: core 1 applies it before its next frame)");
    Serial.print("windows (ns at level 15, range 0):");
    for (int k = 0; k < Bank::kNumBanks; k++) {
        Serial.print(" T"); Serial.print(k); Serial.print('='); Serial.print(cfg.window_ns[k]);
    }
    Serial.print("  sum="); Serial.print(Bank::window_total_ns(cfg.window_ns));
    Serial.println();
    if (cfg.trig_set) {
        Serial.print("Triggered table (ns at level 15, range 0, set with 0x07):");
        for (int k = 0; k < Bank::kNumBanks; k++) { Serial.print(' '); Serial.print(cfg.trig_ns[k]); }
        Serial.print("  sum="); Serial.print(Bank::window_total_ns(cfg.trig_ns));
        Serial.println(scan_trig_rising(cfg) ? "  trigger edge: rising" : "  trigger edge: falling");
    } else {
        Serial.println("Triggered table: not set (standard windows / 3, trigger edge: falling)");
    }
}

static void print_request_error(ScanConfigResult r) {
    switch (r) {
        case ScanConfigResult::WindowTooLong:
            Serial.print("ERR: each window must be 0.."); Serial.print(Bank::kMaxWindowNs);
            Serial.println(" ns");
            break;
        case ScanConfigResult::TotalTooLong:
            Serial.print("ERR: the four windows may sum to at most "); Serial.print(Bank::kMaxTotalNs);
            Serial.println(" ns (20 rows must fit the 1 ms refresh)");
            break;
        case ScanConfigResult::QueueFull:
            Serial.println("ERR: previous request not yet applied; try again");
            break;
        case ScanConfigResult::Ok:
            break;
    }
}

// Parse exactly four comma-separated non-negative integers (ns) into w[].
static bool parse_windows(const char *s, uint16_t w[Bank::kNumBanks]) {
    for (int k = 0; k < Bank::kNumBanks; k++) {
        while (*s == ' ') s++;
        char *end = nullptr;
        long v = strtol(s, &end, 10);
        if (end == s || v < 0 || v > 65535) return false;
        w[k] = (uint16_t)v;
        s = end;
        while (*s == ' ') s++;
        if (k < Bank::kNumBanks - 1) {
            if (*s != ',') return false;
            s++;
        }
    }
    return *s == '\0';
}

bool scan_console_command(const String &line) {
    if (line.length() == 0) return false;
    char c = line.charAt(0);
    if (c != 'B' && c != 'W' && c != 'Y') return false;
    String arg = line.substring(1);
    arg.trim();

    if (arg.length() == 0) {           // 'B', 'W' or 'Y' alone: status
        print_scan_config();
        return true;
    }

    if (c == 'Y') {                    // run a panel type's row for this session
        bool digits = arg.length() <= 5;
        for (unsigned i = 0; digits && i < arg.length(); i++) digits = isDigit(arg.charAt(i));
        long code = digits ? arg.toInt() : 0;
        if (code <= 0 || code > 65535 || !BankStore::use_type_for_session((uint16_t)code)) {
            Serial.println("ERR: usage Y<code>, a panel type of panel_types.h: 103, 204, 205, 900"
                           " (a known code refused: scan request queue full, send it again)");
            return true;
        }
        print_scan_config();
        return true;
    }

    // As the 0x05 command: a panel with no known type keeps the neutral scan.
    if (!BankStore::type_known()) {
        Serial.println("ERR: no panel type; set one first (Y<code>, or the label)");
        return true;
    }
    ScanConfig cfg = scan_config_requested();
    if (c == 'B') {
        if (arg == "0")      cfg.mode = ScanMode::OneType;
        else if (arg == "1") cfg.mode = ScanMode::BankWindows;
        else { Serial.println("ERR: usage B (status), B0 (one LED type), B1 (bank windows)"); return true; }
    } else {
        if (!parse_windows(arg.c_str(), cfg.window_ns)) {
            Serial.println("ERR: usage W<t0>,<t1>,<t2>,<t3> in ns, e.g. W4200,5500,12700,22500");
            return true;
        }
    }
    ScanConfigResult r = scan_config_request(cfg);
    if (r != ScanConfigResult::Ok) { print_request_error(r); return true; }
    print_scan_config();
    return true;
}


#if PANEL_CONSOLE
#if SPI_DIAG || STAGE2_SELFTEST || PSRAM_SELFTEST
#error "PANEL_CONSOLE is its own build (pico_v031_bankwin); it shares USB serial input with no other console"
#endif

static void print_help() {
    Serial.println("G6 panel bench console (pico_v031_bankwin; production SPI ingest):");
    Serial.println("  B          scan mode + window table");
    Serial.println("  B0 / B1    one LED type / bank windows (LAB-286)");
    Serial.println("  W          window table");
    Serial.println("  W<t0>,<t1>,<t2>,<t3>  windows in ns at level 15, range 0 (v0.4: T0 violet, T1 blue,");
    Serial.println("             T2 green, T3 yellow-orange; v0.5: T2 yellow, T3 orange-red); each 0..45000, sum <= 48000");
    Serial.println("  Y<code>    run a panel type's row until the next reboot (103, 204, 205, 900); nothing is stored");
    Serial.println("  S          frame timing since the last S (Persistent/Oneshot frames), then reset");
    Serial.println("  X<hex>     LONE PANEL: one whole message as on the wire, in place of SPI (no reply over USB;");
    Serial.println("             display commands and 0x04 0x05 0x07 0x08 only)");
    Serial.println("  G<op>,<range>,<rate>,<ms>[,<level>]  LONE PANEL: two half-lit Gray_16 frames in turn with");
    Serial.println("             display command <op> (hex), <rate> frames/s for <ms> ms, then the S lines; rate 0 = one frame");
    Serial.println("  ?          this help");
    Serial.println("Set the mode between arena runs: a command typed mid-stream can cost one frame.");
}

static void print_scan_stats() {
    ScanStats st;
    display_get_scan_stats(st);
    uint32_t cmin, cmax, cavg, ccount;
    display_get_scan_cycle_stats(cmin, cmax, cavg, ccount);
    uint32_t cpu = cycles_per_us ? cycles_per_us : 150;
    uint32_t per_avg  = st.count ? st.period_us_total / st.count : 0;
    uint32_t scan_avg = st.count ? st.scan_us_total / st.count : 0;
    uint32_t jit = (cmax >= cmin) ? (cmax - cmin) : 0;

    Serial.print("frames="); Serial.print(st.count);
    Serial.print("  period avg/min/max us="); Serial.print(per_avg);
    Serial.print('/'); Serial.print(st.period_us_min);
    Serial.print('/'); Serial.print(st.period_us_max);
    Serial.print("  scan avg/min/max us="); Serial.print(scan_avg);
    Serial.print('/'); Serial.print(st.scan_us_min);
    Serial.print('/'); Serial.println(st.scan_us_max);
    Serial.print("scan cyc avg/min/max="); Serial.print(cavg);
    Serial.print('/'); Serial.print(cmin);
    Serial.print('/'); Serial.print(cmax);
    Serial.print("  JITTER="); Serial.print(jit);
    Serial.print("cyc/"); Serial.print(jit * 1000 / cpu);
    Serial.print("ns  row timeouts="); Serial.println(twopio_get_timeouts());
    {
        uint32_t bmin, bmax, bavg, bcount;
        display_get_build_cycle_stats(bmin, bmax, bavg, bcount);
        Serial.print("frame changes="); Serial.print(bcount);
        Serial.print("  build cyc avg/min/max="); Serial.print(bavg);
        Serial.print('/'); Serial.print(bmin);
        Serial.print('/'); Serial.print(bmax);
        Serial.print("  build avg us="); Serial.println(bavg / cpu);
        uint32_t isum, imax, icount, igaps;
        display_get_start_interval_stats(isum, imax, icount, igaps);
        Serial.print("Persistent start-to-start us sum="); Serial.print(isum);
        Serial.print("  n="); Serial.print(icount);
        Serial.print("  avg="); Serial.print(icount ? (float)isum / (float)icount : 0.0f, 3);
        Serial.print("  max="); Serial.print(imax);
        Serial.print("  gaps="); Serial.println(igaps);
    }
    display_reset_scan_stats();
}

// ---- Lone panel on USB: console messages in place of SPI (scan_console.h) ----
static uint8_t  s_inj[MESSAGE_MAXIMUM_SIZE];
static size_t   s_inj_len = 0;            // a whole message waiting, 0 = none

static bool     s_gen_on = false;
static uint8_t  s_gen_op = 0, s_gen_range = 0, s_gen_level = 15;
static uint32_t s_gen_rate = 0, s_gen_total = 0, s_gen_sent = 0, s_gen_late = 0;
static uint64_t s_gen_start_us = 0, s_gen_last_us = 0;

// One of the two frames of the source: Gray_16, 20 rows of 10 bytes (two
// pixels a byte, layout order); frame 0 lights the left half, frame 1 the
// right half, so the two together are a full frame half the time.
static void gen_fill(Message &msg, int which) {
    const uint8_t lit = (uint8_t)(s_gen_level * 0x11);
    msg.set_num_bytes(HEADER_SIZE + 201);      // first: payload_at() clamps to it
    msg.set_header_byte(command_protocol_version(s_gen_op));
    msg.set_command_byte(s_gen_op);
    for (size_t row = 0; row < PANEL_SIZE; row++) {
        for (size_t b = 0; b < 10; b++) {
            msg.payload_at(row * 10 + b) = ((b < 5) == (which == 0)) ? lit : 0x00;
        }
    }
    msg.payload_at(200) = s_gen_range;
    msg.set_parity_bit();
}

bool usb_bridge_take(Message &msg) {
    if (s_gen_on) {
        uint64_t now = time_us_64();
        // s_gen_total frames (rate x ms / 1000, rounded down, at least one),
        // frame i due at start + i / rate: no rounding error builds up at a
        // rate that does not divide 1 000 000. The last frame stays up
        // (Persistent) until the next command.
        if (s_gen_sent >= s_gen_total) {
            // All frames handed over. Give the scan core three periods from
            // the handing over of the last one to show it before the
            // statistics are read. Waited out here (a lone panel has nothing
            // else for core 0 to do), not by returning: that would send
            // Messenger to its SPI read and its 5 ms timeout.
            while (time_us_64() < s_gen_last_us + 3u * display_target_period_us) tight_loop_contents();
            s_gen_on = false;
            Serial.print("GEN done frames="); Serial.print(s_gen_sent);
            Serial.print(" late="); Serial.println(s_gen_late);
            print_scan_stats();
            return false;
        }
        // A lone panel has nothing else for core 0 to do: wait here for the
        // frame's time, so the frames are evenly spaced.
        uint64_t due = s_gen_start_us + (uint64_t)s_gen_sent * 1000000u / s_gen_rate;
        if (now > due + 100) s_gen_late++;
        while (time_us_64() < due) tight_loop_contents();
        // The statistics of the run start with its first frame. (Reset and
        // read from this core while the scan core runs and counts: a scan in
        // flight at either end can fall on either side, so the scan counts
        // of a run are approximate, not a delivery count.)
        if (s_gen_sent == 0) display_reset_scan_stats();
        gen_fill(msg, (int)(s_gen_sent & 1u));
        s_gen_sent++;
        s_gen_last_us = time_us_64();
        return true;
    }
    if (s_inj_len) {
        memcpy(msg.data_ptr(), s_inj, s_inj_len);
        msg.set_num_bytes(s_inj_len);
        s_inj_len = 0;
        return true;
    }
    return false;
}

// Commands a console message may carry: the ones answered with the 3-byte
// confirmation only. A query (0x02, 0x06) or an ISP command arms an extended
// reply, and Messenger::update() then waits, with no time limit, for an SPI
// read that a lone panel never gets: the console would stop answering with
// the last frame still lit. They stay refused until replies can go out over
// USB.
static bool inject_allowed(uint8_t cmd) {
    switch (cmd) {
        case CMD_ID_HOLD_SINGLE_LED:
        case CMD_ID_SET_BANK_WINDOWS:
        case CMD_ID_SET_TRIG_WINDOWS:
        case CMD_ID_SET_PANEL_INFO:
            return true;
        default:
            break;
    }
    // Display commands: Gray_2 0x10-0x13, Gray_16 0x30-0x33, stored frames
    // 0x50-0x53 and 0x60-0x63.
    return (cmd >= 0x10 && cmd <= 0x13) || (cmd >= 0x30 && cmd <= 0x33)
        || (cmd >= 0x50 && cmd <= 0x53) || (cmd >= 0x60 && cmd <= 0x63);
}

static int hex_val(char h) {
    return (h >= '0' && h <= '9') ? h - '0'
         : (h >= 'a' && h <= 'f') ? h - 'a' + 10
         : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : -1;
}

// X<hex>: a whole message for the next Messenger::update().
static void handle_inject(const char *p) {
    size_t n = 0;
    while (p[0] && p[1]) {
        int hi = hex_val(p[0]), lo = hex_val(p[1]);
        if (hi < 0 || lo < 0 || n >= sizeof(s_inj)) { Serial.println("ERR: X needs hex byte pairs, at most 300 bytes"); return; }
        s_inj[n++] = (uint8_t)((hi << 4) | lo);
        p += 2;
    }
    if (p[0] || n < MESSAGE_MINIMUM_SIZE) { Serial.println("ERR: X needs whole bytes, header and command at least"); return; }
    if (!inject_allowed(s_inj[1])) {
        Serial.println("ERR: X takes display commands and 0x04 0x05 0x07 0x08 only (no reply path over USB)");
        return;
    }
    if (s_gen_on) { Serial.println("ERR: frame source running"); return; }
    s_inj_len = n;
    Serial.print("X queued bytes="); Serial.println((unsigned long)n);
}

// G<op>,<range>,<rate>,<ms>[,<level>]: the frame source.
static void handle_gen(const char *p) {
    char *end = nullptr;
    unsigned long op = strtoul(p, &end, 16);
    unsigned long v[4] = {0, 0, 0, 15};
    int got = 0;
    bool bad = (end == p);                       // no command number
    while (!bad && got < 4 && *end == ',') {
        const char *start = end + 1;
        v[got++] = strtoul(start, &end, 10);
        if (end == start) bad = true;            // an empty field is not 0
    }
    if (bad || got < 3 || *end || op > 0xFF || v[0] > 255 || v[1] > 1000 || v[2] > 600000 || v[3] > 15) {
        Serial.println("ERR: G<op hex>,<range 0-255>,<rate 0-1000>,<ms>[,<level 0-15>]");
        return;
    }
    auto it = PAYLOAD_SIZE_UMAP.find((uint8_t)op);
    if (it == PAYLOAD_SIZE_UMAP.end() || it->second != 201) {
        Serial.println("ERR: G takes a Gray_16 display command (30 31 32 33)");
        return;
    }
    if (s_gen_on) { Serial.println("ERR: frame source running"); return; }
    s_gen_op = (uint8_t)op; s_gen_range = (uint8_t)v[0]; s_gen_level = (uint8_t)v[3];
    s_gen_sent = 0; s_gen_late = 0;
    if (v[1] == 0) {                       // one frame, through the X path
        static Message one;
        gen_fill(one, 0);
        memcpy(s_inj, one.data_ptr(), one.num_bytes());
        s_inj_len = one.num_bytes();
        Serial.println("G one frame queued");
        return;
    }
    s_gen_rate  = (uint32_t)v[1];
    s_gen_total = (uint32_t)((uint64_t)v[1] * v[2] / 1000u);
    if (s_gen_total == 0) s_gen_total = 1;
    s_gen_start_us = time_us_64() + 2000;
    s_gen_last_us  = s_gen_start_us;
    s_gen_on = true;
    Serial.print("GEN start op=0x"); Serial.print(s_gen_op, HEX);
    Serial.print(" range="); Serial.print(s_gen_range);
    Serial.print(" rate="); Serial.print(v[1]);
    Serial.print(" ms="); Serial.println(v[2]);
}

// The text after the command letter (leading blanks skipped on both sides).
static const char *buf_after_cmd(const char *buf) {
    while (*buf == ' ' || *buf == '\t') buf++;
    if (*buf) buf++;
    while (*buf == ' ' || *buf == '\t') buf++;
    return buf;
}

static void handle_line(const char *buf) {
    String line(buf);
    line.trim();
    if (line.length() == 0) return;
    if (scan_console_command(line)) return;
    char c = line.charAt(0);
    if (c == 'S')                 { print_scan_stats(); return; }
    if (c == 'X')                 { handle_inject(buf_after_cmd(buf)); return; }
    if (c == 'G')                 { handle_gen(buf_after_cmd(buf)); return; }
    if (c == '?' || c == 'h')     { print_help(); return; }
    Serial.print("ERR: unknown cmd '"); Serial.print(c); Serial.println("' (try ?)");
}

void panel_console_poll() {
    static uint32_t last_ms = 0;
    static char     buf[640];   // X<hex>: a 203-byte frame is 407 characters
    static size_t   len = 0;
    static bool     overflow = false;

    uint32_t now = millis();
    if ((uint32_t)(now - last_ms) < 10) return;
    last_ms = now;

    while (Serial.available()) {
        int ch = Serial.read();
        if (ch < 0) break;
        if (ch == '\n' || ch == '\r') {
            if (overflow) Serial.println("ERR: line too long");
            else if (len > 0) { buf[len] = '\0'; handle_line(buf); }
            len = 0;
            overflow = false;
            return;   // at most one command per poll
        }
        if (len < sizeof(buf) - 1) buf[len++] = (char)ch;
        else overflow = true;
    }
}
#endif // PANEL_CONSOLE
