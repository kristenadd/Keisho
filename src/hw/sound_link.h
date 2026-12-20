// ██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
// ██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
// █████╔╝ █████╗  ██║███████╗███████║██║   ██║
// ██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
// ██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
// ╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
//            継 承  ( k e i s h ō )
//
// A Sega Model 1, 2 & 3 arcade emulator.
// Copyright (c) 2025+ Daniel Martin (dmanlfc)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This header must not be removed. Keisho is licensed under the GNU General
// Public License, version 3 or later, with additional terms under section 7 of
// that licence. See LICENSE and NOTICE.
//
//
// The serial line between a Model 2 host and its sound board, and optionally a
// thread for the board.
//
// Serial (the default): send() hands a byte straight to the board, end_line()
// runs the board for the scanline, and the board's replies go straight to the
// host, exactly as the boards' run_frame() loops did before.
//
// Threaded: the board runs scanline by scanline on its own thread, never ahead
// of the host and at most kReplyDelay lines behind it, across frames.
//   - A byte the host sends during line L reaches the board before it runs L,
//     as in serial mode.
//   - A reply the board makes while running line s reaches the host at the end
//     of line s + kReplyDelay - 1 rather than s. The delay is fixed, so a run
//     does not depend on how the threads were scheduled.
//   - end_frame() marks where the frame ends; the board hands its samples
//     over (hand_over) when it reaches that line. Nothing waits for the board
//     at the frame boundary; sync() does, before a save, load or reset.
// kReplyDelay lines is about 6.5 ms, some twenty bytes' time at 31,250 baud:
// slack for a sound board that runs in bursts (STCC's keeps most of a core
// busy), while the CPU board, sending a few bytes a frame, rarely notices.

#pragma once

#include "core/types.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace sm2::hw {

class SoundLink {
public:
    /// Lines the board may trail the host by, and so the reply delay.
    static constexpr u32 kReplyDelay = 384;

    SoundLink() = default;
    ~SoundLink();
    SoundLink(const SoundLink&)            = delete;
    SoundLink& operator=(const SoundLink&) = delete;

    /// run(host_cycles) runs the board for a scanline; to_board(byte) is its
    /// serial input; to_host(byte) is the host UART's receive side.
    /// hand_over() moves the board's new samples to where the host drains
    /// them; end_frame() calls it between two of the board's lines.
    void configure(std::function<void(u32)> run, std::function<void(u8)> to_board,
                   std::function<void(u8)> to_host, u32 lines_per_frame,
                   std::function<void()> hand_over = {});

    /// Start or stop the board's thread. Only between frames.
    void set_threaded(bool threaded);
    [[nodiscard]] bool threaded() const { return m_threaded.load(std::memory_order_relaxed); }

    // -- host thread ------------------------------------------------------------

    /// The host UART transmitted `value`.
    void send(u8 value);

    /// The host finished a scanline of `host_cycles`. Runs the board for it
    /// (serial) or hands it over, then delivers the replies now due.
    void end_line(u32 host_cycles);

    /// The host finished the frame. Threaded, the board hands that frame's
    /// samples over itself when it reaches the same point; nothing waits.
    void end_frame();

    /// Wait until the board has run every line the host has (before saving,
    /// loading or resetting it).
    void sync();

    /// Nanoseconds the board's thread spent running in the last frame (0 in
    /// serial mode, where the host's own scope counts it).
    [[nodiscard]] u64 thread_nanoseconds() const { return m_frame_thread_ns; }

    // -- board ------------------------------------------------------------------

    /// The board transmitted `value` (called from whichever thread runs it).
    void reply(u8 value);

private:
    static constexpr u32 kRing           = 512;  ///< > kReplyDelay + 1 line records
    static constexpr u32 kBytesPerLine   = 8;   ///< 31,250 baud is ~1 byte per 8 lines
    static constexpr u32 kReplyCapacity  = 256;
    static constexpr u32 kWakeBatch      = 32;
    static_assert(kRing > kReplyDelay + 1);
    static_assert(kWakeBatch >= 1 && kWakeBatch < kReplyDelay);

    struct Line {
        u32 cycles = 0;
        u32 count  = 0;
        std::array<u8, kBytesPerLine> bytes{};
    };
    struct Reply {
        u64 line  = 0;  ///< host line whose end delivers it
        u8  value = 0;
    };

    void deliver_due(u64 through_line);
    void wait_for_board(u64 lines_done);
    void board_main();
    void hand_over_if_due(u64 line);
    void stop();

    std::function<void(u32)> m_run;
    std::function<void(u8)>  m_to_board;
    std::function<void(u8)>  m_to_host;
    std::function<void()>    m_hand_over;
    std::mutex               m_board_mutex;  ///< held by the board for each line
    u32                      m_lines_per_frame = 1;

    // Host-only.
    u64  m_host_line      = 0;  ///< the line the host is running
    bool m_overflow_noted = false;

    std::array<Line, kRing> m_lines{};

    // Board-thread-only.
    u64 m_board_reply_line = 0;  ///< where the board's current replies land

    std::atomic<u64> m_thread_ns{0};
    u64              m_frame_thread_ns = 0;  ///< host-only

    std::array<Reply, kReplyCapacity> m_replies{};
    std::atomic<u64> m_reply_head{0};  ///< written by the board
    std::atomic<u64> m_reply_tail{0};  ///< written by the host
    std::atomic<u64> m_replies_dropped{0};

    /// The host line count at its last end_frame(): the board hands its
    /// samples over on reaching it (threaded), so the host never waits for it.
    std::atomic<u64>  m_handover_at{0};
    u64               m_handed_at = 0;  ///< board-only: the last mark handed over
    std::atomic<u64>  m_published{0};  ///< lines the host has finished
    std::atomic<u64>  m_done{0};       ///< lines the board has finished
    std::atomic<u64>  m_board_wake_at{0};
    std::atomic<bool> m_board_sleeping{false};
    std::atomic<bool> m_host_sleeping{false};
    std::atomic<bool> m_quit{false};
    std::atomic<bool> m_threaded{false};

    std::mutex              m_mutex;
    std::condition_variable m_board_cv;
    std::condition_variable m_host_cv;
    std::thread             m_thread;
};

}  // namespace sm2::hw
