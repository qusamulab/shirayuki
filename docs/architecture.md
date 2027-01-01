# Architecture

```
Tweak/Tweak.xm          Logos entry point and floating button
        │
GUI/Controllers/        panel lifecycle and routing; Layout / Actions / Session
        ├── Appearance/ panel preferences, dynamic colors, fonts and symbols
        ├── Components/ header, tab bar, reusable cells, toast, search history
        ├── Support/    input parsing, dispatch, C++ scan bridge
        └── Handlers/   one ObjC++ handler per tab and SYTabHandler protocol
                │
ShirayukiMemory/        pure C++
        ├── Session/    JSON and session files
        ├── Workers/    polling thread, freeze and watch managers
        ├── Scan/       value, pattern, group and pointer scans
        ├── Process/    images, pointer chains, threads, disassembly,
        │               speedhack, write tracing
        ├── Access/     reading, writing, patching, snapshots, hex
        └── Values/     value types, parsing, formatting
```

## The layering rule

**`ShirayukiMemory/` contains no Objective-C.** Not `NSString`, not
`NSJSONSerialization`, not Foundation.

This is not stylistic. It is what makes the [test suite](development.md) possible:
the Mach VM APIs the core uses (`vm_read_overwrite`, `vm_region_recurse_64`,
`_dyld_*`) all exist on macOS, so the whole core compiles and *runs* on a
development machine. Adding one Foundation call would end that.

The rule has been broken before — session persistence lived in a `Session.mm` that
used `NSJSONSerialization` to read files whose writer was hand-rolled C++. The two
halves were not round-trip compatible, and nothing noticed because the read path
had no caller. It is now `Session.cpp` on a small in-tree `Json` reader/writer.

## Core folders

Each folder depends only on ones below it in the diagram, never in a cycle.
`Values/` depends on none of them. Headers are included by folder, for example
`"Scan/Scanner.hpp"`, which keeps `ShirayukiMemory/` the only include path a client
needs. The umbrella header and `ShirayukiConfig.hpp` stay at the root.

## Feature headers

Each core API has a matching header, such as `Access/Memory.hpp` or
`Scan/Scanner.hpp`. Implementations include
only their dependencies. `ShirayukiMemory.hpp` still includes these APIs for
existing clients, so the public umbrella remains compatible. Additional APIs
such as `Workers/Freeze.hpp` and `Session/Session.hpp` remain explicit includes.

## The C++/ObjC boundary

There is no technical barrier. ObjC++ (`.mm`) files use C++ freely, including
templates inside `dispatch_async` blocks.

!!! warning "Two constraints this project used to document, both false"
    Earlier notes claimed clang rejected C++ template syntax inside `.mm` dispatch
    blocks, and that `__weak typeof(self)` was rejected in *nested* dispatch blocks.
    Both were verified false against Apple clang.

    The weak-self failure was real but misdiagnosed: `typeof` is a GNU extension,
    and `-std=c++17` disables it. The fix was the build flag, not avoiding
    weak-self. Avoiding it caused a retain cycle that kept a 500 ms timer running
    for the life of the process.

`Shirayuki_CCFLAGS` must therefore be **`-std=gnu++17`**, not `-std=c++17`.

### C linkage still matters

`GUI/Support/SYInput.m` is compiled as plain Objective-C, so it exports C symbols. Its
declarations are wrapped in `extern "C"` for C++ callers. Without that, an ObjC++
caller mangles the call and the link fails — and `-fsyntax-only` cannot see it,
because both translation units type-check fine in isolation. That is why
`make syntax-check` also links.

## Where type behaviour lives

Everything type-dependent is in **`ShirayukiMemory/Values/ValueFormat.cpp`**: byte width,
tag vocabulary, parsing, formatting, comparison. Adding a `ValueType` means
touching that file and the enum — not writing a new `switch`.

The same ten-arm switch was once spelled out in six places in the core plus three
more in the GUI, and they had drifted apart from each other.

### Two formatting functions, not one

