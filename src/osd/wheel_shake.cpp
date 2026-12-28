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
#include "osd/wheel_shake.h"

#include "osd/drive_command.h"

#include <algorithm>
#include <cmath>

namespace sm2::osd {

// Gain, thump and fade as set by hand on the cabinet's wheel with San Francisco
// Rush, so a strength feels alike in every game there.
const WheelShake::Strength WheelShake::kWeak   = {1.0f, 0.6f, 0.30f, 0.90f};
const WheelShake::Strength WheelShake::kNormal = {1.5f, 0.8f, 0.45f, 0.92f};
const WheelShake::Strength WheelShake::kStrong = {2.5f, 1.0f, 0.60f, 0.94f};

bool WheelShake::set_strength(std::string_view name)
{
    if (name == "off" || name == "0") {
        m_strength = nullptr;
    } else if (name == "weak") {
        m_strength = &kWeak;
    } else if (name == "normal") {
        m_strength = &kNormal;
    } else if (name == "strong") {
        m_strength = &kStrong;
    } else {
        return false;
    }
    return true;
}

void WheelShake::reset()
{
    const Strength* const strength = m_strength;
    *this      = WheelShake{};
    m_strength = strength;
}

void WheelShake::set_force(float force)
{
    m_force = force;
    m_jolt  = std::max(m_jolt, std::fabs(force - m_steady));
}

void WheelShake::command(rom::DriveProtocol protocol, u8 value)
{
    if (protocol == rom::DriveProtocol::Vr) {
        return;  // It rocks the wheel even in its menus: see speed().
    }
    if (protocol == rom::DriveProtocol::Indy) {
        indy_command(value);
        return;
    }
    const DriveCommand command = decode_drive_command(protocol, value);
    if (command.pulse >= 0) {
        m_chop = command.pulse;
    }
    if (command.effect != DriveCommand::Effect::Other) {
        // A spring or friction is no jolt.
        const float push = static_cast<float>(command.strength) / kDriveFull;
        set_force(!command.is_push()                                   ? 0.0f
                  : command.effect == DriveCommand::Effect::PushLeft ? -push
                                                                     : push);
    }
}

void WheelShake::indy_command(u8 value)
{
    // As IndyBoard reads them.
    const int low = value & 0x0f;
    switch (value >> 4) {
        case 0x0:
        case 0x1:
            m_spring = false;
            if (value >= 0x10 || low == 1 || low >= 8) {
                m_vib_period = m_vib_amp = 0;
            }
            set_force(0.0f);
            break;
        case 0x2:
            m_spring = false;
            set_force(0.0f);
            break;
        case 0x3:
            m_spring = true;
            break;
        case 0x5:
        case 0x6:
            m_spring = false;
            set_force(static_cast<float>(low & 7) / (value < 0x60 ? -7.0f : 7.0f));
            return;
        // Over Rev slides the spring's centre, high nibble first.
        case 0x9: m_centre = static_cast<u8>((m_centre & 0x0f) | (low << 4)); return;
        case 0xc: m_centre = static_cast<u8>((m_centre & 0xf0) | low); break;
        case 0xa: m_vib_period = low & 7; return;
        case 0xb: m_vib_amp = low & 7; return;
        default:  return;
    }
    if (m_spring) {
        set_force(static_cast<float>(m_centre - 0x80) / 128.0f);
    }
}

void WheelShake::speed(int kmh)
{
    // Virtua Racing works its speed out every other frame. Full braking takes
    // off 4 km/h at a time; hitting something, 60 and more.
    constexpr int kCrash = 8;
    if (kmh >= 0 && m_speed - kmh >= kCrash) {
        m_crash = true;
    }
    m_speed = kmh;
}

float WheelShake::frame()
{
    if (m_strength == nullptr) {
        return 0.0f;
    }
    // A steady force would hold the buzz on through every bend, so only its
    // sudden changes count.
    constexpr float kFollow = 0.25f;
    m_steady += (m_force - m_steady) * kFollow;
    m_shake = std::max(m_shake * m_strength->fade,
                       m_jolt * (1.0f - kFollow) * m_strength->gain);
    m_jolt  = std::fabs(m_force - m_steady);
    if (m_crash) {
        m_crash = false;
        m_shake = std::max(m_shake, m_strength->thump);
    }

    float buzz = 0.0f;
    if (m_vib_period != 0) {
        buzz = static_cast<float>(m_vib_amp) / 7.0f;
    }
    if (m_chop != 0) {
        buzz = std::max(buzz, std::fabs(m_force));
    }
    return std::min(std::max(m_shake, buzz * m_strength->buzz), 1.0f);
}

}  // namespace sm2::osd
