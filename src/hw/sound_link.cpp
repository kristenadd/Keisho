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

#include "hw/sound_link.h"
#include "hw/geo_worker.h"

#include "core/log.h"

#include <algorithm>
#include <chrono>

#if defined(__ANDROID__)
#include <sys/resource.h>
#include <unistd.h>
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#  include <immintrin.h>
#endif

namespace sm2::hw {

namespace {

/// Polls before a waiting side sleeps: long enough to cover a scanline's work
/// on the other side without a futex round trip, short enough not to matter.
constexpr int kSpinPolls = 4000;

inline void cpu_relax()
{
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
    _mm_pause();
#elif defined(__aarch64__) || defined(__arm__)
    __asm__ __volatile__("yield");
#endif
}

}  // namespace

SoundLink::~SoundLink()
{
    stop();
}

void SoundLink::configure(std::function<void(u32)> run, std::function<void(u8)> to_board,
                          std::function<void(u8)> to_host, u32 lines_per_frame,
                          std::function<void()> hand_over)
{
    m_run             = std::move(run);
    m_to_board        = std::move(to_board);
    m_to_host         = std::move(to_host);
    m_hand_over       = std::move(hand_over);
    m_lines_per_frame = std::max<u32>(lines_per_frame, 1);
}

void SoundLink::set_threaded(bool threaded)
{
    if (threaded == this->threaded()) {
        return;
    }
    if (!threaded) {
        stop();
        SM2_INFO("sound: board back on the emulation thread");
        return;
    }

    m_published.store(m_host_line);
    m_done.store(m_host_line);
    m_reply_head.store(0);
    m_reply_tail.store(0);
    m_thread_ns.store(0);
    m_lines[m_host_line % kRing].count = 0;
    m_quit.store(false);
    m_threaded.store(true);
    m_thread = std::thread([this] { board_main(); });
    SM2_INFO("sound: board on its own thread, replies %u lines late", kReplyDelay);
}

void SoundLink::stop()
{
    if (!m_thread.joinable()) {
        return;
    }
    m_quit.store(true);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
    }
    m_board_cv.notify_one();
    m_thread.join();
    m_threaded.store(false);
}

// ---------------------------------------------------------------------------
// Host thread
// ---------------------------------------------------------------------------

void SoundLink::send(u8 value)
{
    if (!threaded()) {
        m_to_board(value);
        return;
    }
    Line& line = m_lines[m_host_line % kRing];
    if (line.count < kBytesPerLine) {
        line.bytes[line.count++] = value;
    } else if (!m_overflow_noted) {
        m_overflow_noted = true;
        SM2_WARN("sound: more than %u bytes to the board in one scanline; dropping", kBytesPerLine);
    }
}

void SoundLink::end_line(u32 host_cycles)
{
    if (!threaded()) {
        m_run(host_cycles);
        ++m_host_line;
        return;
    }

    const u64 line = m_host_line;
    m_lines[line % kRing].cycles = host_cycles;
    m_published.store(line + 1);
    if (m_board_sleeping.load() && line + 1 >= m_board_wake_at.load()) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
        }
        m_board_cv.notify_one();
    }

    m_host_line = line + 1;
    // The slot's last user, line + 1 - kRing, is long done: the board is at
    // most kReplyDelay lines behind.
    m_lines[m_host_line % kRing].count = 0;

    // Deliver every reply due by the end of this line. One from board line s is
    // due at the end of line s + kReplyDelay - 1, so the board must have
    // finished line + 1 - kReplyDelay.
    const u64 next = line + 1;
    wait_for_board(next + 1 > kReplyDelay ? next + 1 - kReplyDelay : 0);
    deliver_due(line);
}

void SoundLink::end_frame()
{
    if (!threaded()) {
        if (m_hand_over) {
            m_hand_over();
        }
        m_frame_thread_ns = 0;
        return;
    }
    // The board may still be some lines short of this frame's end: it hands
    // the frame's samples over when it gets there (hand_over_if_due).
    m_handover_at.store(m_host_line, std::memory_order_release);
    m_frame_thread_ns = m_thread_ns.exchange(0);
}

