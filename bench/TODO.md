# Phase 4: Measuring the baseline

This is a study guide for Phase 4 of the [roadmap](../docs/roadmap.md). It explains each item, why it matters for Topaz, and what to watch out for. Check items off as you go.

**Why this phase exists:** Phase 5 replaces `std::map`, `std::list` and `std::unordered_map` with custom structures, one at a time. Each swap will be judged by "is it faster, and by how much?". You can only answer that if you have numbers from *before* the swap, taken the same way on the same machine. Phase 4 produces those numbers. Making anything faster is not part of this phase.

---

## Contents

**Learn**
1. [Latency percentiles](#1-latency-percentiles-p50-p99-p999)
2. [How Google Benchmark works](#2-how-google-benchmark-works)
3. [Realistic workloads](#3-realistic-workloads)
4. [Profiling](#4-profiling)

**Build**
5. [Workload generator](#5-workload-generator)
6. [The four benchmarks](#6-the-four-benchmarks)
7. [Per-operation latency histogram](#7-per-operation-latency-histogram)
8. [Recording the baseline](#8-recording-the-baseline)

---

## Learn

### 1. Latency percentiles (p50, p99, p99.9)

- [ ] Understand why percentiles matter more than the average

**Latency vs throughput.** *Latency* is how long one operation takes (e.g. "this `submit` took 180 ns"). *Throughput* is how many operations finish per unit of time (e.g. "5 million submits per second"). They're related but not the same: a system can have great throughput while some individual operations are very slow.

**What a percentile is.** Time every operation, sort the times, and read off positions:

| Name | Meaning |
|---|---|
| p50 (median) | half of the operations were faster than this |
| p99 | 99% were faster; 1 in 100 was slower |
| p99.9 | 1 in 1,000 was slower |
| max | the single slowest one |

The slow end of the distribution (p99 and above) is called the **tail**, and its latency is **tail latency**.

**Why the average misleads.** Suppose 999 operations take 100 ns and 1 takes 100,000 ns (100 µs):

- mean ≈ 200 ns. That looks like "everything takes about 200 ns", which describes none of the operations.
- p50 = 100 ns, p99.9 = 100,000 ns. This tells you what actually happened: usually fast, occasionally 1,000× slower.

**Why the tail matters for a matching engine.**

- The engine processes orders one at a time. When one order takes 100 µs, every order queued behind it waits too, so a single slow operation delays many others.
- Trading firms care about the worst moments, because those are often the busiest moments (big news, volatile prices), when being slow costs the most.
- At millions of orders per day, "1 in 1,000" happens thousands of times a day.

**Where tail latency comes from in today's book.** You don't need to fix any of these now. They're here so you know what to look for in the numbers:

- `std::map` and `std::list` allocate a heap node when a new price level or resting order is added. The allocator is usually fast, but occasionally takes a much slower path.
- `std::unordered_map` occasionally **rehashes**: when it gets too full it allocates a bigger table and moves every element. That one insert is far slower than the rest.
- The caller's `std::vector<Event>` grows (reallocates and copies) when it runs out of capacity.
- A sweep through many levels does more work than an order that just rests. That isn't noise; some operations really are bigger.
- Things outside your code: the OS interrupting the thread, CPU frequency changes, cache misses.

**Term you'll see: coordinated omission.** If a load generator waits for each operation to finish before sending the next, a slow operation also delays the *start* of the next ones, so the measurements quietly leave out the waiting time real clients would have seen. It mostly matters when simulating clients that send at a fixed rate (Phase 7, networking). For Phase 4's back-to-back microbenchmarks you can just be aware of it.

**Check yourself:** given 10 timings, compute p50 and p90 by hand. Then explain why the mean of `{100, 100, 100, 100, 10000}` is a bad summary.

---

### 2. How Google Benchmark works

- [ ] Understand the benchmark loop, `DoNotOptimize`, `ClobberMemory`, fixtures and `Range`

Google Benchmark is already set up: [`bench/CMakeLists.txt`](CMakeLists.txt) builds `tpz_bench`, and [`smoke_bench.cpp`](smoke_bench.cpp) is a minimal example. Read it alongside this section.

#### The benchmark loop

```cpp
#include <benchmark/benchmark.h>

static void bm_something(benchmark::State& state) {
  // setup: runs once per run, not timed
  for (auto _ : state) {
    // the body is timed, and run many times
  }
  // teardown: not timed
}
BENCHMARK(bm_something);
```

- You don't choose the number of iterations. The library runs the loop, checks how long that took, and keeps increasing the count until the total time is long enough to measure reliably (by default about 0.5 s of CPU time).
- The reported **Time** and **CPU** columns are the **average time per iteration**: total time ÷ iterations. That's a mean, not a percentile, which is why item 7 (the histogram) exists.
- **Time** is wall-clock time; **CPU** is time the thread actually spent on the CPU. For single-threaded code that doesn't sleep or wait they should be close. A big gap means something else was competing for the CPU.

#### `DoNotOptimize` and `ClobberMemory`

The compiler is allowed to delete code whose result is never used. In a benchmark that's a disaster, because you end up timing an empty loop:

```cpp
for (auto _ : state) {
  int x = expensive();  // never used, so the compiler may delete the call
}
```

- `benchmark::DoNotOptimize(value)` tells the compiler "assume this value is used by something you can't see". The computation that produced it must really happen.
- `benchmark::ClobberMemory()` tells the compiler "assume any memory may have been read or written here". Writes to memory before it must actually be done by that point and can't be skipped or merged.

Rough rule: put `DoNotOptimize` on the result (or on the object being changed, such as the book or the events vector) of whatever you're measuring. Use `ClobberMemory` when the work is a write to memory that nothing reads afterwards.

For Topaz this matters less than in a tiny arithmetic benchmark, because `submit` changes a book that later iterations read. Still, if an operation ever looks impossibly fast (a few nanoseconds), suspect that the compiler removed it.

#### Pausing the timer

`state.PauseTiming()` / `state.ResumeTiming()` exclude part of the loop body from the measurement. They're tempting for "reset the book after each iteration", but each call is expensive (it reads clocks itself, often hundreds of ns or more), and that cost leaks into results for operations that are themselves only ~100 ns. Use them rarely: for example, once every few thousand iterations to refill a batch, not on every iteration. Item 6 shows where this comes up.

#### Fixtures

A fixture is a class with shared setup and teardown, like GoogleTest fixtures:

```cpp
class BookFixture : public benchmark::Fixture {
 public:
  void SetUp(const benchmark::State& state) override { /* build a book */ }
  void TearDown(const benchmark::State& state) override { /* ... */ }
};

BENCHMARK_DEFINE_F(BookFixture, bm_cancel)(benchmark::State& state) {
  for (auto _ : state) { /* ... */ }
}
BENCHMARK_REGISTER_F(BookFixture, bm_cancel);
```

Note: `SetUp` runs once **per run of the benchmark** (and per repetition), not once per iteration. If every iteration needs a fresh book, a fixture alone doesn't give you that.

#### Arguments and `Range`

Most interesting questions are "how does the cost change as X grows?". For example, how does cancel time change with the number of resting orders? Arguments let one benchmark run at several sizes:

```cpp
BENCHMARK(bm_cancel)->Arg(100)->Arg(10'000);         // exactly these values
BENCHMARK(bm_cancel)->Range(8, 8 << 10);             // 8, 64, 512, 4096, 8192
BENCHMARK(bm_cancel)->RangeMultiplier(2)->Range(8, 1024);  // 8, 16, 32, ..., 1024
BENCHMARK(bm_sweep)->Args({10, 5});                  // several arguments at once
BENCHMARK(bm_sweep)->ArgsProduct({{10, 100}, {1, 5, 20}});  // every combination
```

Inside the benchmark, read them with `state.range(0)`, `state.range(1)`, ...

`Range` multiplies by 8 by default; `RangeMultiplier` changes the factor. The result is one output row per value, so you can see how the cost grows.

#### Other things you'll use

- **Counters:** `state.SetItemsProcessed(n)` adds an items-per-second column. `state.counters["name"] = value` adds a custom column. Item 7 uses these.
- **Units:** `->Unit(benchmark::kNanosecond)` keeps every row in the same unit, which is easier to compare.
- **Repetitions:** `--benchmark_repetitions=10` runs each benchmark 10 times and reports mean, median, standard deviation and coefficient of variation (CV) *across the runs*. That tells you how noisy the measurement is. Add `--benchmark_report_aggregates_only=true` to hide the individual runs.
- **Filtering:** `--benchmark_filter=cancel` runs only benchmarks whose names match the regular expression.
- **Saving results:** `--benchmark_out=results.json --benchmark_out_format=json` writes machine-readable results, so you can compare runs later. Google Benchmark ships a `compare.py` script (in `tools/` of its repo) that diffs two JSON files.

#### Reading the header

Every run prints a header with the CPU count, clock speed and cache sizes, and sometimes a warning such as `CPU scaling is enabled, the benchmark real time measurements may be noisy`. Keep this header with any results you record (item 8). It's part of what the numbers mean.

**Check yourself:** write a benchmark that times summing a `std::vector<int>` for sizes 1,000 to 1,000,000. Run it without `DoNotOptimize` on the sum, then with it, and explain the difference.

---

### 3. Realistic workloads

- [ ] Understand why the workload decides what the benchmark tells you

A benchmark answers "how fast is this code *on this input*?". Change the input and the answer changes, sometimes completely. Most real performance mistakes come from measuring the wrong input, not from measuring badly.

**What real order flow looks like:**

- **Most orders are near the top of the book.** Prices cluster within a few ticks of the best bid and ask. Few orders are placed far away.
- **Most orders are cancelled, not filled.** Market makers constantly post orders and pull them as prices move. On many venues, cancels outnumber trades many times over. Ratios of 10:1 to 100:1 or more are often quoted, depending on the venue. So **cancel is often the most frequent operation**, not matching.
- **Most new orders rest rather than trade immediately.** Orders that cross the spread are a minority.
- **The book has a steady depth.** It doesn't grow forever, because orders get cancelled or filled about as fast as they arrive.

**Why this matters for Topaz specifically:**

- Cancel currently finds the order in the hash map, then does a linear `std::find` through its level's `std::list`. Its cost depends on **how many orders sit at that level**. A benchmark with one order per level makes cancel look cheap; one with 1,000 orders per level makes it look very different. Both are "cancel", but they measure different things.
- Adding at an existing price is a `std::map` lookup plus a list `push_back`. Adding at a new price also inserts a map node. Prices clustered near the mid mostly hit existing levels; spread-out prices create many levels.
- An incoming order on an empty book does almost nothing. A benchmark that starts from an empty book and never fills it measures the easiest possible case.

**Common traps:**

- **Measuring the empty book.** Always fill the book to a realistic depth *before* timing starts. This is called warming up, or prefilling.
- **Drift.** A benchmark that only adds orders grows the book on every iteration, so iteration 1,000,000 runs on a much bigger book than iteration 1. The average then describes no real state. Keep the book roughly the same size while you measure.
- **Measuring the generator.** If you produce random orders inside the timed loop, you're timing the random number generator too. Generate the whole request stream first, then replay it inside the loop.
- **Unrepeatable inputs.** Use a fixed seed, so every run, and every Phase 5 comparison, uses exactly the same input. This is the same idea as the determinism rule for the engine.

**Check yourself:** for each of `bm_add_non_crossing`, `bm_cancel`, `bm_match_sweep`, write down which book property (depth, orders per level, number of levels) you expect its cost to depend on, before you measure it.

---

### 4. Profiling

- [ ] Profile at least one benchmark on your platform

A benchmark tells you *how long* something takes. A profiler tells you *where* that time goes: which functions, and which lines. Use benchmarks to decide whether something changed, and profilers to understand why.

**Two kinds of profiler:**

- **Sampling** (perf, the Visual Studio profiler): thousands of times per second, the profiler interrupts the program and records which function was running. Functions that show up in many samples are where the time goes. You don't change the code, and the overhead is low. It can't tell you about one specific slow call, only where time goes overall.
- **Instrumenting** (Tracy): you mark regions in the code, and every time one runs, its start and end time are recorded. That gives exact timings for individual calls, including the rare slow ones, but you have to add code, and the profiler becomes a dependency. Per CLAUDE.md, adding Tracy to the `topaz` library needs a conversation first.

For Phase 4, a sampling profiler on the benchmark executable is enough.

**Getting a useful profile:**

- **Profile an optimized build.** Debug builds spend their time in completely different places.
- **But you need debug symbols**, or the profiler shows addresses instead of function names. The `Release` build type doesn't include them. `RelWithDebInfo` does: on GCC and Clang it's `-O2 -g` rather than Release's `-O3`, so the numbers are close but not identical. On MSVC it's `/O2 /Zi`. `bench/CMakeLists.txt` will warn that the build type isn't Release; for profiling that's fine. Take your *recorded numbers* from a Release build.
- **Expect inlining.** Small functions are inlined into their callers, so they don't appear separately. `sweep_book` may show up as part of `OrderBook::sweep` or `dispatch`. Don't be surprised if a function you expected is missing.
- **Expect standard library names.** With the current containers, much of the profile will be things like `std::_Tree<...>::_Find_lower_bound` or `std::__detail::_Hashtable<...>::find`, plus `malloc`/`operator new`. That's normal, and it's what Phase 5 will start from.

**On your platforms:**

- **Windows, Visual Studio profiler:** Debug → Performance Profiler → CPU Usage, then choose the `tpz_bench` executable as the target. It shows a call tree and "hot path" view. It needs a PDB (debug info) next to the exe.
- **Windows, Windows Performance Recorder/Analyzer (WPR/WPA):** system-wide and very powerful, but a steeper learning curve. Optional.
- **Linux (Fedora), `perf`:**
  ```sh
  perf record -g ./tpz_bench --benchmark_filter=cancel
  perf report
  ```
  `-g` records call stacks. If the stacks look broken, try `perf record --call-graph dwarf` (bigger files, more reliable), or build with `-fno-omit-frame-pointer`. `perf stat ./tpz_bench ...` gives hardware counters (cycles, instructions, cache misses, branch misses). Those become very useful in Phase 5.
- **Flame graphs:** a common way to view `perf` output. Each box is a function, its width is its share of the samples, and callers sit below the functions they call. Look for Brendan Gregg's FlameGraph scripts, or tools like `hotspot` that read `perf.data` directly.

**Check yourself:** profile `bm_cancel` with many orders per level and find what fraction of the time is spent in `std::find` over the level's list versus the hash map lookup.

---

## Build

### 5. Workload generator

- [ ] Workload generator: configurable mix of add/cancel/match, prices clustered near mid

The purpose is to produce a stream of `Request`s that looks like the flow described in item 3, reproducibly. Unlike the test generator in [`tests/common/order_flow_gen.hpp`](../tests/common/order_flow_gen.hpp), which aims to hit edge cases and rejection paths, this one aims to look like *normal* traffic.

**Things it should let you configure:**

- **Operation mix**: weights for "add that rests", "add that crosses" (or market order), and "cancel". Example: 50% add-resting, 5% crossing, 45% cancel. Make it easy to change, because you'll want to see how results move with the mix.
- **Price distribution**: centred on a mid price, most orders within a few ticks. The test generator's `BinomialHalf` already gives a bell-shaped distribution you could reuse or copy.
- **Quantity distribution**: something simple, e.g. uniform over a small range.
- **Target book depth**: how many orders should be resting before measurement starts and, roughly, while it runs.
- **Seed**: fixed by default.

**The hard part: cancels need live ids.** A realistic cancel targets an order that is actually resting. The test generator deliberately doesn't do that (it picks any id seen so far; see "Generated cancels target any id seen so far" in [`docs/decisions.md`](../docs/decisions.md)). For benchmarking you want most cancels to succeed, or you're mostly timing the "not found" path.

Ids are assigned by the book (1, 2, 3, ... per accepted order), so the generator has to know which orders are still resting. Some ways to approach it, with trade-offs to think through:

- **Run the stream through a real book while generating it**, read the `Accepted`, `Fulfilled` and `Canceled` events, and keep a set of live ids. That's simple and exact, and the generation cost doesn't matter because it happens before timing.
- **Predict ids without a book**: possible for orders you know will rest, but crossing orders, partial fills and fills of resting orders make it error-prone.

Either way: **generate the whole stream up front**, store it in a `std::vector<Request>`, and only replay it inside the timed loop.

**Steady state.** For a mixed workload, keep adds and cancels balanced (including orders removed by fills), so the book stays near the target depth. A quick check: print the book's order count at the end of the stream and compare it with the start.

**Where it lives.** It can go in `bench/`, or it can reuse pieces of `tests/common/` (e.g. the `SplitMix64` and distributions in `random.hpp`). If you share code between `tests/` and `bench/`, decide whether to move it somewhere both can include, and record that in `docs/decisions.md`.

---

### 6. The four benchmarks

- [ ] `bm_add_non_crossing`
- [ ] `bm_cancel`
- [ ] `bm_match_sweep`
- [ ] `bm_mixed_workload`

These go in `bench/order_book_bench.cpp`. It's already listed (commented out) in [`bench/CMakeLists.txt`](CMakeLists.txt); uncomment it when the file exists.

Each of the first three isolates **one operation** so you can see its cost on its own. The fourth combines them into realistic traffic. Common to all of them:

- **Prefill the book outside the timed region** to the depth you're testing, using `Range`/`Args` to try several depths.
- **Reuse one `std::vector<Event>`** across iterations and `clear()` it each time. `clear()` keeps the allocated capacity, so you aren't timing vector allocation on every call. Decide whether that's what you want to measure and note it. It is what a real caller would do with a caller-owned buffer.
- **Keep the book's state stable across iterations** (see "drift" in item 3). Each benchmark has its own way of doing that, described below.

#### `bm_add_non_crossing`

**Measures:** submitting a GTC limit order that doesn't cross, so it just rests. This is the cost of `dispatch` + an empty `sweep` + `rest`.

**Parameters to vary:** book depth, and whether new orders land on *existing* price levels (map lookup + list append) or *new* ones (map insert as well).

**Keeping state stable:** every iteration adds an order, so the book grows. Options:

- Add orders in batches of N, then pause timing, cancel or rebuild, and resume. Pausing once per batch, not once per order, keeps the pause overhead small.
- Time an add + cancel pair together. Simple and stable, but it measures two operations, so you'd subtract `bm_cancel` to estimate the add alone, which is imprecise.

Think about which you prefer and why. Either is defensible if you write down what it measures.

#### `bm_cancel`

**Measures:** cancelling a resting order: hash map lookup, linear search in the level's list, list erase, possibly a map erase if the level empties, and the hash map erase.

**Parameters to vary:** **orders per level** matters most, because of the linear search. Also *where* in the level the cancelled order sits (front, middle, back): the front is cheapest. A realistic choice is random positions.

**Keeping state stable:** each iteration removes an order, so you'll run out. Prefill a batch, cancel through it, and when it's empty, pause, refill, and resume. As above, pause per batch, not per order.

#### `bm_match_sweep`

**Measures:** an incoming order that trades. The interesting variable is **how many levels it sweeps** (1, 5, 20, ...) and how many resting orders it fills along the way. Each fill emits events, removes the resting order, and possibly removes the level.

**Parameters to vary:** number of levels swept, and orders per level.

**Keeping state stable:** a sweep destroys the levels it consumes, so they have to be rebuilt before the next iteration. That rebuild is usually *more* expensive than the sweep itself, so it must happen outside the timed region. That makes this benchmark the one where pausing is most tempting. Think about how to batch it, or accept the pause overhead and measure that overhead separately so you can account for it (e.g. a benchmark whose body is only `PauseTiming(); ResumeTiming();`).

#### `bm_mixed_workload`

**Measures:** realistic traffic from the item 5 generator, i.e. the number that best represents "how fast is the book?".

**How:** generate the stream once (outside timing), prefill the book with the start of it, then replay requests in the loop. Report `state.SetItemsProcessed(...)` so you get **requests per second**. If the stream runs out before the benchmark is done, either make it long enough or wrap around, and keep the book in steady state so wrapping doesn't distort anything.

**Vary:** the operation mix (e.g. cancel-heavy vs trade-heavy) and the book depth.

---

### 7. Per-operation latency histogram

- [ ] Per-operation latency histogram (custom harness or Benchmark counters)

Google Benchmark reports the **average** per iteration (item 2). Item 1 explains why that isn't enough. This item gets you **percentiles**: time each operation individually, keep all the timings, then summarize them.

**Basic approach:**

1. Before the loop, allocate a `std::vector` big enough for every timing (`reserve`), so recording a sample never allocates.
2. For each operation: read the clock, call `submit`, read the clock again, store the difference.
3. Afterwards, sort the samples and read p50, p90, p99, p99.9 and max.
4. Report them, either printed, or as Google Benchmark counters (`state.counters["p99_ns"] = ...`) so they appear as extra columns next to the normal results.

Do this per operation type (add, cancel, match), because they have very different costs. A histogram that mixes them is hard to interpret.

**The hard part: the clock itself.** You're timing operations that take on the order of 100 ns. Reading the clock also takes time, and the clock has a limited resolution (the smallest step it can measure):

- `std::chrono::steady_clock` on Linux typically costs ~20–30 ns per read with nanosecond resolution.
- On Windows it is backed by `QueryPerformanceCounter`, which typically ticks at 10 MHz, which means **100 ns resolution**. Many of your operations will measure as 0 or 100 ns. That still gives you useful percentiles for the tail (anything in the microseconds), but not a fine picture of the fast operations.
- CPU cycle counters (`__rdtsc()` on x86, the virtual counter register on ARM64) are cheaper and finer, but come with their own caveats (converting cycles to time, CPU migration). They're worth reading about, but not required.

**Measure the clock.** Time an empty operation (two clock reads back to back) the same way, and report its percentiles too. That's the overhead included in every one of your samples. If it's a large fraction of your operation's time, say so next to the results.

**Storage format.** Storing every sample and sorting is simplest and exact. The alternative real systems use is a **histogram with logarithmic buckets** (e.g. HdrHistogram): a fixed array of counters where bucket *i* covers a range of latencies, so memory doesn't grow with the number of samples. For Phase 4, store-and-sort is fine.

**Repeat runs.** Tail percentiles are noisy, because p99.9 of 100,000 samples rests on only 100 values. Run several times and look at how much p99.9 moves before trusting it.

---

### 8. Recording the baseline

- [ ] Record baseline numbers + machine/compiler in `docs/`

The baseline is only useful if Phase 5 results can be compared with it fairly. Record it in a new file, e.g. `docs/baseline.md`, with enough detail that you (or someone else) could reproduce it.

**What to record:**

- **Code:** the commit hash the numbers came from.
- **Machine:** CPU model, number of cores, RAM, and whether it was on battery or plugged in (laptops throttle on battery).
- **OS:** name and version.
- **Compiler:** name and exact version (`clang++ --version`, or the MSVC version), build type (Release), and the CMake preset used.
- **Command:** the exact command line, including flags such as `--benchmark_repetitions`.
- **Google Benchmark's header:** CPU count, clock speed, cache sizes, and any warnings it printed.
- **Results:** a table per benchmark and size: mean time, and from item 7 the p50 / p99 / p99.9. Keep the JSON output file too (e.g. in `docs/baseline/`) so later runs can be compared with `compare.py`.
- **Noise:** the CV or standard deviation from repetitions, so a later 3% "improvement" can be compared with 5% run-to-run noise.

**Getting stable numbers:**

- Plug the laptop in and use a high-performance power mode.
- Close other programs, especially browsers and anything that syncs files.
- Run each benchmark several times (`--benchmark_repetitions`), and compare medians rather than single runs.
- Run the Phase 5 comparisons on **the same machine, compiler and settings**. Numbers from different machines can't be compared.

**Paths, from the CMake presets:**

```sh
# Ninja + Clang
cmake --workflow --preset test
./build/release/bench/tpz_bench --benchmark_repetitions=10 --benchmark_out=baseline.json --benchmark_out_format=json

# MSVC (multi-config generator puts the exe in a Release/ subfolder)
./build/msvc/bench/Release/tpz_bench.exe ...
```

Finally, tick off Phase 4 in [`docs/roadmap.md`](../docs/roadmap.md), and note anything that surprised you. Item 3's "check yourself" predictions are a good place to start.
