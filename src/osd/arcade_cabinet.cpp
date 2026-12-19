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
#include "osd/arcade_cabinet.h"

#include "core/log.h"

#include <algorithm>
#include <chrono>

#if defined(__ANDROID__)
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace sm2::osd {

namespace {

constexpr const char* kAnalogDevice = "/dev/umidokey3";
constexpr const char* kButtonDevice = "/dev/umidokey";

/// Raw units below rest a pedal must move before it counts as pressed.
constexpr int kPedalDeadzone = 6;
/// Travel assumed before a pedal has been seen floored, so a light first press
/// does not read as full.
constexpr int kPedalMinTravel = 60;

}  // namespace

std::unique_ptr<ArcadeCabinet> ArcadeCabinet::open()
{
#if !defined(__ANDROID__)
    return nullptr;  // only Android cabinets have these devices
#else
    const int analog = ::open(kAnalogDevice, O_RDONLY | O_CLOEXEC);
    if (analog < 0) {
        return nullptr;  // not that cabinet: by far the usual case
    }
    const int buttons = ::open(kButtonDevice, O_RDONLY | O_CLOEXEC);
    if (buttons < 0) {
        SM2_WARN("cabinet: %s opened but %s did not (errno %d); wheel and pedals only",
                 kAnalogDevice, kButtonDevice, errno);
    }
    SM2_INFO("cabinet: wheel and pedals on %s%s drive player 1", kAnalogDevice,
             buttons >= 0 ? ", buttons on /dev/umidokey," : "");
    return std::unique_ptr<ArcadeCabinet>(new ArcadeCabinet(analog, buttons));
#endif
}

ArcadeCabinet::ArcadeCabinet(int analog_fd, int button_fd)
    : m_analog_fd(analog_fd), m_button_fd(button_fd)
{
    m_thread = std::thread([this] { run(); });
}

ArcadeCabinet::~ArcadeCabinet()
{
    m_stop.store(true, std::memory_order_relaxed);
    if (m_thread.joinable()) {
        m_thread.join();
    }
#if defined(__ANDROID__)
    if (m_analog_fd >= 0) ::close(m_analog_fd);
    if (m_button_fd >= 0) ::close(m_button_fd);
#endif
}

void ArcadeCabinet::run()
{
#if defined(__ANDROID__)
    // The drivers may report readable at all times (the vendor's own apps poll
    // them every few ms), so poll() only bounds a blocking read and the sleep
    // paces the loop. A frame is ~17 ms; 4 ms keeps every frame fresh.
    bool logged_error = false;
    while (!m_stop.load(std::memory_order_relaxed)) {
        pollfd fds[2] = {
            {m_analog_fd, POLLIN, 0},
            {m_button_fd, POLLIN, 0},
        };
        const int ready = ::poll(fds, m_button_fd >= 0 ? 2 : 1, 100);
        if (ready > 0 && (fds[0].revents & POLLIN) != 0) {
            u8 in[8] = {};
            const ssize_t n = ::read(m_analog_fd, in, sizeof(in));
            if (n >= 3) {
                const int brake = in[0];
                const int gas   = in[1];
                m_brake.store(brake, std::memory_order_relaxed);
                m_gas.store(gas, std::memory_order_relaxed);
                m_wheel.store(in[2], std::memory_order_relaxed);
                if (brake < m_brake_floor.load(std::memory_order_relaxed)) {
                    m_brake_floor.store(brake, std::memory_order_relaxed);
                }
                if (gas < m_gas_floor.load(std::memory_order_relaxed)) {
                    m_gas_floor.store(gas, std::memory_order_relaxed);
                }
            } else if (!logged_error) {
                SM2_WARN("cabinet: read of %s returned %zd (errno %d)", kAnalogDevice, n, errno);
                logged_error = true;
            }
        }
        if (ready > 0 && m_button_fd >= 0 && (fds[1].revents & POLLIN) != 0) {
            u8 in[8] = {};
            const ssize_t n = ::read(m_button_fd, in, sizeof(in));
            if (n >= 2) {
                m_buttons.store(static_cast<u16>(in[0] | (in[1] << 8)), std::memory_order_relaxed);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
#endif
}

float ArcadeCabinet::pedal(int raw, int floor)
{
    const int travel = 255 - raw;
    if (travel <= kPedalDeadzone) {
        return 0.0f;
    }
    const int full = std::max(255 - floor, kPedalMinTravel);
    return std::min(1.0f, static_cast<float>(travel - kPedalDeadzone)
                              / static_cast<float>(full - kPedalDeadzone));
}

float ArcadeCabinet::steer() const
{
    return static_cast<float>(m_wheel.load(std::memory_order_relaxed)) / 255.0f;
}

float ArcadeCabinet::gas() const
{
    return pedal(m_gas.load(std::memory_order_relaxed),
                 m_gas_floor.load(std::memory_order_relaxed));
}

float ArcadeCabinet::brake() const
{
    return pedal(m_brake.load(std::memory_order_relaxed),
                 m_brake_floor.load(std::memory_order_relaxed));
}

}  // namespace sm2::osd
