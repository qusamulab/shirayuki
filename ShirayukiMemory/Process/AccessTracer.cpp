#include "Process/AccessTracer.hpp"
#include "Access/Memory.hpp"
#include "ShirayukiConfig.hpp"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mach/mach.h>
#include <pthread.h>

namespace Shirayuki {

#if defined(__arm64__)

namespace {

// --- Debug registers (ARM Architecture Reference Manual, D13) ---

constexpr uint32_t kWcrEnable = 1u << 0;
constexpr uint32_t kWcrUserMode = 2u << 1;  // PAC: match at EL0 only
constexpr uint32_t kWcrStore = 2u << 3;     // LSC: match stores
constexpr unsigned kWcrByteSelectShift = 5; // BAS: which bytes of the word
constexpr uint64_t kMdscrSingleStep = 1ull; // MDSCR_EL1.SS
constexpr uintptr_t kWordMask = 8 - 1;
constexpr int kSlot = 0;

// STXR, STLXR, STXP and STLXP.
constexpr uint32_t kStoreExclusiveMask = 0x3FC00000;
constexpr uint32_t kStoreExclusive = 0x08000000;

// BRK, with any immediate.
constexpr uint32_t kBreakpointMask = 0xFFE0001F;
constexpr uint32_t kBreakpoint = 0xD4200000;

// The first code of an EXC_BREAKPOINT, from <mach/arm/exception.h>.
constexpr int64_t kCodeSingleStepOrBreakpoint = 1; // EXC_ARM_BREAKPOINT
constexpr int64_t kCodeWatchpoint = 0x102;         // EXC_ARM_DA_DEBUG

// --- Exception messages ---
//
// What `mig` generates from <mach/mach_exc.defs> for mach_exception_raise. Written
// out because Theos does not run mig.

constexpr mach_msg_id_t kRaiseId = 2405;
constexpr mach_msg_id_t kReplyOffset = 100;

#pragma pack(push, 4)
struct RaiseRequest {
    mach_msg_header_t header;
    mach_msg_body_t body;
    mach_msg_port_descriptor_t thread;
    mach_msg_port_descriptor_t task;
    NDR_record_t ndr;
    exception_type_t exception;
    mach_msg_type_number_t codeCount;
    int64_t code[2];
};
struct RaiseReply {
    mach_msg_header_t header;
    NDR_record_t ndr;
    kern_return_t result;
};
#pragma pack(pop)

struct RaiseBuffer {
    RaiseRequest request;
    uint8_t trailer[MAX_TRAILER_SIZE];
};

bool setDebugState(thread_t thread, uintptr_t word, uint32_t control, bool singleStep) {
    arm_debug_state64_t state{};
    mach_msg_type_number_t count = ARM_DEBUG_STATE64_COUNT;
    if (thread_get_state(thread, ARM_DEBUG_STATE64, reinterpret_cast<thread_state_t>(&state),
                         &count) != KERN_SUCCESS)
        return false;
    const uint64_t mdscr =
        singleStep ? state.__mdscr_el1 | kMdscrSingleStep : state.__mdscr_el1 & ~kMdscrSingleStep;
    // Setting step mode also prepares the thread's saved status, so do that always.
    if (!singleStep && state.__wvr[kSlot] == word && state.__wcr[kSlot] == control &&
        state.__mdscr_el1 == mdscr)
        return true;
    state.__wvr[kSlot] = word;
    state.__wcr[kSlot] = control;
    state.__mdscr_el1 = mdscr;
    return thread_set_state(thread, ARM_DEBUG_STATE64, reinterpret_cast<thread_state_t>(&state),
                            ARM_DEBUG_STATE64_COUNT) == KERN_SUCCESS;
}

} // namespace

// One trace: the exception port, the thread serving it, and the watchpoint.
struct AccessTracer::Session {
    AccessTracer &owner;
    uintptr_t word;
    uint32_t control;
    mach_port_t port = MACH_PORT_NULL;
    std::atomic<bool> stopping{false};
    std::thread worker;
    // Threads running the one instruction that hit, with their watchpoint off.
    // Fixed storage, for the same reason as AccessTracer::m_slots.
    struct Step {
        thread_t thread = MACH_PORT_NULL; // null marks a free entry
        uintptr_t pc = 0;                 // the write being stepped over
    };
    std::array<Step, 128> steps{};

    // The handlers this trace replaced.
    exception_mask_t oldMasks[EXC_TYPES_COUNT];
    mach_port_t oldPorts[EXC_TYPES_COUNT];
    exception_behavior_t oldBehaviors[EXC_TYPES_COUNT];
    thread_state_flavor_t oldFlavors[EXC_TYPES_COUNT];
    mach_msg_type_number_t oldCount = 0;

    Session(AccessTracer &tracer, uintptr_t address, size_t size)
        : owner(tracer), word(address & ~kWordMask),
          control(kWcrEnable | kWcrUserMode | kWcrStore |
                  (((1u << size) - 1) << (address & kWordMask)) << kWcrByteSelectShift) {
    }

