#include "Workers/PollingWorker.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <chrono>
#include <utility>

namespace Shirayuki {

PollingWorker::PollingWorker(uint32_t intervalMs, std::function<void()> tick)
    : m_tick(std::move(tick)), m_intervalMs(intervalMs) {
}

PollingWorker::~PollingWorker() {
    stop();
}

void PollingWorker::setInterval(uint32_t ms) {
    m_intervalMs.store(std::clamp<uint32_t>(ms, kMinWorkerIntervalMs, kMaxWorkerIntervalMs));
}

void PollingWorker::start(uint32_t intervalMs) {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);

    setInterval(intervalMs);
    if (m_running.load())
        return;

    // stop() joins before it releases the lifecycle lock, so m_thread is never
    // joinable here.
    m_running.store(true);
    m_thread = std::thread(&PollingWorker::loop, this);
}

void PollingWorker::stop() {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);

    {
        // Clearing the flag under the wakeup mutex closes the gap between the
        // worker testing it and starting to wait. A notify landing in that gap
        // is lost, and the join below would sit through a whole interval.
        std::lock_guard<std::mutex> wakeLock(m_wakeupMutex);
        m_running.store(false);
    }
    m_wakeup.notify_all();

    if (m_thread.joinable())
        m_thread.join();
}

void PollingWorker::loop() {
    while (m_running.load()) {
        m_tick();

        std::unique_lock<std::mutex> wakeLock(m_wakeupMutex);
        m_wakeup.wait_for(wakeLock, std::chrono::milliseconds(m_intervalMs.load()),
                          [this] { return !m_running.load(); });
    }
}

} // namespace Shirayuki
