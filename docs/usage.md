# Usage

A walkthrough of the workflow that actually gets used: find a value, confirm it,
change it, keep it changed, and make the address survive a relaunch.

## The panel

Tap the snowflake to open the panel. Drag the title bar to move it and tap ✕ to close.

Tap the half-filled circle next to ✕ for **Panel appearance**. Choose **Dark**
(the default), **Light** or **System**. System follows the surrounding window.
The choice applies immediately and is saved separately for each app. The panel
also respects Reduce Motion when switching tabs and closing.

```
┌──────────────────────────────┐
│ ❄️ Shirayuki            ◐  ✕ │  ← drag here
├──────────────────────────────┤
│ 🔍 🔧 🔒 👁 🌿 🔖 🗂 💾 …    │  ← tabs, scrollable
├──────────────────────────────┤
│ [i32] [ value or pattern ] ▶ │  ← type · input · action
├──────────────────────────────┤
│ Changed Unchanged Inc Dec ⟲  │  ← narrow bar (Search, after a scan)
├──────────────────────────────┤
│ 0x104C2A100   = 100 (0x64)   │
│ 0x104C2A180   = 100 (0x64)   │  ← tap a row to act on it
│ …                            │
└──────────────────────────────┘
```

Three controls drive everything:

- **Type button** (`i32`) — tap to choose a numeric type, pattern, string, regex or
  group, and which memory to search. Changing the type clears previous results and their snapshots.
- **Input field** — the value, pattern or address. Tap it on the Search tab to see
  recent entries. Each tab keeps its own input when you switch away.
- **Action button** (▶) — runs the tab's action. **Long-press it** for extra
  actions: export, batch modify, undo/redo, remove all.

The status line shows the result count, and says so if a scan ran out of memory.
A spinner marks an active scan; submission, type changes and result interaction
are disabled until it finishes. Empty results show guidance for the next search.
The narrowing row collapses when it is not needed and scrolls horizontally when
its buttons do not fit.

Long-pressing a *row* lists what can be done with it: browse or disassemble the address,
bookmark it, copy it. Raw pattern, string and regex
results show a bounded byte preview; tapping them copies the address. Numeric
results open the value editor. The Search action menu includes **New Search** to
clear results without changing the type.

## Finding a value you can see

Say the game shows **100 HP**.

**1. Scan for it.** Search tab, type `i32`, enter `100`, tap ▶.

```
1,204,331 results · first 2,000 shown
```

Any number of matches is fine — `100` is common. All of them are kept for the next step;
only the list is limited.

**2. Change the value in-game.** Take damage. Now HP is 87.

**3. Narrow.** Enter `87` and tap ▶ — or tap **Changed** if you do not know the new
value.

```
3 results
0x104C2A100   = 87 (0x57)
0x1051C0240   = 87 (0x57)
0x1063B8000   = 87 (0x57)
```

**4. Repeat until one or two remain.** Take damage again, narrow again. Two or
three rounds is usually enough.

!!! tip "Wrong type is the most common reason a scan finds nothing"
    A displayed `100` is very often a `float`. If `i32` finds nothing, choose
    `float` and try again. Health and currency are frequently floats; counters and
    levels are usually integers.

**5. Write to it.** Tap the row. The dialog shows the current value and lets you
write a new one.

```
┌────────────────────────────┐
│ 0x104C2A100                │
│ Current: 87 (0x57) (int32) │
│ ┌────────────────────────┐ │
│ │ 87                     │ │
│ └────────────────────────┘ │
│ [Write] [Freeze] [Watch]   │
│ [Bookmark] [Browse]        │
│ [Cancel]                   │
└────────────────────────────┘
```

- **Write** — set it once.
- **Freeze** — hand it to the Freeze tab so it is held there.
- **Watch** — hand it to the Watch tab to observe changes.
- **Bookmark** — keep it under a name on the Saved tab.
- **Browse** — see what lies next to it, often the other fields of the same object.

The field is prefilled with a re-parseable form of the current value, and accepts
negative numbers, decimals and `0x` hex.

!!! note "An unreadable address is reported, not shown as 0"
    If the address has been freed since the scan, the dialog refuses to open rather
    than showing `0` — accepting that prefill would have written a real zero.

## When you cannot see the value

For a value with no on-screen number — a hidden cooldown, an invisible flag —
scan for `?` on a numeric type. That seeds every aligned slot in writable memory
as a candidate, and you then narrow purely by behaviour:

1. Enter `?`, tap ▶.
2. Do the thing that changes the value.
3. Tap **Changed**.
4. Do something that does *not* change it, tap **Unchanged**.
5. Alternate until the set is small.

**Increased** and **Decreased** are the useful ones for values that drift in one direction —
a timer counting down, score going up. Comparisons are numeric, so this works
correctly for negative and floating point values.

