// AccessTracer: does it name the instruction that writes, and let the app carry on?
#include "Process/AccessTracer.hpp"
#include "syharness.hpp"

#include <atomic>
#include <chrono>
#include <dlfcn.h>
#include <string>
#include <sys/sysctl.h>
#include <thread>

using namespace Shirayuki;

namespace {

alignas(8) volatile int32_t g_words[2];
alignas(8) std::atomic<int32_t> g_atomic{0};

__attribute__((noinline)) void writeFirst(int32_t value) {
    g_words[0] = value;
}
__attribute__((noinline)) void writeSecond(int32_t value) {
    g_words[1] = value;
}

template <typename F> bool isInside(uintptr_t pc, F *function) {
    Dl_info info{};
    return dladdr(reinterpret_cast<const void *>(pc), &info) &&
           info.dli_saddr == reinterpret_cast<const void *>(function);
}

int systemFlag(const char *name) {
    int value = 0;
    size_t size = sizeof(value);
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? value : 0;
}

} // namespace

static void testRejectsBadRequests() {
    AccessTracer tracer;
    std::string error;
    SY_CHECK(!tracer.start(0, 4, &error));
    SY_CHECK(!error.empty());
    SY_CHECK(!tracer.start(reinterpret_cast<uintptr_t>(&g_words) + 6, 4, &error));
    SY_CHECK(!tracer.start(reinterpret_cast<uintptr_t>(&g_words), 16, &error));
    SY_CHECK(!tracer.isRunning());
    tracer.stop(); // harmless when idle
}

static void testFindsWriter() {
    AccessTracer tracer;
    std::string error;
    SY_CHECK(tracer.start(reinterpret_cast<uintptr_t>(&g_words[0]), sizeof(int32_t), &error));
    SY_CHECK(tracer.isRunning());
    for (int i = 1; i <= 20; i++) {
        writeFirst(i);
        writeSecond(i); // the same 8-byte word, but not the traced value
    }
    SY_CHECK_EQ(static_cast<int>(g_words[0]), 20); // every write went through
    tracer.stop();
    SY_CHECK(!tracer.isRunning());

    auto hits = tracer.hits();
    SY_CHECK_EQ(hits.size(), 1u);
    if (!hits.empty()) {
        SY_CHECK(isInside(hits[0].pc, &writeFirst));
        SY_CHECK_EQ(hits[0].count, 20u);
    }

    writeFirst(99);
    SY_CHECK_EQ(tracer.hits().empty() ? 0u : tracer.hits()[0].count, 20u);
}

// Threads that start after the trace are picked up, and stopping while they are
// writing leaves none of them suspended.
static void testThreadsAndStop() {
    AccessTracer tracer;
    SY_CHECK(tracer.start(reinterpret_cast<uintptr_t>(&g_words[1]), sizeof(int32_t)));
    std::atomic<bool> quit{false};
    std::atomic<int> writes[3] = {};
    std::thread threads[3];
    for (int t = 0; t < 3; t++) {
        threads[t] = std::thread([&, t] {
            while (!quit) {
                writeSecond(t);
                writes[t]++;
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    auto hits = tracer.hits();
    SY_CHECK_EQ(hits.size(), 1u);
    SY_CHECK(!hits.empty() && isInside(hits[0].pc, &writeSecond));
    tracer.stop();

    int before[3];
    for (int t = 0; t < 3; t++)
        before[t] = writes[t];
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    for (int t = 0; t < 3; t++)
        SY_CHECK(writes[t] > before[t]);
    quit = true;
    for (auto &thread : threads)
        thread.join();
}

// Store-exclusive loops must make progress while traced.
static void testAtomicsDoNotHang() {
    AccessTracer tracer;
    SY_CHECK(tracer.start(reinterpret_cast<uintptr_t>(&g_atomic), sizeof(int32_t)));
#if defined(__arm64__)
    for (int i = 0; i < 3; i++) {
        int32_t value;
        uint32_t failed;
        __asm__ volatile("1: ldxr %w0, [%2]\n"
                         "   add %w0, %w0, #1\n"
                         "   stxr %w1, %w0, [%2]\n"
                         "   cbnz %w1, 1b\n"
                         : "=&r"(value), "=&r"(failed)
                         : "r"(&g_atomic)
                         : "memory");
    }
#endif
    tracer.stop();
    SY_CHECK_EQ(g_atomic.load(), 3);
}

static void run() {
    testRejectsBadRequests();
#if defined(__arm64__)
    if (systemFlag("kern.hv_vmm_present") || !systemFlag("hw.optional.watchpoint")) {
        std::fprintf(stderr, "SKIP: no hardware watchpoints on this machine\n");
        return;
    }
    testFindsWriter();
    testThreadsAndStop();
    testAtomicsDoNotHang();
#endif
}

SY_MAIN("test_tracer")
