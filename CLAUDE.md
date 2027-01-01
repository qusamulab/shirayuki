# CLAUDE.md — Shirayuki

## Project overview

Jailbroken iOS memory toolkit implemented as a Theos tweak (`.dylib` injected via Substrate/Substitute/ElleKit). ObjC++ codebase. Targets arm64, iOS 15+.

## Architecture

```
ShirayukiMemory/   — pure C++ library (no ObjC, no UIKit)
  Values/          — value types, parsing and formatting, byte helpers
  Access/          — reading, writing, patching and snapshotting memory; hex
  Process/         — images, pointer chains, threads, disassembly, speedhack,
                     write tracing
  Scan/            — value, pattern, group and pointer scans
  Workers/         — polling thread, freeze and watch managers
  Session/         — JSON and session files
GUI/Handlers/      — ObjC++ tab handlers (mix of ObjC + C++)
GUI/Controllers/   — panel lifecycle, routing, layout and action categories
GUI/Components/    — reusable UIKit views and presenters
GUI/Appearance/    — panel preferences, colors, typography and symbols
GUI/Support/       — input parsing, dispatch and C++ scan bridge
Tweak/Tweak.xm     — Logos entry point
tests/core/        — host-native C++ test suite (see Verification)
tests/ui/          — standalone UIKit component tests
scripts/           — checks that run without Theos
```

`ShirayukiMemory/` must stay free of ObjC. It is what makes the test suite
possible, and the rule has been broken before: session persistence used to live in
a `Session.mm` that pulled in `NSJSONSerialization`.

Include core headers by folder (`"Scan/Scanner.hpp"`); `ShirayukiMemory/` is the
only core include path. Folders must not depend on each other in a cycle: `Values`
depends on none of them, `Access` on `Values`, and `Session` sits on top.

## Verification

Theos is **not** needed for any of this, so it works on any machine with Xcode.
Run it before committing.

```bash
make test           # build + run the C++ core suite natively (11 suites, 947 checks)
make syntax-check   # compile and link GUI and core sources against the iPhoneOS SDK
make check          # fmt-check + test + syntax-check
make ui-test        # shared components on a booted iOS Simulator
```

`make test` works because the core is pure C++ and the Mach VM APIs it uses
(`vm_read_overwrite`, `vm_region_recurse_64`, `_dyld_*`) all exist on macOS — the
tests exercise real reads, writes, region walks and patches against the test
process's own memory. The separate UIKit suite uses a standalone test app with
sample data. Set `SIMULATOR_ID` to select a specific booted simulator.

`make syntax-check` has two phases. The second one **links**, which matters: a C
function declared without `extern "C"` and called from a `.mm` file type-checks
fine in both translation units and fails only at link time. That reached CI once.
Only `Tweak/Tweak.xm` is excluded, since it needs the Logos preprocessor.

Do not edit a test to make it pass — the tests encode intended behaviour, and
several of them assert that a previous implementation was wrong.

## Build

```bash
# Requires Theos installed at $THEOS
make clean && make          # debug build
make package                # produces packages/*.deb
make package install        # install to THEOS_DEVICE_IP
```

Packages are built rootless (`THEOS_PACKAGE_SCHEME = rootless`) — required for
iOS 15+ jailbreaks (palera1n, Dopamine, XinaA15), where a rooted `.deb` installs
to paths that do not exist. Pass `make THEOS_PACKAGE_SCHEME=` for a legacy rooted
package. `Depends` accepts `ellekit | mobilesubstrate`.

Without `$THEOS`, the Makefile still provides the verification targets above and
gives a clear error for `make`/`package`/`install`.

Build and tests run on GitHub Actions — see `.github/workflows/`.

## The C++ standard flag

`Shirayuki_CCFLAGS` must use **`-std=gnu++17`**, not `-std=c++17`.

`typeof` is a GNU extension. Plain `-std=c++17` disables it, and every ARC
weak-self idiom (`__weak typeof(self) weakSelf = self;`) then fails with
`error: expected unqualified-id`. If the flag ever has to be plain `-std=c++17`,
use `__typeof__` (double underscore, always available).