| | Purpose | Round-trippable |
|---|---|---|
| `ValueFormat::format` | edit fields, session files, JSON export | **yes** — `parse(format(x)) == x` bit-exactly |
| `ValueFormat::formatDisplay` | table cell text | no — annotates integers as `42 (0x2A)` |

They are not interchangeable. A single function that annotated some types produced
output that could not be read back, and annotated inconsistently.

### Tag vocabulary

Two spellings per type, both accepted everywhere:

- **canonical** — `int32`, `float`, `uint64`. Stable; used in session files.
- **short** — `i32`, `f32`, `u64`. Compact; used on the type button.

`ValueFormat::toTag` returns canonical, `fromTag` accepts either. `tryFromTag`
reports an unknown tag instead of silently coercing it to `Int32`.

## Invariants worth knowing

These each correspond to a bug that shipped.

**Never compare typed values with `memcmp`.** Use `compareTypedBytes`. Bytewise
comparison is wrong on little-endian ARM64 for every multi-byte type and for all
signed and floating point values — `1 → 256` is an increase, but its low byte
decreases. This was introduced twice: in search narrowing and in conditional
freeze.

**Never dereference target memory directly.** Region lists come from a
`vm_region` snapshot while the host app keeps running, so a range that was mapped
when it was listed can be freed moments later. A direct load faults the whole host
process; a failed `Memory::read` only skips a chunk. `Scanner`, `GroupScan` and
`PointerScan` all go through `Memory::forEachChunk`, which reads chunked copies
with overlap so a match straddling a chunk boundary is found exactly once.

**Check read and write status.** A failed read leaving a zeroed buffer is
indistinguishable from a real `0`. `Memory::readValue` returns `Status`;
`tryReadValue` returns `std::optional`. Displaying an unchecked `0` in an editable
field is how a failed read became a real zero write.

**Never restore a raw address.** ASLR moves everything between launches, so an address
from a session file points at unrelated memory. `PointerChain::forAddress` turns it into
image plus offset when saving, and `SessionManager::checkPatch` compares the original
bytes before a saved patch may be written.

**An image ends where its segments end.** The heap often lies within 256 MB of one, so a
distance check reports heap addresses as part of an image. Use `Image::containing` or
`Image::segments`.

**Check `ValueFormat::parse`'s return.** `0` means rejected. Writing the zeroed
buffer anyway turns a typo into a wrong memory write.

**Bound anything sized from user input before allocating.** `Hex::dump` used to
allocate and zero-fill a caller-supplied length before reading, so a mistyped
length exhausted memory.

**Distinguish heap from stack by allocator tag, not address.** On arm64 the entire
user address space sits above 4 GB, so an address threshold classifies nothing.
`RegionInfo::userTag` carries the kernel `VM_MEMORY_*` tag; `DataOnly` uses real
Mach-O `__DATA*` segment bounds.

## Background workers

`FreezeManager` (16 ms) and `WatchManager` (100 ms) each own a `PollingWorker`,
which runs one pass, waits for the interval, and repeats.

- Both managers are mutex-guarded, and **callbacks fire outside the lock** — deliberately,
  to avoid re-entering the manager from a callback.
- The worker waits on a `condition_variable` rather than sleeping, so `stop()` returns
  promptly instead of blocking for a whole interval.
- `start()`/`stop()` are serialised: assigning to a still-joinable `std::thread`
  calls `std::terminate`.
- The singletons are **deliberately leaked**. A function-local static would be
  destroyed at `atexit`, and joining a worker thread during host-process teardown
  is a known way to deadlock. Their constructors are public so tests can own an
  instance instead.

## Numeric searches

`CandidateSet` holds every address a search is still considering. It stores one block per
scanned chunk: the chunk and a bitmap while many slots match, slot numbers and values
once few do. An unknown-value scan of tens of millions of slots therefore costs little
more than the memory it covers. It works within a memory budget and reports when that
ran out.

`ValueQuery` is the condition for a slot, for the first scan and for narrowing alike. The
narrow bar, the input field and the Watch tab all build one.

## Speedhack

