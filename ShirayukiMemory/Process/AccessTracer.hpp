#ifndef SHIRAYUKI_ACCESS_TRACER_HPP
#define SHIRAYUKI_ACCESS_TRACER_HPP

#include "ShirayukiConfig.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Shirayuki {

// An instruction that wrote to the traced address.
struct AccessHit {
    uintptr_t pc = 0;
    uintptr_t lr = 0; // return address at the first hit: usually the caller
    uint64_t count = 0;
};

/// Finds the instructions that write to an address, using a hardware watchpoint on
/// every thread.
///
/// Each write stops the thread, is recorded, and then runs by itself before the
/// watchpoint goes back on, so the app keeps running but a frequently written
/// address slows it down. Writes the kernel makes on behalf of a system call are
/// not seen, and neither are those of Memory::write or a freeze.
///
/// While running, this takes over the task's breakpoint exceptions. A debugger or
/// a crash reporter that wants them gets its handler back when the trace stops.
class AccessTracer {
  public:
    /// App-wide instance. Deliberately never destroyed, like FreezeManager.
    static AccessTracer &shared();

    AccessTracer();
    ~AccessTracer();
    AccessTracer(const AccessTracer &) = delete;
    AccessTracer &operator=(const AccessTracer &) = delete;

    /// Trace writes to `size` bytes at `address`, replacing the current trace. They
    /// must lie within one aligned 8-byte word, as every aligned value does.
    bool start(uintptr_t address, size_t size, std::string *error = nullptr);

    /// Stop and wait until every thread runs freely again. Keeps the hits.
    void stop();

    bool isRunning() const {
        return m_running.load();
    }
    uintptr_t address() const {
        return m_address.load();
    }

    /// What has been found so far, most frequent first.
    std::vector<AccessHit> hits() const;

  private:
    struct Session;
    void record(uintptr_t pc, uintptr_t lr);

    // Written by the worker while a thread of the app is stopped mid-instruction,
    // possibly inside malloc or holding any lock. So recording must neither allocate
    // nor lock: a fixed table, where m_hitCount is raised once an entry is complete.
    struct Slot {
        std::atomic<uintptr_t> pc{0};
        std::atomic<uintptr_t> lr{0};
        std::atomic<uint64_t> count{0};
    };
    std::array<Slot, kMaxTraceHits> m_slots;
    std::atomic<size_t> m_hitCount{0};
    std::atomic<uintptr_t> m_address{0};

    std::mutex m_lifecycleMutex; // serialises start() and stop()
    std::atomic<bool> m_running{false};
    std::unique_ptr<Session> m_session;
};

} // namespace Shirayuki

#endif // SHIRAYUKI_ACCESS_TRACER_HPP