void SoundLink::sync()
{
    if (!threaded()) {
        return;
    }
    m_board_wake_at.store(m_host_line);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
    }
    m_board_cv.notify_one();
    wait_for_board(m_host_line);
}

void SoundLink::wait_for_board(u64 lines_done)
{
    if (m_done.load(std::memory_order_acquire) >= lines_done) {
        return;
    }
    for (int i = 0; i < kSpinPolls; ++i) {
        cpu_relax();
        if (m_done.load(std::memory_order_acquire) >= lines_done) {
            return;
        }
    }
    std::unique_lock<std::mutex> lock(m_mutex);
    m_host_sleeping.store(true);
    m_host_cv.wait(lock, [&] { return m_done.load() >= lines_done; });
    m_host_sleeping.store(false);
}

void SoundLink::deliver_due(u64 through_line)
{
    const u64 head = m_reply_head.load(std::memory_order_acquire);
    u64       tail = m_reply_tail.load(std::memory_order_relaxed);
    while (tail < head) {
        const Reply& reply = m_replies[tail % kReplyCapacity];
        if (reply.line > through_line) {
            break;
        }
        m_to_host(reply.value);
        ++tail;
    }
    m_reply_tail.store(tail, std::memory_order_release);
}

// ---------------------------------------------------------------------------
// Board
// ---------------------------------------------------------------------------

void SoundLink::reply(u8 value)
{
    if (!m_threaded.load(std::memory_order_relaxed)) {
        m_to_host(value);
        return;
    }
    const u64 head = m_reply_head.load(std::memory_order_relaxed);
    if (head - m_reply_tail.load(std::memory_order_acquire) >= kReplyCapacity) {
        m_replies_dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    m_replies[head % kReplyCapacity] = Reply{m_board_reply_line, value};
    m_reply_head.store(head + 1, std::memory_order_release);
}

void SoundLink::hand_over_if_due(u64 line)
{
    const u64 at = m_handover_at.load(std::memory_order_acquire);
    if (at == line && at != m_handed_at) {
        m_handed_at = at;
        if (m_hand_over) {
            m_hand_over();
        }
    }
}

void SoundLink::board_main()
{
#if defined(__ANDROID__)
    // A board that falls kReplyDelay lines behind stalls the emulation thread.
    setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), -10);
#endif
    pin_current_thread(kWorkerCpus);
    u64 line = m_done.load();
    m_handed_at = m_handover_at.load();
    for (;;) {
        hand_over_if_due(line);
        u64 published = m_published.load(std::memory_order_acquire);
        if (line >= published) {
            if (m_quit.load()) {
                return;
            }
            for (int i = 0; i < kSpinPolls && line >= published && !m_quit.load(); ++i) {
                hand_over_if_due(line);
                cpu_relax();
                published = m_published.load(std::memory_order_acquire);
            }
            if (line >= published) {
                // Sleep until a batch of lines is ready (sync() lowers the mark).
                std::unique_lock<std::mutex> lock(m_mutex);
                m_board_wake_at.store(line + kWakeBatch);
                m_board_sleeping.store(true);
                m_board_cv.wait(lock, [&] {
                    return m_quit.load() || m_published.load() >= m_board_wake_at.load();
                });
                m_board_sleeping.store(false);
                continue;
            }
        }

        const auto start = std::chrono::steady_clock::now();
        while (line < published) {
            const Line& record = m_lines[line % kRing];
            m_board_reply_line = line + kReplyDelay - 1;
            {
                std::lock_guard<std::mutex> lock(m_board_mutex);
                for (u32 i = 0; i < record.count; ++i) {
                    m_to_board(record.bytes[i]);
                }
                m_run(record.cycles);
            }
            ++line;
            hand_over_if_due(line);
            m_done.store(line);
            if (m_host_sleeping.load()) {
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                }
                m_host_cv.notify_one();
            }
        }
        m_thread_ns.fetch_add(
            static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                 std::chrono::steady_clock::now() - start)
                                 .count()),
            std::memory_order_relaxed);
    }
}

}  // namespace sm2::hw