**Use weak-self in escaping blocks.** Capturing `self` directly in a repeating
`NSTimer` block or any retained callback creates a retain cycle — that is how
`SYWatchHandler`'s 500 ms refresh timer ended up running for the life of the
process with `dealloc` never called.

### Two constraints this file used to state, both false

Earlier revisions claimed the build rejected C++ templates inside `dispatch_async`
blocks in `.mm` files, and that `__weak typeof(self)` was rejected in *nested*
dispatch blocks. Both were verified false against Apple clang. Templates in a
`.mm` dispatch block compile fine, and the weak-self failure has nothing to do
with nesting — it fails in a single non-nested block too, because of the `-std`
flag above. Do not reintroduce workarounds for either.

## Key files

| File | Role |
|---|---|
| `ShirayukiMemory/ShirayukiMemory.hpp` | Compatibility umbrella; internal code includes the feature headers it uses |
| `ShirayukiMemory/ShirayukiConfig.hpp` | All tunables and limits. New magic numbers belong here |
| `ShirayukiMemory/Access/Memory.cpp` | Mach VM read/write, chunked range reads (`forEachChunk`), region enumeration, region filters |
| `ShirayukiMemory/Scan/Scanner.cpp` | Value / pattern / string / regex / fuzzy scans, result narrowing. Reads chunked copies via `Memory::forEachChunk` — never dereference target memory directly |
| `ShirayukiMemory/Scan/CandidateSet.cpp` | Every candidate of a numeric search, stored compactly within a memory budget. The search tab uses this, not `Scanner::Candidate` |
| `ShirayukiMemory/Values/ValueQuery.cpp` | What a scan keeps: parses `>100`, `10..20`, `100~5`, `?` |
| `ShirayukiMemory/Values/ValueFormat.cpp` | Type metadata, tag vocabulary, parse, format, `compareTypedBytes`, `matchesCompareMode`. Add a type here, not in a new switch |
| `ShirayukiMemory/Process/Image.cpp` | Image base / slide lookup, symbol resolution |
| `ShirayukiMemory/Access/Patch.cpp`, `Access/Hex.cpp`, `Process/Disasm.cpp` | Byte patching, hex conversion/dump, ARM64 disassembly |
| `ShirayukiMemory/Workers/PollingWorker.cpp` | The thread behind both managers: start/stop, interval, interruptible wait |
| `ShirayukiMemory/Workers/Freeze.cpp` | FreezeManager: periodic writer, auto-increment, conditional triggers |
| `ShirayukiMemory/Workers/Watchpoint.cpp` | WatchManager: polling monitor, change detection, conditional triggers |
| `ShirayukiMemory/Scan/PointerScan.cpp` | Recursive pointer chain finder, chain validation |
| `ShirayukiMemory/Scan/GroupScan.cpp` | Multi-field struct matching (anchor sweep + verify) |
| `ShirayukiMemory/Access/Snapshot.cpp` | Range capture and byte-level diff |
| `ShirayukiMemory/Access/ReadCache.cpp` | Per-thread TTL read cache for the poll loops |
| `ShirayukiMemory/Process/PointerChain.cpp` | Image + offset + dereferences: the only form of address that may be saved |
| `ShirayukiMemory/Process/ThreadList.cpp` | Thread enumeration |
| `ShirayukiMemory/Process/Speedhack.cpp`, `SymbolRebinder.cpp` | Scaled clocks, by rewriting the import tables of the app's own images |
| `ShirayukiMemory/Process/AccessTracer.cpp` | Finds writing instructions with hardware watchpoints. Its exception handler must not allocate or lock |
| `ShirayukiMemory/Session/Json.cpp` | Minimal JSON reader/writer, so the core needs no Foundation |
| `ShirayukiMemory/Session/Session.cpp` | Save/load for bookmarks, patches, freezes, chains. Addresses persist as hex strings and types as tags, so neither exceeding 2^53 nor reordering the enum corrupts a session |
| `GUI/Handlers/SYTabHandler.h` | Protocol every tab implements |
| `GUI/Support/SYInput.h/.m` | `SYFormatAddress` and `SYCommand` — the one address parser. Free functions are `extern "C"` so `.mm` callers link |
| `GUI/Support/SYFeedback.h` | `SYCopy` (pasteboard + toast) and `SYHaptic` |
| `GUI/Support/UIAlertController+SYActions.m` | Short form for adding alert and action sheet buttons |
| `GUI/Support/SYValueTypeUtil.h` | ObjC++ adapters over `ValueFormat`. Must not reimplement sizes or tag lookups |
| `GUI/Support/SYScanHelper.cpp` | Scan/narrow entry points for the search tab |
| `GUI/Support/SYDispatchUtil.h` | `SYAsync` — the background → main-queue sandwich |
| `GUI/Controllers/ShirayukiViewController.mm` | Panel lifecycle, tab routing and input drafts |
| `GUI/Controllers/ShirayukiViewController+Layout.mm` | View construction and layout; shared state is in the private header |
| `GUI/Controllers/ShirayukiViewController+Actions.mm` | Search/patch action sheets and typed memory editing |
| `GUI/Controllers/ShirayukiViewController+Session.mm` | Saving, restoring and verifying the session; the guard for patches applied at launch |
| `GUI/Support/SYClassList.cpp` | Objective-C classes and members through the C runtime. Plain C++, tested on the host |
| `GUI/Components/SYSearchHistoryView.m` | History dropdown and its own table data source |