    ~Session() {
        if (port != MACH_PORT_NULL)
            mach_port_mod_refs(mach_task_self(), port, MACH_PORT_RIGHT_RECEIVE, -1);
    }

    // The entry for `thread`, or a free one for MACH_PORT_NULL. Null if none.
    Step *findStep(thread_t thread) {
        const auto it = std::find_if(steps.begin(), steps.end(),
                                     [thread](const Step &s) { return s.thread == thread; });
        return it == steps.end() ? nullptr : &*it;
    }

    bool takeExceptions() {
        if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) != KERN_SUCCESS)
            return false;
        if (mach_port_insert_right(mach_task_self(), port, port, MACH_MSG_TYPE_MAKE_SEND) !=
            KERN_SUCCESS)
            return false;
        oldCount = EXC_TYPES_COUNT;
        const kern_return_t status = task_swap_exception_ports(
            mach_task_self(), EXC_MASK_BREAKPOINT, port,
            static_cast<exception_behavior_t>(EXCEPTION_DEFAULT | MACH_EXCEPTION_CODES),
            THREAD_STATE_NONE, oldMasks, &oldCount, oldPorts, oldBehaviors, oldFlavors);
        mach_port_deallocate(mach_task_self(), port); // the task holds its own
        return status == KERN_SUCCESS;
    }

    void giveBackExceptions() {
        for (mach_msg_type_number_t i = 0; i < oldCount; i++) {
            task_set_exception_ports(mach_task_self(), oldMasks[i], oldPorts[i], oldBehaviors[i],
                                     oldFlavors[i]);
            if (MACH_PORT_VALID(oldPorts[i]))
                mach_port_deallocate(mach_task_self(), oldPorts[i]);
        }
        oldCount = 0;
    }

    // Put the watchpoint on every thread but this one, or take it off. Returns how
    // many threads accepted it.
    size_t updateThreads(bool armed) {
        thread_act_array_t threads = nullptr;
        mach_msg_type_number_t count = 0;
        if (task_threads(mach_task_self(), &threads, &count) != KERN_SUCCESS)
            return 0;
        const thread_t self = pthread_mach_thread_np(pthread_self());
        size_t updated = 0;
        for (mach_msg_type_number_t i = 0; i < count; i++) {
            if (threads[i] != self && (!armed || !findStep(threads[i])) &&
                setDebugState(threads[i], armed ? word : 0, armed ? control : 0, false))
                updated++;
            mach_port_deallocate(mach_task_self(), threads[i]);
        }
        vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(threads),
                      sizeof(*threads) * count);
        return updated;
    }

    // Returns false for an exception that is not ours, such as a real breakpoint.
    bool handle(thread_t thread, int64_t code) {
        if (code != kCodeWatchpoint && code != kCodeSingleStepOrBreakpoint)
            return false;

        arm_thread_state64_t state{};
        mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
        uint32_t opcode = 0;
        if (thread_get_state(thread, ARM_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state),
                             &count) != KERN_SUCCESS)
            return false;
        const auto pc = static_cast<uintptr_t>(arm_thread_state64_get_pc(state));
        Memory::readValue(pc, opcode);

        // A core can go on using its debug registers from before a change. So while a
        // thread is being stepped over a write, the watchpoint may report that write
        // again, and a step may be reported before the write has run or once more
        // after it. The program counter tells these apart.
        Step *step = findStep(thread);
        if (step && step->pc == pc)
            return setDebugState(thread, 0, 0, !stopping);

        if (code == kCodeSingleStepOrBreakpoint) {
            if (!step && (opcode & kBreakpointMask) == kBreakpoint)
                return false;
            if (step)
                *step = {};
            const bool armed = !stopping;
            return setDebugState(thread, armed ? word : 0, armed ? control : 0, false);
        }

        owner.record(pc, static_cast<uintptr_t>(arm_thread_state64_get_lr(state)));
        // The write has not happened yet. Let it through with the watchpoint off and
        // stop again right after it.
        //
        // Not for a store-exclusive: taking an exception cancels it, so its loop would
        // retry, hit the watchpoint and be cancelled again forever. Leave the
        // watchpoint off that thread until the next updateThreads.
        if (!step)
            step = findStep(MACH_PORT_NULL);
        const bool single = step && !stopping && (opcode & kStoreExclusiveMask) != kStoreExclusive;
        if (step)
            *step = single ? Step{thread, pc} : Step{};
        return setDebugState(thread, 0, 0, single);
    }

    // Serve one exception. Returns false if none arrived in time.
    bool serveOne(unsigned timeoutMs) {
        RaiseBuffer message{};
        if (mach_msg(&message.request.header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(message),
                     port, timeoutMs, MACH_PORT_NULL) != MACH_MSG_SUCCESS)
            return false;
        const RaiseRequest &request = message.request;
        if (request.header.msgh_id != kRaiseId) {
            mach_msg_destroy(&message.request.header);
            return true;
        }

        RaiseReply reply{};
        reply.header.msgh_bits = MACH_MSGH_BITS(MACH_MSGH_BITS_REMOTE(request.header.msgh_bits), 0);
        reply.header.msgh_size = sizeof(reply);
        reply.header.msgh_remote_port = request.header.msgh_remote_port;
        reply.header.msgh_id = request.header.msgh_id + kReplyOffset;
        reply.ndr = NDR_record;
        // On failure the kernel goes on to the next handler, which for a real
        // breakpoint means the app crashes as it would have without us.
        reply.result = request.codeCount && handle(request.thread.name, request.code[0])
                           ? KERN_SUCCESS
                           : KERN_FAILURE;
        mach_msg(&reply.header, MACH_SEND_MSG, sizeof(reply), 0, MACH_PORT_NULL,
                 MACH_MSG_TIMEOUT_NONE, MACH_PORT_NULL);

        mach_port_deallocate(mach_task_self(), request.thread.name);
        mach_port_deallocate(mach_task_self(), request.task.name);
        return true;
    }

    void run() {
        auto lastRearm = std::chrono::steady_clock::now();
        while (!stopping) {
            serveOne(kTraceRearmIntervalMs);
            // By the clock, not on a timeout: with a busy address one never comes.
            const auto now = std::chrono::steady_clock::now();
            if (now - lastRearm >= std::chrono::milliseconds(kTraceRearmIntervalMs)) {
                updateThreads(true);
                lastRearm = now;
            }
        }
        // A thread may have hit the watchpoint just before it was removed. Its
        // exception must still be answered, or the thread never runs again.
        updateThreads(false);
        while (serveOne(kTraceDrainMs)) {
        }
        giveBackExceptions();
        while (serveOne(0)) {
        }
    }
};

