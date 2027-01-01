# Features

Twelve tabs: Search, Patch, Freeze, Watch, Ptr, Saved, Browse, Dump, Classes, Speed,
Threads and Modules. Long-press a row for what can be done with it, and the action
button for what can be done with the whole tab.

## 🔍 Search

```
First scan         →  Narrow: Changed     →  Narrow: Exact 42
──────────────        ──────────────────     ────────────────
1,204,331 results     87 results             3 results
0x1A001234            0x1A001234             0x1A001234  ✓
0x1A001238            0x1A001238             0x1A005580  ✓
0x1A001240            ...                    0x1B000020  ✓
```

Enter a value and tap scan. Once there are results, the narrow bar appears and the
action button switches to filtering.

### Value types

| Type | Input example |
|---|---|
| `int8` `int16` `int32` `int64` | `100`, `-5`, `0xFF` |
| `uint8` `uint16` `uint32` `uint64` | `255` |
| `float` `double` | `3.14` |
| `hex` — IDA-style pattern | `FF 43 01 D1 ?? ?? ??` |
| `string` | `PlayerName` |
| `regex` | `HP:[0-9]+` |
| `group` — several fields of one struct | `i32=100 i32=50 0x10:f32=1.5` |

A group field is `[OFFSET:]TYPE=VALUE`. Without an offset, a field follows the previous
one, aligned as in C.

Tap the type button to open the type menu. Input accepts an optional sign and a `0x` prefix.

!!! note "Malformed input is rejected, not truncated"
    A value that is empty, unparseable, out of range for its type, or has trailing
    characters is refused with an error. It used to be silently coerced — `"12abc"`
    became `12`, and `300` as an `int8` became `44`.

### Conditions

Numeric types accept more than an exact value, for the first scan and for narrowing:

| Input | Keeps |
|---|---|
| `100` | exactly 100 |
| `>100` `<100` | above, below |
| `10..20` | from 10 to 20, both included |
| `100~5` or `100±5` | within 5 of 100 |
| `?` or nothing | every value, to narrow by behaviour |

While narrowing, empty input means **Changed**.

Every match is kept, not just the ones listed. The list shows the first 2,000. What
bounds a scan is memory: at most 256 MB, or a quarter of what iOS still allows the app.
If that runs out the status line says so.

### Where to search

The type menu also sets the scope: writable memory (the default), heap, global data,
stack, all code or the main binary. To search one library, long-press it on the Modules
tab and choose **Search in This Module**.

### Narrowing filters

Available in the narrow bar: **Changed · Unchanged · Increased · Decreased**,
**> Value · < Value**, which compare with the input field, and **Reset**.

Comparisons are **numeric**, honouring sign and floating point. A bytewise compare
gets this wrong on little-endian ARM64 — `1 → 256` is an increase, but its low byte
decreases.

### Batch modify and export

Long-press the action button for **Export to JSON** and **Batch Modify**. Batch
modify reports how many addresses were actually written, not just how many were
attempted. Both cover the listed results, so 2,000 at most.

## 🔧 Patch

```
Address      Original       Patched        State
──────────── ────────────── ────────────── ──────
0x1A001234   FF 43 01 D1    1F 20 03 D5    ✅ ON
0x1A005580   E0 03 00 AA    1F 20 03 D5    ⏸ OFF
             ↑ auto backup                 ↑ toggle
```

Input is `0xADDR HEXBYTES [label]`. Original bytes are captured before the first
write, so a patch can be toggled off. Tap a row to toggle, swipe to delete
(restoring the original first). Long-press the action button for undo and redo.

Patches are restored with the session, switched off. Long-press one and choose **Apply at
Launch** to have it written at every launch. A saved patch is an offset into its image
plus the original bytes, and it is only used when those bytes are still there. After an
app update, or while its library is not loaded, it is counted as unavailable instead;
**Retry Unavailable Patches** is in the action button's menu.

If the app quits within 10 seconds of applying patches at launch, the next launch leaves
them off, so a bad patch cannot lock you out.

## 🔒 Freeze

```
0x1A001234  =  99999  (float)  [FROZEN]   ← tap to pause
0x1A001238  =  1      (int32)  [INC +1]   ← auto-increment each tick
0x1A00123C  =  100    (int32)  [PAUSED]   ← tracked but not writing
```

Input is `0xADDR VALUE [type] [>N|<N]`. A background worker rewrites the value every
16 ms. Long-press a row to add 1 on every write instead of holding a fixed value.

With a condition, the value is written only while it holds: `0x1A001234 999 i32 <500`
refills to 999 whenever the value drops below 500.

A freeze made from a pointer chain follows the chain, so it stays on the value when the
app moves it. `NO TARGET` means the chain currently leads nowhere.

!!! info "Core API only"
    `FreezeManager::addConditional` supports writing only while a threshold
    condition holds. No UI for it yet.

## 👁 Watch

```
0x1A001234   float    42.0 → 43.0   ▲  (changed 7x)
0x1A001238   int32    99  → 99      ·  (unchanged)
0x1A00123C   int32    0   → 255     ▲  (changed 1x)
```

Input is `0xADDR [type] [>N|<N|=N]`. A 100 ms poll records previous → current and a change
count; the table refreshes twice a second while there are entries.

With a condition, or **Notify When…** in the row's menu, you are told once when it is
met. If the panel is closed, the floating button pulses instead.

