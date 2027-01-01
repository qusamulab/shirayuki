// A separate image that reads the clocks, standing in for the host app in
// test_speedhack. The speedhack leaves its own image alone, so the calls it should
// redirect have to come from another one.
#include <cstdint>
#include <ctime>
#include <mach/mach_time.h>
#include <pthread.h>
#include <sys/time.h>

extern "C" {
uint64_t probeMachAbsolute() {
    return mach_absolute_time();
}
uint64_t probeClockNs(clockid_t clock) {
    timespec now{};
    clock_gettime(clock, &now);
    return static_cast<uint64_t>(now.tv_sec) * 1000000000ull + static_cast<uint64_t>(now.tv_nsec);
}
uint64_t probeClockNsec(clockid_t clock) {
    return clock_gettime_nsec_np(clock);
}
uint64_t probeTimeOfDayNs() {
    timeval now{};
    gettimeofday(&now, nullptr);
    return static_cast<uint64_t>(now.tv_sec) * 1000000000ull +
           static_cast<uint64_t>(now.tv_usec) * 1000ull;
}
void probeWaitUntil(uint64_t deadline) {
    mach_wait_until(deadline);
}
int probeCondWait(pthread_cond_t *cond, pthread_mutex_t *mutex, const timespec *deadline) {
    return pthread_cond_timedwait(cond, mutex, deadline);
}
}
