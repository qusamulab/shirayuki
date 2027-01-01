#include "Process/Speedhack.hpp"
#include "Process/Image.hpp"
#include "Process/SymbolRebinder.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <ctime>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <mutex>
#include <pthread.h>
#include <sys/time.h>

namespace Shirayuki {

namespace {

constexpr uint64_t kNsPerSecond = 1000000000ull;

// --- Original functions ---
//
// Looked up once and called through these pointers. Calling them by name would do
// for the tweak, whose own imports are left alone, but not if this library is
// linked into an image that gets redirected.
struct Originals {
    decltype(&::mach_absolute_time) machAbsolute;
    decltype(&::mach_continuous_time) machContinuous;
    decltype(&::clock_gettime) clockGettime;
    decltype(&::clock_gettime_nsec_np) clockGettimeNs;
    decltype(&::gettimeofday) getTimeOfDay;
    decltype(&::time) time;
    decltype(&::mach_wait_until) machWaitUntil;
    decltype(&::pthread_cond_timedwait) condTimedWait;
    decltype(&::pthread_cond_timedwait_relative_np) condTimedWaitRelative;
    // In frameworks the core does not link. Null when the process has not loaded them.
    double (*cfAbsoluteTime)();
    double (*caMediaTime)();
};
Originals g_original{};

template <typename F> bool lookUp(F &out, const char *name) {
    out = reinterpret_cast<F>(dlsym(RTLD_DEFAULT, name));
    return out != nullptr;
}

bool lookUpOriginals() {
    Originals found{};
    lookUp(found.cfAbsoluteTime, "CFAbsoluteTimeGetCurrent");
    lookUp(found.caMediaTime, "CACurrentMediaTime");
    if (!lookUp(found.machAbsolute, "mach_absolute_time") ||
        !lookUp(found.machContinuous, "mach_continuous_time") ||
        !lookUp(found.clockGettime, "clock_gettime") ||
        !lookUp(found.clockGettimeNs, "clock_gettime_nsec_np") ||
        !lookUp(found.getTimeOfDay, "gettimeofday") || !lookUp(found.time, "time") ||
        !lookUp(found.machWaitUntil, "mach_wait_until") ||
        !lookUp(found.condTimedWait, "pthread_cond_timedwait") ||
        !lookUp(found.condTimedWaitRelative, "pthread_cond_timedwait_relative_np"))
        return false;
    g_original = found;
    return true;
}

// --- Scaled time ---

// A tick counter running at `scale` since `realOrigin`.
struct ScaledCounter {
    uint64_t realOrigin;
    uint64_t scaledOrigin;

