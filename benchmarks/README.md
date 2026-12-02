# QtLinq benchmarks

The comparison benchmarks the current QtLinq headers against the eager implementation used before the lazy migration and three other C++ LINQ libraries. The eager reference has SHA-256 `275802a3bf6a9fa44b8ce1707b4e1974de0a585c5a1b3dc98b3ea0f1de527b53`. [Pinned eager header](reference/eager_qtlinq.h)

The comparison reports record the build environment, header fingerprints, and timings for both Qt versions. [Current results](results.md) · [Results before tuning](results-before-tuning.md)

The standalone tuning report records paired measurements for `distinct()`, `for_each()`, and projected extrema, including scalar and owning-record controls. [Standalone tuning results](tuning-results.md)

## Reproduce the comparison

Use a C++17 compiler, CMake, Python 3, and Qt 5 or Qt 6. Check out the following commits under a common directory and use the exact checkout directory names.

| Directory | Source revision |
| --- | --- |
| `cdervis-linq` | [cdervis/linq `8ddcaea`](https://github.com/cdervis/linq/tree/8ddcaea9901061836db3473ca38d8db5f12f468c) |
| `qb-linq` | [isndev/qb-linq `68119cb`](https://github.com/isndev/qb-linq/tree/68119cbcb304639693ebc803432010905f5228c6) |
| `boolinq` | [k06a/boolinq `2f0e648`](https://github.com/k06a/boolinq/tree/2f0e6485ed7c42cf14a6289c04df1fcace354aac) |

From the QtLinq root, configure and build one Release executable for each Qt installation you want to measure. Set `QT_DIR` to the directory containing the corresponding `Qt5Config.cmake` or `Qt6Config.cmake` to choose between Qt installations.

```sh
cmake -S benchmarks -B build/bench-qt5 -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="path/to/qt5" -DQT_DIR="path/to/qt5/lib/cmake/Qt5" -DQTLINQ_BENCH_UPSTREAM="path/to/checkouts"
cmake --build build/bench-qt5 --config Release
cmake -S benchmarks -B build/bench-qt6 -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="path/to/qt6" -DQT_DIR="path/to/qt6/lib/cmake/Qt6" -DQTLINQ_BENCH_UPSTREAM="path/to/checkouts"
cmake --build build/bench-qt6 --config Release
```

Run the comparison with the executable paths produced by your CMake generator. Supply either or both Qt versions. On Windows, pass `--qt5-bin` and `--qt6-bin` with the respective Qt DLL directories when needed.

```sh
python benchmarks/compare.py --qt5 "path/to/qt5-executable" --qt6 "path/to/qt6-executable" --output build/benchmark-results --environment "platform, CPU, compiler and flags"
```

The script checks every workload for matching results before it times the implementations. It writes the correctness logs, raw timings, and `comparison-results.md` to the output directory.