`SymbolRebinder` rewrites the imported-function tables of the app's own images, so calls
to the clock functions reach replacements. Nothing in system code is patched, which keeps
UIKit and the panel on real time. A `Timeline` maps real to scaled time. Changing the
speed publishes a new one that continues from the current value, without a lock, because
clocks are read from every thread, all the time.

The panel never uninstalls it. That would set the clocks back to real time, and code that
measures intervals does not expect negative ones.

## Write tracing

`AccessTracer` sets an ARM hardware watchpoint on every thread and receives the
exceptions on a Mach port. A write stops its thread *before* the instruction runs, so the
worker records it, removes the watchpoint, single-steps the thread and puts it back.

The stopped thread may hold any lock, including malloc's. The worker therefore neither
allocates nor locks while handling an exception; hits go into a fixed table of atomics.
Load-exclusive/store-exclusive pairs cannot be single-stepped, since the exception clears
the exclusive monitor and the loop would never end.

## Panel appearance

`SYAppearance` applies the selected style to the panel controller. The preference
lives in the app’s defaults under `org.shirayuki.panel.appearance`. An absent or
unknown value selects Dark. System uses UIKit’s unspecified style so an existing
panel follows changes in the enclosing window.

`SYTheme` supplies dynamic colors. Use `onFill` for content on a solid accent,
badge or notification. Layer borders use a fixed color because assigning a
`CGColor` resolves a dynamic color only once.

`SYPanelHeader` lays out the title and both buttons. `SYPanelTabBar` handles
selection, scrolling and the indicator. A refresh of the current tab preserves
the user's horizontal scroll position. `SYResultCell` owns registration and
reuse across all tabs.

The panel registers its view with `SYToast`, which holds it weakly. Notifications
stay in that view and new messages replace the previous banner. A hidden panel
suppresses new messages.

## Tabs

Each tab is one class implementing `SYTabHandler` (`GUI/Handlers/SYTabHandler.h`): title,
icon, placeholder, type label, action icon, plus `performAction:` and the table
data methods. Optional hooks cover row selection, deletion, long-press and row
height. `addActionsForRow:toSheet:` and `addActionsToSheet:` fill the long-press sheets.

`ShirayukiViewController` owns the handler array and routes to the selected one.

Handlers keep core types (`Patch`, `ThreadInfo`, `PointerChain`) as their row
model. Freeze and Watch keep none: their rows read the manager's own list, so the
table cannot disagree with what the worker is doing.

View construction lives in `ShirayukiViewController+Layout.mm`; action sheets and
memory editing live in `+Actions.mm`; saving and restoring live in `+Session.mm`. `+Private.h` shares internal properties
without expanding the public controller API. Concrete handler references keep
cross-tab actions independent of tab ordering.

Numeric searches use `CandidateSet`, and the table lists its first `kMaxScanResults`
addresses. Pattern and text searches go through `SYScanScope`, group searches through
`GroupScanner`. The GUI does not maintain a second comparison implementation.

`SYSearchHistoryView` owns a separate table and backdrop. History rows cannot be
routed to result editing or deletion, and its height is recalculated on each show.
Handlers can expose `isBusy`, `statusText` and `emptyStateMessage` for panel
feedback. Busy scans disable submission, type changes and result interaction.

## Configuration

All limits and tunables are in **`ShirayukiMemory/ShirayukiConfig.hpp`** —
scan caps, chunk size, worker intervals, the widest value size, dump bounds. New
magic numbers belong there. It was previously included by 2 of 12 translation
units, with the same constants duplicated as literals elsewhere.

## Injection filter

`Shirayuki.plist` decides which processes the tweak loads into. It filters on
`com.apple.UIKit`, which matches every UIKit application — including system apps.

```
{ Filter = { Bundles = ( "com.your.game" ); }; }
```

!!! warning
    It is an *old-style* plist, not XML, and it must stay comment-free. A parse
    failure is silent: the tweak simply never loads. It shipped once with the
    literal placeholder `com.example.targetapp`, so it matched nothing at all.
