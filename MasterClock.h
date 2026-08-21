#pragma once

#include <chrono>
#include <atomic>
#include <mutex>
#include <algorithm>

/**
 * @brief Thread-safe high-precision monotonic Master Clock for timeline presentation
 * and AV frame timestamp synchronization.
 */
class MasterClock {
public:
    MasterClock() = default;

    void start(double startTimelineSec, double speed = 1.0) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_baseTimelineSec = std::max(0.0, startTimelineSec);
        m_speed = (speed > 0.0) ? speed : 1.0;
        m_startTimePoint = std::chrono::steady_clock::now();
        m_isPlaying.store(true, std::memory_order_release);
    }

    void pause() {
        if (m_isPlaying.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto now = std::chrono::steady_clock::now();
            double elapsed = std::chrono::duration<double>(now - m_startTimePoint).count();
            m_baseTimelineSec = std::max(0.0, m_baseTimelineSec + elapsed * m_speed);
            m_isPlaying.store(false, std::memory_order_release);
        }
    }

    void setTime(double timelineSec) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_baseTimelineSec = std::max(0.0, timelineSec);
        m_startTimePoint = std::chrono::steady_clock::now();
    }

    void setSpeed(double speed) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_isPlaying.load(std::memory_order_acquire)) {
            auto now = std::chrono::steady_clock::now();
            double elapsed = std::chrono::duration<double>(now - m_startTimePoint).count();
            m_baseTimelineSec = std::max(0.0, m_baseTimelineSec + elapsed * m_speed);
            m_startTimePoint = now;
        }
        m_speed = (speed > 0.0) ? speed : 1.0;
    }

    double currentTime() const {
        if (!m_isPlaying.load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            return m_baseTimelineSec;
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - m_startTimePoint).count();
        return std::max(0.0, m_baseTimelineSec + elapsed * m_speed);
    }

    bool isPlaying() const {
        return m_isPlaying.load(std::memory_order_acquire);
    }

    double speed() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_speed;
    }

private:
    mutable std::mutex m_mutex;
    double m_baseTimelineSec = 0.0;
    double m_speed = 1.0;
    std::chrono::time_point<std::chrono::steady_clock> m_startTimePoint;
    std::atomic<bool> m_isPlaying{false};
};
