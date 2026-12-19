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
#pragma once

#include "core/types.h"

#include <atomic>
#include <memory>
#include <thread>

namespace sm2::osd {

/// The controls of an Android driving cabinet that reports its wheel and
/// pedals through a character device rather than as an input device (the
/// Arcade1Up Ridge Racer cabinet). They always drive player one.
///
/// `/dev/umidokey3` gives four bytes a read: brake and gas (255 at rest,
/// lower pressed), the wheel (0 full left, 128 centre, 255 full right) and an
/// unused byte. `/dev/umidokey` gives the buttons as a bitmask, player one in
/// its first little-endian 16-bit word. Both are read on a thread of their
/// own, so a driver that blocks a read never holds up a frame.
class ArcadeCabinet {
public:
    /// Player-one button bits of `/dev/umidokey`.
    static constexpr u16 kStart     = 0x0020;
    static constexpr u16 kShiftUp   = 0x0040;
    static constexpr u16 kView      = 0x0080;
    static constexpr u16 kLive      = 0x0200;
    static constexpr u16 kShiftDown = 0x4000;

    /// The cabinet's controls if this device has them, else null.
    [[nodiscard]] static std::unique_ptr<ArcadeCabinet> open();

    ~ArcadeCabinet();
    ArcadeCabinet(const ArcadeCabinet&)            = delete;
    ArcadeCabinet& operator=(const ArcadeCabinet&) = delete;

    /// Steering, 0 full left .. 1 full right; 0.5 until the first reading.
    [[nodiscard]] float steer() const;
    /// Pedal travel, 0 released .. 1 floored.
    [[nodiscard]] float gas() const;
    [[nodiscard]] float brake() const;
    /// Player one's buttons, the k* bits; 0 without the button device.
    [[nodiscard]] u16 buttons() const { return m_buttons.load(std::memory_order_relaxed); }

private:
    ArcadeCabinet(int analog_fd, int button_fd);
    void run();
    [[nodiscard]] static float pedal(int raw, int floor);

    int m_analog_fd = -1;
    int m_button_fd = -1;

    std::atomic<int>  m_brake{255};
    std::atomic<int>  m_gas{255};
    std::atomic<int>  m_wheel{128};
    std::atomic<u16>  m_buttons{0};

    /// The lowest reading seen of each pedal is taken as floored, since the
    /// pedals do not all reach 0.
    std::atomic<int>  m_brake_floor{255};
    std::atomic<int>  m_gas_floor{255};

    std::atomic<bool> m_stop{false};
    std::thread       m_thread;
};

}  // namespace sm2::osd
