#ifndef SHIRAYUKI_POLLING_WORKER_HPP
#define SHIRAYUKI_POLLING_WORKER_HPP

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace Shirayuki {

/// A thread that calls `tick`, waits for the interval, and repeats.
///
/// FreezeManager and WatchManager each own one. Declare it as the owner's last
/// member: members are destroyed in reverse order, so the thread is joined
/// before the state `tick` uses goes away.
class PollingWorker {
  public:
    PollingWorker(uint32_t intervalMs, std::function<void()> tick);
    ~PollingWorker();

    PollingWorker(const PollingWorker &) = delete;
    PollingWorker &operator=(const PollingWorker &) = delete;

    /// Set the interval and start the thread. If it is already running, only the
    /// interval changes.
    void start(uint32_t intervalMs);

    /// Stop and join the thread. The wait is interruptible, so this is bounded by
    /// how long one tick takes, not by the interval. Must not be called from
    /// `tick`, which would join the thread with itself.
    void stop();

    bool isRunning() const {
        return m_running.load();
    }

    /// Clamped to [kMinWorkerIntervalMs, kMaxWorkerIntervalMs]: 0 would spin. A
    /// wait already in progress keeps its old deadline.
    void setInterval(uint32_t ms);
    uint32_t interval() const {
        return m_intervalMs.load();
    }

  private:
    void loop();

    const std::function<void()> m_tick;
    std::atomic<uint32_t> m_intervalMs;
    std::atomic<bool> m_running{false};

    // Serialises start() against stop(). Without it, two concurrent calls can
    // both pass the joinable() check and join the same thread, or assign to a
    // still-joinable std::thread — which calls std::terminate.
    std::mutex m_lifecycleMutex;
    std::mutex m_wakeupMutex;
    std::condition_variable m_wakeup;
    std::thread m_thread;
};

} // namespace Shirayuki

#endif // SHIRAYUKI_POLLING_WORKER_HPP
