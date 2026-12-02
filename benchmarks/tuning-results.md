# QtLinq standalone tuning

Release MSVC 19.51.36260, C++17, `/O2 /DNDEBUG /MD`, on Windows with an Intel Core i5-9400F. The benchmark pinned its thread to one logical processor and ran while the application builds were paused. It used the same deterministic input for all implementations and shuffled the baseline-first and candidate-first order across 24 balanced pairs per seed, with three seeds per Qt version. Each pair timed repeated calls to both implementations. Timings are medians in microseconds per call, and reductions are medians of the 72 paired percentages. Negative reductions indicate increased time. Each case compared its full result before timing.

## Compared with the original lazy implementation

| Workload | Items | Qt 5.15.19 before → after (µs) | Reduction | Qt 6.11.0 before → after (µs) | Reduction |
|---|---:|---:|---:|---:|---:|
| `distinct()`, dense random integers | 32,768 | 92.07 → 78.37 | 14.14% | 125.66 → 72.37 | 42.65% |
| `distinct()`, equal integers | 32,768 | 36.01 → 9.59 | 73.49% | 86.86 → 9.19 | 89.18% |
| `for_each()`, owning articles | 4,096 | 10.55 → 8.88 | 15.83% | 6.38 → 6.06 | 5.38% |
| `for_each()`, integers | 32,768 | 12.00 → 10.34 | 13.46% | 11.36 → 9.91 | 15.01% |
| `max()`, article title projected by `const QString&` | 4,096 | 31.21 → 31.33 | −0.15% | 57.89 → 35.29 | 39.09% |
| `min()`, article title projected by `const QString&` | 4,096 | 31.13 → 31.08 | −0.02% | 57.01 → 35.30 | 37.76% |
| `max()`, article body projected by `const std::string&` | 4,096 | 33.22 → 30.43 | 9.04% | 27.71 → 24.18 | 13.06% |
| `max()`, integer inputs projected to `const QString&` | 32,768 | 379.86 → 371.43 | 1.13% | 526.65 → 339.67 | 35.36% |

The article owns both its `QString` title and its `std::string` body. The Qt 6 article `for_each()` gain varied from 4.3% to 9.6% across seeds. The Qt 5 `QString` path retained its original comparison after a view-based trial slowed it down. The eager-shaped optional-assignment trial changed `QString` max timing by −0.86% on Qt 5 and 1.02% on Qt 6.

## Control workloads

| Workload | Items | Qt 5.15.19 before → after (µs) | Reduction | Qt 6.11.0 before → after (µs) | Reduction |
|---|---:|---:|---:|---:|---:|
| `distinct()`, short dense integer list | 128 | 1.229 → 1.440 | −17.03% | 0.997 → 0.996 | 0.25% |
| `distinct()`, sparse integers | 32,768 | 101.04 → 103.36 | −3.04% | 140.02 → 113.91 | 19.50% |
| `distinct()`, late integer outliers | 32,768 | 247.81 → 234.74 | 4.92% | 277.45 → 229.84 | 17.28% |
| `distinct()`, wide unsigned 64-bit keys | 32,768 | 978.37 → 973.65 | 1.45% | 1,013.65 → 959.37 | 5.26% |
| `distinct()`, owning articles | 4,096 | 1,423.00 → 1,470.00 | −2.83% | 1,194.55 → 1,167.25 | 1.10% |
| `for_each()`, article pointers | 4,096 | 5.51 → 5.49 | −0.14% | 3.74 → 3.74 | −0.38% |
| `sum()`, integers | 32,768 | 11.65 → 11.57 | 0.01% | 11.23 → 11.54 | −0.30% |
| `aggregate()`, owning articles | 4,096 | 5.41 → 5.44 | −0.60% | 2.50 → 2.52 | −0.08% |
| `max()`, article title projected by value | 4,096 | 67.19 → 67.19 | −0.02% | 88.78 → 88.68 | −0.13% |
| `max()`, integer projection | 32,768 | 27.01 → 26.92 | −0.71% | 17.65 → 17.41 | 1.18% |

The short Qt 5 `distinct()` case cost an extra 0.21 µs in the final build. Two earlier candidate builds measured a 2–3% slowdown on that input. Large integer inputs use the bitmap collector only when materializing a concrete list. Chained `distinct()` uses the streaming visitor. `sum()` and `aggregate()` retain their original visitor path.

## Compared with the eager implementation

| Workload | Qt 5.15.19 eager → tuned (µs) | Reduction | Qt 6.11.0 eager → tuned (µs) | Reduction |
|---|---:|---:|---:|---:|
| `distinct()`, dense random integers | 106.12 → 79.18 | 25.54% | 91.16 → 73.39 | 19.92% |
| `distinct()`, short dense integer list | 12.68 → 1.44 | 88.52% | 13.28 → 1.00 | 91.97% |
| `distinct()`, owning articles | 1,258.95 → 1,709.41 | −28.55% | 864.18 → 1,125.12 | −29.94% |
| `for_each()`, owning articles | 8.88 → 8.99 | −0.96% | 5.74 → 5.89 | −1.81% |
| `for_each()`, integers | 8.14 → 11.78 | −40.81% | 5.68 → 10.21 | −72.95% |
| `sum()`, integers | 8.35 → 11.47 | −36.29% | 5.21 → 11.09 | −112.73% |
| `max()`, article title projected by `const QString&` | 32.14 → 31.60 | 1.46% | 51.52 → 35.06 | 31.31% |
| `max()`, article body projected by `const std::string&` | 30.61 → 30.20 | 1.28% | 24.91 → 24.34 | 2.31% |

Both Qt harnesses also checked first-occurrence order for signed, unsigned, narrow and boundary keys, distinct traversal stopping at `take(2)`, `for_each()` order and exception propagation, empty traversal, and selectors that return references to reused mutable `QString` storage. The library regression test covers owned winning keys from both `QString` and `std::string` selectors.

The tuned benchmark snapshots had SHA-256 `C35A8718B07CF3EA55DFF57D9F116F56FD1F4CD2303C6C22D204AD83F1EF924D` for `qtlinq.h`, `B925EEA4C74AA05223CA6002229C0A697B76AF2FEBE4BC2912EBF5303003157D` for `detail/buffered.h`, and `56B09E8B686E146FFE09083221CA2DFC98BD48B5EC03E6255AF85C0530FDD9BD` for `detail/materialize.h`. The original lazy and eager entry headers were `0CDE7EA049B1EB7CEAAB73B0CA10D9C271A6A4837196B67DF68EFE9F24457668` and `275802A3BF6A9FA44B8CE1707B4E1974DE0A585C5A1B3DC98B3EA0F1DE527B53`, respectively.
