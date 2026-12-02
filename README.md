# qtlinq — LINQ for Qt (Header‑Only, C++17)

![License](https://img.shields.io/badge/License-GPL-blue.svg)
![C++](https://img.shields.io/badge/C%2B%2B-17-orange.svg)

A **header-only LINQ-style query library for Qt** with a fluent C++17 API for `QList<T>`. Queries evaluate on demand. Streaming stages pass items directly to the next stage, and operations such as `take()`, `any()`, and `first()` stop upstream work once they have a result.

## ✨ Features

- **Header-only**, one public include
- **Qt-friendly (`QList<T>`)**  
- **C++17 compatible**  
- **LINQ-like fluent API**  
- **Stable sorting and first-occurrence deduplication**
- **Automatic multi-strategy `distinct()`**  
- **Polymorphic filtering (`ofType<T>()`)**  
- **Range-based iteration**  
- **Optional-safe first element APIs**  
- **QtTest unit tests**  
- **Benchmark suite with huge datasets**

## 🚀 Quick Example

```cpp
#include <qtlinq/qtlinq.h>

QList<int> xs{1,2,3,4,5,6};

auto result =
    qlinq::from(xs)
        .where([](int x){ return x % 2 == 0; })
        .select([](int x){ return x * 10; })
        .toList();
// → { 20, 40, 60 }
```

## 📚 API Summary

### Querying
- `where(pred)`
- `whereTake(pred, n)`
- `select(func)`
- `selectMany(func)`
- `flatten()`
- `take(n)`
- `skip(n)`
- `reverse()`
- `distinct()` / `distinctBy(key)`

### Ordering
- `orderBy(key)`
- `orderByDescending(key)`

### First elements
- `first()`
- `first(pred)`
- `firstOrDefault()`
- `firstOrDefault(pred)`

### Aggregation
- `any(pred)`
- `all(pred)`
- `count()` / `count(value)`
- `size()` / `isEmpty()`
- `indexOf(pred)`
- `min()` / `max()`
- `min(selector)` / `max(selector)`
- `minBy(selector)` / `maxBy(selector)`
- `sum(selector)`
- `aggregate(seed, func)`
- `for_each(func)`
- `groupBy(key)`
- `toList()`

### Polymorphic type filtering
- `ofType<U>()`

## Evaluation and lifetimes

- `from()` owns the input `QList`. Qt shares the storage of a copied list. QtLinq moves temporary lists into the query. Pointees and objects captured by reference need to stay alive until evaluation finishes.
- Terminal calls evaluate a chain from the start until the query has a materialized iterator cache. Each traversal gets its own copy of a copyable callback. Copies of a query share its move-only callbacks and their state.
- Callbacks run in stage order for each item. Exceptions surface during evaluation. `whereTake()` limits the number of matches, and `selectMany()` can stream from a nested QtLinq query.
- `orderBy()` and `orderByDescending()` collect their input when traversed and preserve the order of tied values. A small `take()` directly after ordering uses a stable partial sort. `reverse()` walks an existing list backwards and buffers streamed input.
- `begin()` and `end()` expose native `QList` iterators. The first iterator request materializes a chain for that query. Changes made through mutable iterators are visible to later calls on the query.
- Use `auto` to retain the chain's concrete type and let the compiler inline its stages. An explicit `qlinq::Query<T>` variable can hold a chain through a type-erased plan and still evaluates on demand. Templates that deduce QtLinq chains can accept `qlinq::Query<T, Plan>`.

## 🛠 Installation (CMake)

Keep the full `include/qtlinq` directory when vendoring QtLinq. The public header `<qtlinq/qtlinq.h>` includes two internal headers from `detail/`.

```cmake
target_include_directories(your_target PRIVATE path/to/qtlinq/include)
```

## Tests and benchmarks

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=path/to/Qt
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Benchmarks on Qt 5 and Qt 6 place QtLinq on par overall with similar C++ LINQ libraries across scalar and owning-record workloads.

The comparison harness measures QtLinq alongside its pinned eager implementation, cdervis/linq, qb-linq, and boolinq. Enable it with `QTLINQ_BUILD_BENCHMARKS=ON` and set `QTLINQ_BENCH_UPSTREAM` to the directory containing the pinned peer checkouts. Build in Release mode and run `python benchmarks/compare.py --help` for the runner options. [Benchmark instructions](benchmarks) · [Qt 5 and Qt 6 results](benchmarks/results.md)

## 🤝 Contributing

Pull requests and issues are welcome.  
Open an issue before large changes.

## 📄 License

Project uses GPLv3 License.
