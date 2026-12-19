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
// One job at a time on a persistent thread: the geometry engine's vblank pass,
// started at vblank and waited for by whatever next touches its state or its
// render list. The result is the one the inline call would have produced, only
// computed while the host goes on emulating and rendering the 2D.

#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#if defined(__ANDROID__)
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace sm2::hw {

class GeoWorker {
public:
    /// `nice`, on Android, raises (negative) or lowers the thread's priority:
    /// the cabinet's four cores carry more busy threads than that.
    explicit GeoWorker(int nice = 0) : m_nice(nice), m_thread([this] { main(); }) {}
    ~GeoWorker()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_quit = true;
        }
        m_cv.notify_all();
        m_thread.join();
    }
    GeoWorker(const GeoWorker&)            = delete;
    GeoWorker& operator=(const GeoWorker&) = delete;

    /// Run `job` on the worker. Waits for any job still running first.
    void launch(std::function<void()> job)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [&] { return !m_busy; });
        m_job  = std::move(job);
        m_busy = true;
        lock.unlock();
        m_cv.notify_all();
    }

    /// Wait for the job in flight, if any.
    void wait() const
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [&] { return !m_busy; });
    }

private:
    void main()
    {
#if defined(__ANDROID__)
        if (m_nice != 0) {
            setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), m_nice);
        }
#endif
        std::unique_lock<std::mutex> lock(m_mutex);
        for (;;) {
            m_cv.wait(lock, [&] { return m_quit || (m_busy && m_job); });
            if (m_quit) {
                return;
            }
            std::function<void()> job = std::move(m_job);
            m_job = nullptr;
            lock.unlock();
            job();
            lock.lock();
            m_busy = false;
            m_cv.notify_all();
        }
    }

    mutable std::mutex              m_mutex;
    mutable std::condition_variable m_cv;
    std::function<void()>           m_job;
    bool                            m_busy = false;
    bool                            m_quit = false;
    int                             m_nice = 0;
    std::thread                     m_thread;
};

}  // namespace sm2::hw
