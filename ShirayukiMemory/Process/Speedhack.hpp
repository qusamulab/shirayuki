#ifndef SHIRAYUKI_SPEEDHACK_HPP
#define SHIRAYUKI_SPEEDHACK_HPP

#include <cstddef>
#include <cstdint>

namespace Shirayuki {

// Speedhack — makes the host app's own code see time pass faster or slower.
//
// Replaces the C time functions imported by the main executable and the images in
// its bundle: mach_absolute_time, mach_continuous_time, clock_gettime,
// clock_gettime_nsec_np, gettimeofday, time, CFAbsoluteTimeGetCurrent and
// CACurrentMediaTime. mach_wait_until and pthread_cond_timedwait take a deadline on
// those clocks, so they are replaced too and wait for the matching real time.
//
// System frameworks keep real time, and so does this library. An app that times
// itself with NSDate or CADisplayLink.timestamp is therefore not affected.
namespace Speedhack {

// Set the multiplier: 1.0 = normal, 2.0 = twice as fast, 0.5 = half speed.
// Non-positive or non-finite values mean 1.0. Time continues from its current
// value, so no clock jumps or runs backwards.
void setScale(double scale);
double scale();

// Replace the functions, also in images loaded later. Idempotent. Returns false if
// a function to replace could not be found, in which case nothing is changed.
bool install();

// Put the original functions back and reset the scale. Every clock jumps to real
// time, which is a jump backwards after running fast. To return to normal speed in
// a running app, use setScale(1.0) instead.
void uninstall();
bool isInstalled();

// Imports redirected so far. 0 means the app uses none of these functions directly
// and will not change speed.
size_t hookCount();

} // namespace Speedhack
} // namespace Shirayuki

#endif // SHIRAYUKI_SPEEDHACK_HPP