## Conventions worth keeping

- **`ValueFormat::format` is plain and round-trippable; `formatDisplay` is annotated and display-only.** Use `format` for edit fields, session files and JSON export; `formatDisplay` for cell text. They are not interchangeable.
- **Never compare typed values with `memcmp`.** Use `compareTypedBytes`. A bytewise compare is wrong on little-endian ARM64 for every multi-byte type and for all signed and float values — this bug has been introduced twice, in search narrowing and in conditional freeze.
- **Check `Memory::read`/`write` status.** A failed read that returns a zeroed buffer is indistinguishable from a real 0, and displaying that 0 in an editable field turns a failed read into a real zero write. `readValue` returns `Status`; `tryReadValue` returns `std::optional`.
- **Parse handler input with `SYCommand`** and print addresses with `SYFormatAddress`. A bare `strtoull` reads "0x1zzz" as 0x1.
- **Check `ValueFormat::parse`'s return.** 0 means the input was rejected; writing the zeroed buffer anyway is how a typo becomes a wrong memory write.
- **Never save or restore a raw address.** ASLR makes it point at unrelated memory. Save a `PointerChain`, and check a patch with `SessionManager::checkPatch` before writing it.
- **Write code patches through `applyPatch:atAddress:label:`**, so they are listed and can be undone.
- **Bound anything sized from user input** before allocating (see `kMaxHexDumpLength`).

## Injection filter

`Shirayuki.plist` filters on `com.apple.UIKit`, so the tweak loads into every
UIKit application and the panel is available in any app without reinstalling per
target. This does include system apps.

Keep the file comment-free — it is parsed as an old-style plist by the injection
runtime, and a parse failure means the tweak silently never loads. To restrict it
to one app, replace the bundle list:

```
{ Filter = { Bundles = ( "com.your.game" ); }; }
```

## Adding a new tab

1. Create `GUI/Handlers/SYFooHandler.h` and `.mm` implementing `SYTabHandler`
2. Shared views belong in `GUI/Components/`, helpers in `GUI/Support/`. The build finds sources one folder deep by itself, so there is no file list to update
3. Add it to the `_handlers` array in `ShirayukiViewController.mm` `setupHandlers`, which also sets `viewController`

## Versioning & release

- Dev builds: version auto-computed as `BASE-dev.N+sha` in CI
- Release: `git tag v0.x.0 && git push origin v0.x.0` — **merging to main does not release anything**; the tag push is the only trigger
- **The tag is the source of truth.** `release.yml` rewrites `layout/DEBIAN/control`'s `Version:` from the tag name before building, so the committed value only affects local and dev builds. Keep it in step with the latest tag anyway.
- A failed Theos build fails the workflow before the release is published, so a bad tag yields no release — but the tag still exists and has to be deleted.

## Code style

- `clang-format` enforced in CI (`make fmt-check`)
- Run `make fmt` before committing
- C++17 via `-std=gnu++17`, `-fobjc-arc`
- Use `__weak`/`__strong` self in escaping blocks (see the standard-flag section)