    uint64_t at(uint64_t real, double scale) const {
        // Another thread may have read the clock just before the origin was taken.
        const uint64_t elapsed = real > realOrigin ? real - realOrigin : 0;
        return scaledOrigin + static_cast<uint64_t>(static_cast<double>(elapsed) * scale);
    }
};

// All clocks derive from two counters, one that stops while the device sleeps and
// one that does not. Scaling each clock by itself would let them drift apart, and
// combining two separate readings could make a clock step back.
//
// Immutable once published: the hooks run on every thread, often thousands of times
// per frame, and read it without a lock. A replaced one is never freed, because a
// hook may still be using it. That costs under 100 bytes per speed change.
struct Timeline {
    double scale;
    ScaledCounter absolute;
    ScaledCounter continuous;
    // The wall clock at the moment `continuous` read `wallOrigin`.
    uint64_t wallOrigin;
    uint64_t wallNs;
    double cfTime;
};

std::atomic<const Timeline *> g_timeline{nullptr};
std::atomic<double> g_scale{1.0};
std::atomic<bool> g_installed{false};
std::atomic<size_t> g_hookCount{0};
std::mutex g_mutex; // install, uninstall and setScale

mach_timebase_info_data_t timebase() {
    static const mach_timebase_info_data_t info = [] {
        mach_timebase_info_data_t value{};
        mach_timebase_info(&value);
        return value;
    }();
    return info;
}

uint64_t ticksToNs(uint64_t ticks) {
    const auto base = timebase();
    return static_cast<uint64_t>(static_cast<__uint128_t>(ticks) * base.numer / base.denom);
}

uint64_t scaledAbsolute(const Timeline &t) {
    return t.absolute.at(g_original.machAbsolute(), t.scale);
}

uint64_t scaledContinuous(const Timeline &t) {
    return t.continuous.at(g_original.machContinuous(), t.scale);
}

uint64_t scaledWallNs(const Timeline &t) {
    return t.wallNs + ticksToNs(scaledContinuous(t) - t.wallOrigin);
}

const Timeline &timeline() {
    return *g_timeline.load(std::memory_order_acquire);
}

// Real time at scale 1, starting now.
Timeline realTimeline() {
    Timeline t{};
    t.scale = 1.0;
    t.absolute.realOrigin = t.absolute.scaledOrigin = g_original.machAbsolute();
    t.continuous.realOrigin = t.continuous.scaledOrigin = g_original.machContinuous();
    t.wallOrigin = t.continuous.realOrigin;
    t.wallNs = g_original.clockGettimeNs(CLOCK_REALTIME);
    t.cfTime = g_original.cfAbsoluteTime ? g_original.cfAbsoluteTime() : 0;
    return t;
}

// The same clocks, continuing at another speed from here.
Timeline withScale(const Timeline &t, double scale) {
    Timeline next = t;
    next.scale = scale;
    next.absolute.realOrigin = g_original.machAbsolute();
    next.absolute.scaledOrigin = t.absolute.at(next.absolute.realOrigin, t.scale);
    next.continuous.realOrigin = g_original.machContinuous();
    next.continuous.scaledOrigin = t.continuous.at(next.continuous.realOrigin, t.scale);
    return next;
}

void publish(const Timeline &t) {
    g_timeline.store(new Timeline(t), std::memory_order_release);
}

// --- Replacements ---

uint64_t hookMachAbsolute() {
    return scaledAbsolute(timeline());
}

uint64_t hookMachContinuous() {
    return scaledContinuous(timeline());
}

// The scaled reading of `clock` in nanoseconds. False for clocks that do not
// measure the passage of time, such as CPU time.
bool scaledClockNs(clockid_t clock, uint64_t &ns) {
    const Timeline &t = timeline();
    switch (clock) {
        case CLOCK_REALTIME:
            ns = scaledWallNs(t);
            return true;
        case CLOCK_MONOTONIC:
        case CLOCK_MONOTONIC_RAW:
        case CLOCK_MONOTONIC_RAW_APPROX:
            ns = ticksToNs(scaledContinuous(t));
            return true;
        case CLOCK_UPTIME_RAW:
        case CLOCK_UPTIME_RAW_APPROX:
            ns = ticksToNs(scaledAbsolute(t));
            return true;
        default:
            return false;
    }
}

int hookClockGettime(clockid_t clock, timespec *out) {
    uint64_t ns = 0;
    if (!out || !scaledClockNs(clock, ns))
        return g_original.clockGettime(clock, out);
    out->tv_sec = static_cast<time_t>(ns / kNsPerSecond);
    out->tv_nsec = static_cast<long>(ns % kNsPerSecond);
    return 0;
}

uint64_t hookClockGettimeNs(clockid_t clock) {
    uint64_t ns = 0;
    return scaledClockNs(clock, ns) ? ns : g_original.clockGettimeNs(clock);
}

int hookGetTimeOfDay(timeval *out, void *zone) {
    const int status = g_original.getTimeOfDay(out, zone);
    if (status == 0 && out) {
        const uint64_t ns = scaledWallNs(timeline());
        out->tv_sec = static_cast<time_t>(ns / kNsPerSecond);
        out->tv_usec = static_cast<suseconds_t>(ns % kNsPerSecond / 1000);
    }
    return status;
}

time_t hookTime(time_t *out) {
    const auto seconds = static_cast<time_t>(scaledWallNs(timeline()) / kNsPerSecond);
    if (out)
        *out = seconds;
    return seconds;
}

double hookCFAbsoluteTime() {
    const Timeline &t = timeline();
    return t.cfTime + static_cast<double>(ticksToNs(scaledContinuous(t) - t.wallOrigin)) /
                          static_cast<double>(kNsPerSecond);
}

double hookCAMediaTime() {
    return static_cast<double>(ticksToNs(scaledAbsolute(timeline()))) /
           static_cast<double>(kNsPerSecond);
}

kern_return_t hookMachWaitUntil(uint64_t deadline) {
    const Timeline &t = timeline();
    const uint64_t now = scaledAbsolute(t);
    if (deadline <= now)
        return KERN_SUCCESS;
    const double remaining = static_cast<double>(deadline - now) / t.scale;
    return g_original.machWaitUntil(g_original.machAbsolute() + static_cast<uint64_t>(remaining));
}

int hookCondTimedWait(pthread_cond_t *cond, pthread_mutex_t *mutex, const timespec *deadline) {
    // Leave invalid arguments for the original to report.
    if (!deadline || deadline->tv_sec < 0 || deadline->tv_nsec < 0 ||
        deadline->tv_nsec >= static_cast<long>(kNsPerSecond))
        return g_original.condTimedWait(cond, mutex, deadline);
    const Timeline &t = timeline();
    const double remaining =
        (static_cast<double>(deadline->tv_sec) * kNsPerSecond +
         static_cast<double>(deadline->tv_nsec) - static_cast<double>(scaledWallNs(t))) /
        t.scale;
    // Bounded so that "wait forever" deadlines still fit in a timespec.
    const double ns = std::clamp(remaining, 0.0, 1e18);
    timespec relative;
    relative.tv_sec = static_cast<time_t>(ns / kNsPerSecond);
    relative.tv_nsec = static_cast<long>(std::fmod(ns, kNsPerSecond));
    return g_original.condTimedWaitRelative(cond, mutex, &relative);
}

std::vector<SymbolRebinder::Binding> bindings(bool hooked) {
    auto pick = [hooked](const char *symbol, auto hook, auto original) {
        // Without the original there is nothing to scale, so leave the import alone.
        return SymbolRebinder::Binding{
            symbol, original ? reinterpret_cast<void *>(hooked ? hook : original) : nullptr};
    };
    const Originals &o = g_original;
    return {
        pick("mach_absolute_time", &hookMachAbsolute, o.machAbsolute),
        pick("mach_continuous_time", &hookMachContinuous, o.machContinuous),
        pick("clock_gettime", &hookClockGettime, o.clockGettime),
        pick("clock_gettime_nsec_np", &hookClockGettimeNs, o.clockGettimeNs),
        pick("gettimeofday", &hookGetTimeOfDay, o.getTimeOfDay),
        pick("time", &hookTime, o.time),
        pick("CFAbsoluteTimeGetCurrent", &hookCFAbsoluteTime, o.cfAbsoluteTime),
        pick("CACurrentMediaTime", &hookCAMediaTime, o.caMediaTime),
        pick("mach_wait_until", &hookMachWaitUntil, o.machWaitUntil),
        pick("pthread_cond_timedwait", &hookCondTimedWait, o.condTimedWait),
    };
}

// The image this code is in. Its own timers must keep real time.
uintptr_t ownImageBase() {
    Dl_info info{};
    dladdr(reinterpret_cast<const void *>(&ownImageBase), &info);
    return reinterpret_cast<uintptr_t>(info.dli_fbase);
}

size_t rebindBundle(bool hooked, uintptr_t only = 0) {
    size_t count = 0;
    const uintptr_t own = ownImageBase();
    for (const ImageInfo &image : Image::listBundled()) {
        if (image.base != own && (!only || image.base == only))
            count += SymbolRebinder::rebind(image, bindings(hooked));
    }
    return count;
}

// dyld calls this for every image loaded from now on, and once for each one already
// loaded while it is being registered. It cannot be unregistered.
void imageAdded(const mach_header *header, intptr_t) {
    if (g_installed.load())
        g_hookCount += rebindBundle(true, reinterpret_cast<uintptr_t>(header));
}

} // namespace

void Speedhack::setScale(double scale) {
    if (!std::isfinite(scale) || scale <= 0.0)
        scale = 1.0;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_scale.store(scale);
    if (g_installed.load())
        publish(withScale(timeline(), scale));
}

double Speedhack::scale() {
    return g_scale.load();
}

bool Speedhack::install() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_installed.load())
        return true;
    if (!lookUpOriginals())
        return false;
    timebase();

    // Publish the clocks before anything can call a replacement.
    publish(withScale(realTimeline(), g_scale.load()));
    g_hookCount = rebindBundle(true);

    // Registered before g_installed is set, so its calls for the images that are
    // already loaded do nothing.
    static bool registered = false;
    if (!registered) {
        _dyld_register_func_for_add_image(imageAdded);
        registered = true;
    }
    g_installed.store(true);
    return true;
}

void Speedhack::uninstall() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_installed.exchange(false))
        rebindBundle(false);
    g_hookCount = 0;
    g_scale.store(1.0);
}

bool Speedhack::isInstalled() {
    return g_installed.load();
}

size_t Speedhack::hookCount() {
    return g_hookCount.load();
}

} // namespace Shirayuki
