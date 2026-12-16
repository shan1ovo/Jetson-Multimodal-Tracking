#pragma once
#include <chrono>
#include <cstdint>
#include <condition_variable>
#include <mutex>
#include <utility>

template<typename Frame>
class queque_mutex {
public:
    void push(Frame&& fs) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_latestFs = std::move(fs);
            ++m_sequence;
        }
        m_changed.notify_all();
    }

    // Tracking consumes each new publication at most once. Keep the UI's
    // non-blocking snapshot pop() separate. Each reader owns its own cursor.
    bool wait_next(Frame& out, std::uint64_t& last_seq) {
        std::unique_lock<std::mutex> lock(m_mutex);
        // Bound stop latency when capture is paused or disconnected.
        if (!m_changed.wait_for(lock, std::chrono::milliseconds(20), [&] {
            return m_sequence != 0 && m_sequence != last_seq;
        })) return false;
        out = m_latestFs;
        last_seq = m_sequence;
        return true;
    }

    bool pop(Frame& outFs, int& last_seq) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_sequence > 0) {
            outFs = m_latestFs;
            last_seq = m_sequence;
            return true;
        }
        last_seq = 0;
        return false;
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    Frame m_latestFs;
    std::uint64_t m_sequence{0};
};
