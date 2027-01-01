// Speedhack: redirecting another image's clock imports, and the scaled clocks.
#include "Process/Speedhack.hpp"
#include "syharness.hpp"

#include <cmath>
#include <cstdint>
#include <ctime>
#include <mach/mach_time.h>
#include <pthread.h>
#include <unistd.h>

using namespace Shirayuki;

extern "C" {
uint64_t probeMachAbsolute();
uint64_t probeClockNs(clockid_t clock);
uint64_t probeClockNsec(clockid_t clock);
uint64_t probeTimeOfDayNs();
void probeWaitUntil(uint64_t deadline);
int probeCondWait(pthread_cond_t *cond, pthread_mutex_t *mutex, const timespec *deadline);
}

namespace {

constexpr double kMs = 1e6;

uint64_t ticksToNs(uint64_t ticks) {
    mach_timebase_info_data_t base{};
    mach_timebase_info(&base);
    return ticks * base.numer / base.denom;
}

// Real elapsed time, from this image, which is never redirected.
uint64_t realNs() {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}

// How much faster than real time `clock` runs over a short sleep.
template <typename F> double measuredScale(F clock) {
    const uint64_t real = realNs(), start = clock();
    usleep(40 * 1000);
    const uint64_t end = clock(), realEnd = realNs();
    return static_cast<double>(end - start) / static_cast<double>(realEnd - real);
}

bool near(double value, double wanted) {
    return std::fabs(value - wanted) < wanted * 0.2;
}

} // namespace

static void testScaleIsValidated() {
    Speedhack::setScale(2.0);
    SY_CHECK_EQ(Speedhack::scale(), 2.0);
    for (double bad : {0.0, -1.0, static_cast<double>(NAN), static_cast<double>(INFINITY)}) {
        Speedhack::setScale(bad);
        SY_CHECK_EQ(Speedhack::scale(), 1.0);
    }
}

static void testClocksScale() {
    auto absolute = [] { return ticksToNs(probeMachAbsolute()); };
    SY_CHECK(near(measuredScale(absolute), 1.0));

    SY_CHECK(Speedhack::install());
    SY_CHECK(Speedhack::install()); // idempotent
    SY_CHECK(Speedhack::isInstalled());
    SY_CHECK(Speedhack::hookCount() >= 6);

    for (double scale : {4.0, 0.25, 1.0}) {
        Speedhack::setScale(scale);
        SY_CHECK(near(measuredScale(absolute), scale));
        SY_CHECK(near(measuredScale([] { return probeClockNs(CLOCK_MONOTONIC); }), scale));
        SY_CHECK(near(measuredScale([] { return probeClockNs(CLOCK_REALTIME); }), scale));
        SY_CHECK(near(measuredScale([] { return probeClockNsec(CLOCK_UPTIME_RAW); }), scale));
        SY_CHECK(near(measuredScale(probeTimeOfDayNs), scale));
    }

    // This image keeps real time.
    Speedhack::setScale(10.0);
    SY_CHECK(near(measuredScale([] { return ticksToNs(mach_absolute_time()); }), 1.0));
}

// A change of speed must not make a clock jump, and never backwards: apps subtract
// two readings and store the result unsigned.
static void testClocksAreContinuous() {
    uint64_t lastAbsolute = probeMachAbsolute();
    uint64_t lastWall = probeTimeOfDayNs();
    bool ordered = true;
    for (int i = 0; i < 2000; i++) {
        if (i % 50 == 0)
            Speedhack::setScale(i % 100 ? 0.1 : 20.0);
        const uint64_t absolute = probeMachAbsolute(), wall = probeTimeOfDayNs();
        ordered = ordered && absolute >= lastAbsolute && wall >= lastWall;
        lastAbsolute = absolute;
        lastWall = wall;
    }
    SY_CHECK(ordered);

    Speedhack::setScale(50.0);
    const uint64_t before = probeMachAbsolute();
    Speedhack::setScale(1.0);
    SY_CHECK(ticksToNs(probeMachAbsolute() - before) < 50 * kMs);
}

// A deadline read off a scaled clock has to be waited for in scaled time. Passing it
// to the real function would wait for as long as the clocks have drifted apart.
static void testDeadlinesScale() {
    Speedhack::setScale(10.0);
    usleep(20 * 1000); // drift 180 ms ahead

    uint64_t start = realNs();
    mach_timebase_info_data_t base{};
    mach_timebase_info(&base);
    probeWaitUntil(probeMachAbsolute() +
                   static_cast<uint64_t>(300 * kMs) * base.denom / base.numer);
    double waited = static_cast<double>(realNs() - start) / kMs;
    SY_CHECK(waited > 25 && waited < 200); // 300 ms at 10x

    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    const uint64_t deadline = probeClockNs(CLOCK_REALTIME) + static_cast<uint64_t>(300 * kMs);
    timespec when{static_cast<time_t>(deadline / 1000000000ull),
                  static_cast<long>(deadline % 1000000000ull)};
    pthread_mutex_lock(&mutex);
    start = realNs();
    SY_CHECK_EQ(probeCondWait(&cond, &mutex, &when), ETIMEDOUT);
    waited = static_cast<double>(realNs() - start) / kMs;
    SY_CHECK(waited > 25 && waited < 200);

    // A deadline already past returns at once.
    start = realNs();
    when.tv_sec -= 60;
    SY_CHECK_EQ(probeCondWait(&cond, &mutex, &when), ETIMEDOUT);
    SY_CHECK(static_cast<double>(realNs() - start) / kMs < 25);
    pthread_mutex_unlock(&mutex);
}

static void testUninstall() {
    Speedhack::setScale(5.0);
    Speedhack::uninstall();
    SY_CHECK(!Speedhack::isInstalled());
    SY_CHECK_EQ(Speedhack::scale(), 1.0);
    const uint64_t probe = probeMachAbsolute(), real = mach_absolute_time();
    SY_CHECK(real >= probe && ticksToNs(real - probe) < 50 * kMs);

    SY_CHECK(Speedhack::install());
    Speedhack::setScale(3.0);
    SY_CHECK(near(measuredScale([] { return ticksToNs(probeMachAbsolute()); }), 3.0));
    Speedhack::uninstall();
}

static void run() {
    testScaleIsValidated();
    testClocksScale();
    testClocksAreContinuous();
    testDeadlinesScale();
    testUninstall();
}

SY_MAIN("test_speedhack")