If you know roughly what to expect, say so: `>1000`, `10..20` or `3.5~0.1` leaves far
fewer candidates than `?`.

## Keeping a value fixed

Freeze tab. Input is `0xADDR VALUE [type] [>N|<N]`:

```
0x104C2A100 99999 i32
```

A background worker rewrites it every 16 ms.

```
0x104C2A100  = 99999 (int32)  [FROZEN]
```

- **Tap** a row to pause/resume it (`PAUSED` means still tracked, not writing).
- **Long-press** to add 1 on every write instead of holding a constant, or to write only
  while the value is above or below a limit. `0x104C2A100 999 i32 <500` refills HP only
  when it drops below 500.
- **Swipe** to delete.
- **Long-press the action button** → Remove All.

Type tags accept both short and long forms — `i32` and `int32` are the same, as are
`f32`/`float`.

## Watching a value change

Watch tab, input `0xADDR [type] [>N|<N|=N]`:

```
0x104C2A100   float    42.0 → 43.0   ▲  (changed 7x)
```

Polls every 100 ms and shows previous → current with a change count. Useful for
working out *when* something is written, and for telling a real match from a
coincidence. With a condition such as `>5000` you are notified once when it is met. The
floating button pulses if the panel is closed.

To find the *code* behind a value, long-press the row and choose **Find What Writes
Here**. Make the value change in the app, come back and choose **Show Writers**. Tapping
one disassembles it, ready to patch.

## Patching code

Dump tab first, to see what you are changing:

```
0x104C31200 asm
```

```
0x104C31200  FF 43 01 D1   STP  x29, x30, [sp, #-0x10]!
0x104C31204  FD 03 00 91   MOV  x29, sp
0x104C31208  E0 03 00 AA   MOV  x0, x1
```

Then Patch tab, `0xADDR HEXBYTES [label]`:

```
0x104C31208 1F 20 03 D5 skip damage
```

```
0x104C31208   E0 03 00 AA → 1F 20 03 D5   [ON]  skip damage
```

Original bytes are captured before the write, so:

- **Tap** to toggle the patch off and back on.
- **Swipe** to delete — the original bytes are restored first.
- **Long-press the action button** for Undo / Redo / Restore All.

`1F 20 03 D5` is ARM64 `NOP`. On the Dump tab, long-press an instruction and choose
**Replace with NOP** to make the same patch without typing.

Patches come back after a relaunch, switched off. Long-press one and choose **Apply at
Launch** to have it written every time. If the app then quits within 10 seconds, the next
launch leaves it off.

## Making an address survive a relaunch

Heap addresses change every launch. A pointer chain does not.

Pointer tab, input the address you found, optionally a depth:

```
0x104C2A100 3
```

```
[UnityFramework + 0x1234AB] → +0x10 → +0x28 → +0x00   ✓
[GameLib + 0xABCD00] → +0x08 → +0x00                  ✓
```

Each chain starts at a module-relative offset, so it is stable across launches and
ASLR. Shorter chains are usually more reliable.

Many of them fit by coincidence. Relaunch the app, find the value again, then long-press
the action button and choose **Keep Chains Leading to…** with the new address. What is
left after one or two rounds can be trusted.

Tap a chain to edit, freeze, watch or bookmark its value. These follow the chain, so they
still work after the next relaunch.

## Finding code by pattern

When you want the same routine in a future build, search for its bytes rather than
its address.

1. **Dump tab** — disassemble around the interesting code.
2. **Modules tab** — long-press the module and choose **Search in This Module**.
3. **Search tab**, type `hex`, enter an IDA-style pattern with `??` for bytes that
   will move:

```
FF 43 01 D1 ?? ?? ?? ?? E0 03 00 AA
```

Wildcards let the pattern survive recompilation.

## Sessions

Bookmarks, patches, freezes, pointer chains and search history are written to
`~/Documents/Shirayuki/<bundleid>_autosave.json` when the app goes to the
background, and reloaded on the next launch. Patches come back switched off and freezes
paused, except patches set to apply at launch. See
[Features](features.md#sessions) for what can be found again and what cannot.

## Practical notes

- **Lists show 2,000 results**, but numeric scans keep them all. Pattern, text and group
  searches stop at 2,000. Regions over 100 MB are skipped, except in a module.
- **A scan can run out of memory.** The status line says so, and the set is then
  incomplete: search a smaller scope, or start from a range instead of `?`.
- **A scan runs off the main thread**, so the app keeps running. Tapping the action
  button again while one is in flight is refused rather than starting a second.
- **Freezing a stale address does nothing visible.** If a freeze stops working
  after a while, the app moved the value — find it again, or use a pointer chain.
- **Injecting into every app includes system apps.** If SpringBoard misbehaves,
  restrict the [injection filter](install.md#restricting-which-apps-it-injects-into).
- **Nothing here is verified on device by CI.** The build and the C++ core are
  tested automatically; panel behaviour is not.