bool AccessTracer::start(uintptr_t address, size_t size, std::string *error) {
    auto fail = [error](const char *message) {
        if (error)
            *error = message;
        return false;
    };
    stop();
    if (!address)
        return fail("Invalid address");
    if (!size || (address & kWordMask) + size > kWordMask + 1)
        return fail("The value is not aligned");

    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    if (m_running)
        return fail("Already tracing");
    m_hitCount = 0;
    m_address = address;
    auto session = std::make_unique<Session>(*this, address, size);
    if (!session->takeExceptions()) {
        session->giveBackExceptions();
        return fail("Cannot receive exceptions");
    }

    // Arming happens on the worker, which is the one thread that must stay free to
    // answer. Wait for it, so that a write right after start() is caught.
    Session *raw = session.get();
    std::mutex readyMutex;
    std::condition_variable ready;
    bool done = false;
    size_t armed = 0;
    session->worker = std::thread([&, raw] {
        const size_t count = raw->updateThreads(true);
        {
            std::lock_guard<std::mutex> lock(readyMutex);
            armed = count;
            done = true;
            ready.notify_one();
        }
        raw->run();
    });
    {
        std::unique_lock<std::mutex> lock(readyMutex);
        ready.wait(lock, [&] { return done; });
    }
    m_session = std::move(session);
    m_running = true;
    if (!armed) {
        m_session->stopping = true;
        m_session->worker.join();
        m_session.reset();
        m_running = false;
        return fail("This device does not allow watchpoints");
    }
    return true;
}

void AccessTracer::stop() {
    std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
    if (!m_session)
        return;
    m_session->stopping = true;
    m_session->worker.join();
    m_session.reset();
    m_running = false;
}

#else // !__arm64__

struct AccessTracer::Session {};

bool AccessTracer::start(uintptr_t, size_t, std::string *error) {
    if (error)
        *error = "Needs an arm64 device";
    return false;
}

void AccessTracer::stop() {
}

#endif

AccessTracer &AccessTracer::shared() {
    static AccessTracer *instance = new AccessTracer();
    return *instance;
}

// Out of line, where Session is a complete type.
AccessTracer::AccessTracer() = default;

AccessTracer::~AccessTracer() {
    stop();
}

void AccessTracer::record(uintptr_t pc, uintptr_t lr) {
    const size_t count = m_hitCount.load();
    for (size_t i = 0; i < count; i++) {
        if (m_slots[i].pc == pc) {
            m_slots[i].count++;
            return;
        }
    }
    if (count == m_slots.size())
        return;
    m_slots[count].pc = pc;
    m_slots[count].lr = lr;
    m_slots[count].count = 1;
    m_hitCount = count + 1;
}

std::vector<AccessHit> AccessTracer::hits() const {
    std::vector<AccessHit> out;
    const size_t count = m_hitCount.load();
    for (size_t i = 0; i < count; i++)
        out.push_back({m_slots[i].pc, m_slots[i].lr, m_slots[i].count});
    std::stable_sort(out.begin(), out.end(),
                     [](const AccessHit &a, const AccessHit &b) { return a.count > b.count; });
    return out;
}

} // namespace Shirayuki
