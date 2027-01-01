#ifndef MESSAGE_RECEIVER_H
#define MESSAGE_RECEIVER_H
#include <functional>
#include <unordered_map>
#include "pico/util/queue.h"
#include "pattern.h"
#include "message.h"

using CommandUMap = std::unordered_map<uint8_t, std::function<void(Message&)>>;


class Messenger {

    public:

        Messenger(queue_t &display_queue, queue_t &error_request_queue);
        void initialize();
        void update();

    protected:

        Pattern pat_;
        queue_t &display_queue_;
        queue_t &error_request_queue_;
        uint64_t msg_count_ = 0;
        uint64_t queue_drops_ = 0;            // display-pattern queue overflows
        uint64_t error_displayed_count_ = 0;  // # of error glyphs pushed to core 1
        uint64_t error_suppressed_count_ = 0; // # of error raises rate-limited away
        uint64_t last_error_raised_us_ = 0;   // wall-clock of last raise
        bool     comm_check_ok_ = true;       // COMM_CHECK result; reset each update()

        CommandUMap cmd_umap_;
        void on_cmd_comms_check(Message &msg);
        void on_cmd_display_gray_2(Message &msg);
        void on_cmd_display_gray_16(Message &msg);
        void on_cmd_error_display(Message &msg);
        // V2 PSRAM display (0x50-0x53 implicit range, 0x60-0x63 explicit range).
        void on_cmd_display_psram(Message &msg);
        // V3 0x02 diagnostics query (temperature + counters; see diag.h).
        void on_cmd_query_diagnostic(Message &msg);
        // V3 0x04 debug single-LED hold; 0x05 / 0x06 scan configuration.
        void on_cmd_hold_single_led(Message &msg);
        void on_cmd_set_bank_windows(Message &msg);
        void on_cmd_get_bank_windows(Message &msg);
        void on_cmd_set_trig_windows(Message &msg);
        void on_cmd_set_panel_info(Message &msg);

        // True (and PE06 raised) if pat_ would light a pixel (a lit pixel and
        // a range that exists) and the panel has no known type: the frame
        // must not be queued.
        bool refuse_untyped();

        // Rate-limited error raise. Tries to enqueue a slot index for core 1
        // to display; under sustained errors (parity storm), additional
        // raises within ERROR_RATE_LIMIT_US are counted but not enqueued.
        // Returns true if the request was sent to core 1.
        // `rate_limited` false (PE06 only): the glyph may come again as soon
        // as the last one is over, so a panel with no known type keeps
        // showing it for as long as lit frames are sent.
        bool raise_error(uint32_t slot, bool rate_limited = true);

};

#endif