### Find what writes here

**Find What Writes Here** in a row's menu lists the instructions that write to the
address, and how often. Tap one to disassemble it. It uses a hardware watchpoint on
every thread:

- Writes made by the kernel, or by Shirayuki itself, are not seen.
- An address that is written very often slows the app down while tracing.
- One address is traced at a time, and it must be aligned.
- It takes over the process's breakpoint exceptions until it stops, so do not use it
  with a debugger attached.

!!! info "Core API only"
    `WatchManager::setTrigger` attaches a compare mode, threshold and one-shot
    flag, firing a callback outside the manager lock. No UI for it yet.

## 🌿 Pointer scan

```
Target: 0x1A001234

Chain 1: [UnityFramework + 0x1234AB] → +0x10 → +0x28 → +0x00  ✓
Chain 2: [GameLib + 0xABCD00] → +0x08 → +0x00                  ✓
Chain 3: [GameLib + 0xABCD10] → +0x08 → +0x00                  ??
```

Input is `0xADDR [depth] [maxOffset]`. Finds module-relative chains that resolve
to the target, so an address survives relaunches and ASLR. Chains are stored as
`module + offset` plus a list of dereference offsets.

Tap a chain to edit, freeze, watch or bookmark the value it leads to; all of them keep
following the chain. Many chains fit by coincidence. To weed them out, relaunch the
app, find the value again, and choose **Keep Chains Leading to…** in the action button's
menu.

## 🔖 Saved

Named addresses, kept between launches. Input is `0xADDR [type] [name]`, or choose
**Bookmark** wherever an address is shown.

A bookmark survives a relaunch if it came from a pointer chain or lies in an image's
data. A plain heap address does not: the bookmark keeps its name, but leads nowhere.

## 🗂 Browse

```
0x1A001230  +0x0    100 (0x64)
0x1A001234  +0x4    98765 → 5 (0x5)          CHANGED
0x1A001238  +0x8    442503168  ptr 0x1A600000    PTR
```

Input is `0xADDR [bytes]`. Shows memory as consecutive values of the type chosen with
the type button. Tap a row to edit it, long-press to follow a pointer.

**Take Snapshot** in the action button's menu remembers the current bytes. Refresh after
something happened in the app, and the rows that differ are marked. **Show Only Changes**
hides the rest.

## 💾 Dump

```
0xADDR len      →  hex dump
0xADDR asm      →  ARM64 disassembly

0x1A001234  FF 43 01 D1   STP  x29, x30, [sp, #-0x10]!
0x1A001238  FD 03 00 91   MOV  x29, sp
0x1A00123C  1F 20 03 D5   NOP                           ← long-press for NOP, patch
```

The disassembler covers common ARM64 encodings — branches, loads/stores, moves,
arithmetic — and falls back to raw opcodes otherwise.

**Replace with NOP** goes through the patch list, so it can be switched off on the Patch
tab. **Patch…** opens that tab with the address filled in.

## {} Classes

Objective-C classes of the app. Enter part of a name, or nothing to list all. Tap a
class for its instance variables, with offsets, and its methods, with addresses. Tap a
method to disassemble or patch it. Classes of the system are not listed, but open by full name.

## ⏩ Speed

Runs the app's clock faster or slower, from 0.05× to 100×. It replaces the C time
functions (`mach_absolute_time`, `clock_gettime`, `gettimeofday`, `CACurrentMediaTime`
and others) in the app's own code, including libraries loaded later.

!!! warning "Not every app is affected"
    System frameworks keep real time, so an app that times itself with `NSDate` or
    `CADisplayLink.timestamp` does not change speed. If the app imports none of the
    replaced functions, the status line says **No effect**. A server that checks the
    time will notice a difference.

## 🧵 Threads · 📦 Modules

```
Threads                              Modules
────────────────────────────────     ─────────────────────────────────
tid 0x103  PC 0x1A2B3C4D  RUNNING    UnityFramework   0x104B00000
tid 0x207  PC 0x1B0000A0  WAITING    GameLib          0x1051C0000
```

Threads enumerates via `task_threads()` and reads ARM64 PC/SP/LR plus run state.
Modules lists loaded images with a substring filter; tap to copy the base address,
long-press to search in the module, browse or disassemble it, or copy its path.

## Sessions

When the app backgrounds, the panel saves patches, freezes, bookmarks, pointer chains
and search history to `~/Documents/Shirayuki/<bundleid>_autosave.json`. **Save Session
Now** in the Saved tab's menu writes it at once. Watches are not saved. The appearance
preference lives separately in the app’s defaults.

The next launch restores it. Nothing is written to the app's memory on its own, except
patches marked **Apply at Launch**: patches come back switched off and freezes paused.
Addresses are saved as image plus offset, or as a pointer chain, so they are right again
after ASLR has moved everything. A freeze on a plain heap address cannot be found again
and is dropped.

Addresses persist as hex strings and types as tags, so a value above 2^53 and a
future reordering of the `ValueType` enum both survive a round trip. Saves go
through a temp file and rename, so an interrupted save cannot replace a good
session with a truncated one.

## Not available in the panel

- **Hotkeys** — `SYHotkey bind:action:` exists; multi-finger gesture hit-testing
  is unimplemented.
- **Read cache** (`ReadCache`) — per-thread TTL cache for the poll loops. Complete, for
  use from C++.
