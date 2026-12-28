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
// The Arcade1Up cabinet's wheel motor only buzzes: four strengths and off, with
// no direction. This turns what a game sends its force-feedback drive board
// into how hard to buzz, once a frame.
#pragma once

#include "core/types.h"
#include "rom/game.h"

#include <string_view>

namespace sm2::osd {

class WheelShake {
public:
    /// "off" (or "0"), "weak", "normal" or "strong". False for anything else.
    [[nodiscard]] bool set_strength(std::string_view name);
    [[nodiscard]] bool enabled() const { return m_strength != nullptr; }

    /// Forget the last game.
    void reset();

    /// A byte the game wrote to its drive board.
    void command(rom::DriveProtocol protocol, u8 value);

    /// The car's speed this frame, for a game whose drive board bytes say
    /// nothing of a crash (Virtua Racing); negative outside a race.
    void speed(int kmh);

    /// The end of the frame: how hard to buzz, 0..1.
    [[nodiscard]] float frame();

private:
    struct Strength {
        float gain;   ///< Times a sudden change in the force.
        float thump;  ///< A crash.
        float buzz;   ///< The game's own vibration command at its strongest.
        float fade;   ///< What is left of a jolt a frame later.
    };
    static const Strength kWeak, kNormal, kStrong;

    void set_force(float force);
    void indy_command(u8 value);

    const Strength* m_strength = &kNormal;

    float m_force  = 0.0f;  ///< -1 (left) .. 1 (right).
    float m_steady = 0.0f;  ///< Its running average.
    float m_jolt   = 0.0f;  ///< The furthest from it this frame.
    float m_shake  = 0.0f;
    bool  m_crash  = false;
    int   m_speed  = -1;

    int   m_chop       = 0;      ///< Sega Rally chops its torque on and off.
    u8    m_centre     = 0x80;   ///< Indy 500's board: where the spring pulls to,
    bool  m_spring     = false;  ///< whether it is on,
    int   m_vib_period = 0;      ///< and the vibration, off when either is 0.
    int   m_vib_amp    = 0;
};

}  // namespace sm2::osd
