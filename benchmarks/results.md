# Lazy QtLinq performance comparison

Windows 10 x64, Intel Core i5-9400F, MSVC 19.51.36260, /O2 /Ob2 /DNDEBUG. C++17 Release builds.

Times are medians per call. Bold marks the lowest observed median in a row. The eager-to-lazy ratio
uses the median of within-block ratios. Values above 1 indicate lower time for lazy QtLinq.

Each workload used 90 interleaved timing blocks across three processes per Qt version. Each process
placed every implementation in each run position equally often. The Windows runner pins the timing thread.

Every implementation in a row receives the same logical input and must produce the same complete result. Timed
calls include source setup, evaluation, and materialization to `QList` or `QHash<int, QList<T>>` where
applicable. The comparison uses pure callbacks. Owning records contain a `QString` and a heap-backed
`std::string`. Sorting uses unique ranks and grouping uses 16 keys. The additional QtLinq rows
cover operations with different peer interfaces or return conventions.

cdervis/linq uses its native Qt materializer except in bounded-sink rows. qb-linq and boolinq append
into `QList`. The direct flatten rows let QtLinq accept the nested list as-is, with peer adapters
using prebuilt references to the same groups. If the first trivial-record filter needs 33 predicates
to find 16 matches, the correctness log records how many predicates each pipeline actually evaluates.

Eager header SHA-256 `275802a3bf6a9fa44b8ce1707b4e1974de0a585c5a1b3dc98b3ea0f1de527b53`.
Lazy header `detail/buffered.h` SHA-256 `b925eea4c74aa05223ca6002229c0a697b76af2febe4bc2912ebf5303003157d`.
Lazy header `detail/materialize.h` SHA-256 `56b09e8b686e146ffe09083221ca2dfc98bd48b5ec03e6255af85c0530fdd9bd`.
Lazy header `qtlinq.h` SHA-256 `c35a8718b07cf3ea55dff57d9f116f56fd1f4cd2303c6c22d204ad83f1ef924d`.

- [cdervis/linq 8ddcaea](https://github.com/cdervis/linq/tree/8ddcaea9901061836db3473ca38d8db5f12f468c)
- [qb-linq 68119cb](https://github.com/isndev/qb-linq/tree/68119cbcb304639693ebc803432010905f5228c6)
- [boolinq 2f0e648](https://github.com/k06a/boolinq/tree/2f0e6485ed7c42cf14a6289c04df1fcace354aac)

## Qt 6.11.0, MSVC 195136260

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter 128 ints | 254.44 ns | 253.95 ns | 317.81 ns | **245.19 ns** | 4.49 µs | 0.99× |
| Filter 32,768 ints | 149.06 µs | **143.44 µs** | 277.86 µs | 156.41 µs | 365.82 µs | 1.04× |
| Project 32,768 doubles | **18.45 µs** | 19.01 µs | 81.65 µs | 79.28 µs | 148.23 µs | 1.00× |
| Sum 32,768 doubles | **35.15 µs** | 35.35 µs | 35.23 µs | 35.22 µs | 97.87 µs | 0.99× |
| Filter 32,768 trivial records | **150.08 µs** | 169.45 µs | 301.37 µs | 173.13 µs | 400.70 µs | 0.96× |
| Filter 4,096 owning records | 218.69 µs | 226.29 µs | 246.43 µs | **218.38 µs** | 1.18 ms | 0.97× |
| Filter → project → take 16, ints | 161.48 µs | 223.10 ns | 120.54 µs | **143.67 ns** | 4.75 µs | 717.72× |
| Filter → project → take 16, trivial records | 158.32 µs | 221.95 ns | 126.12 µs | **139.88 ns** | 4.66 µs | 711.16× |
| Filter → project → take 16, owning records | 4.58 ms | 217.37 ns | 177.77 µs | **137.55 ns** | 13.06 µs | 20003.57× |
| Filter → project → take 16, trivial records, bounded sink | 158.83 µs | 221.86 ns | 143.11 ns | **140.12 ns** | 4.67 µs | 710.32× |
| Any, first trivial record matches | 13.06 ns | 13.58 ns | **2.33 ns** | 2.84 ns | 17.23 ns | 0.96× |
| Any, last trivial record matches | **17.31 µs** | 17.93 µs | 17.43 µs | 17.47 µs | 89.07 µs | 0.97× |
| Any, 4,096 owning records, miss | 3.15 µs | 3.11 µs | 3.08 µs | **3.06 µs** | 428.85 µs | 1.02× |
| Flatten 512 groups of ints | **6.31 µs** | 6.38 µs | 18.95 µs | 60.97 µs | 1.60 ms | 0.99× |
| Flatten 512 groups of owning records | 856.25 µs | 879.60 µs | **531.30 µs** | 1.44 ms | 2.93 ms | 0.99× |
| Sort 32,768 trivial records | **622.85 µs** | 668.17 µs | 1.27 ms | 859.00 µs | 2.52 ms | 0.94× |
| Sort 4,096 owning records | **729.12 µs** | 759.52 µs | 2.19 ms | 1.28 ms | 4.71 ms | 0.93× |
| Distinct 32,768 ints | 89.23 µs | **67.27 µs** | 1.00 ms | 695.40 µs | 914.95 µs | 1.33× |
| Distinct by key, 4,096 owning records | 326.28 µs | **299.94 µs** | 592.23 µs | 581.73 µs | 834.05 µs | 1.03× |
| Group 4,096 trivial records | **31.41 µs** | 34.88 µs | 132.91 µs | 72.57 µs | 472.57 µs | 0.91× |
| Group 4,096 owning records | **769.10 µs** | 799.45 µs | 1.78 ms | 1.10 ms | 25.10 ms | 0.98× |
| `whereTake()` → project, 32,768 ints | 204.20 ns | 220.53 ns | **142.16 ns** | 143.31 ns | 4.59 µs | 0.93× |
| `whereTake()` → project, 32,768 trivial records | 203.82 ns | 220.47 ns | 143.19 ns | **140.13 ns** | 4.62 µs | 0.93× |
| `whereTake()` → project, 32,768 owning records | 2.00 µs | 214.54 ns | 142.67 ns | **139.31 ns** | 12.98 µs | 9.23× |
| Direct `any()`, first trivial record matches | 2.58 ns | 2.58 ns | **2.09 ns** | 2.37 ns | 17.20 ns | 1.00× |
| Direct `flatten()`, 512 groups of ints | 4.84 µs | **4.83 µs** | 18.48 µs | 61.07 µs | 1.59 ms | 1.00× |
| Direct `flatten()`, 512 groups of owning records | 491.28 µs | **490.77 µs** | 516.30 µs | 1.21 ms | 2.69 ms | 1.00× |

### Multi-stage chains

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter → project → filter → skip 8 → take 16, ints | 201.00 µs | 644.28 ns | 529.14 ns | **385.22 ns** | 8.89 µs | 313.74× |
| Filter → project → filter → skip 8 → take 16, owning records | 6.25 ms | **769.05 ns** | 870.28 ns | 803.35 ns | 23.50 µs | 7729.41× |
| Filter → project → filter, all ints | 199.01 µs | 186.78 µs | 314.24 µs | **153.57 µs** | 434.75 µs | 1.07× |
| Filter → project → filter, all owning records | 353.43 µs | **44.13 µs** | 82.67 µs | 45.63 µs | 1.18 ms | 7.29× |
| Filter → project → filter → sum, ints | 199.89 µs | 153.63 µs | 147.73 µs | **146.91 µs** | 431.58 µs | 1.31× |
| Filter → sort → take 64 → project, trivial records | 887.30 µs | **221.06 µs** | 2.10 ms | 885.25 µs | 1.58 ms | 3.85× |
| Filter → sort → take 64 → project, owning records | 697.75 µs | **281.48 µs** | 1.19 ms | 674.00 µs | 3.95 ms | 2.36× |
| Flatten → filter → take 16, ints | 22.32 µs | 223.40 ns | **196.12 ns** | 1.40 µs | 29.57 µs | 98.07× |
| Flatten → filter → take 16, owning records | 1.10 ms | 1.54 µs | **1.44 µs** | 6.12 µs | 44.02 µs | 692.24× |

### Additional QtLinq operations

| Workload | Eager QtLinq | Lazy QtLinq | Eager ÷ lazy |
|---|---:|---:|---:|
| All, no early stop, 32,768 ints | **10.46 µs** | 10.54 µs | 1.00× |
| Count occurrences of one value, 32,768 ints | 2.44 µs | **2.30 µs** | 1.00× |
| Filter → project → filter → count, 4,096 owning records | 353.42 µs | **39.46 µs** | 8.94× |
| Find index of an owning record midway through 4,096 | 2.12 µs | **1.64 µs** | 1.33× |
| First match, owning record at index 64 | **115.83 ns** | 123.01 ns | 1.00× |
| First-or-default, no match in 4,096 owning records | **3.18 µs** | 3.33 µs | 0.97× |
| Minimum of 32,768 ints | 3.99 µs | **3.94 µs** | 1.01× |
| Maximum projected title, 4,096 owning records | 46.68 µs | **32.90 µs** | 1.41× |
| Owning record with the minimum key, 4,096 records | **3.94 µs** | 3.97 µs | 1.00× |
| Owning record with the maximum key, 4,096 records | 4.18 µs | **4.14 µs** | 1.02× |
| Filter → aggregate, 32,768 ints | 154.85 µs | **126.84 µs** | 1.22× |
| For each, 4,096 owning records | **6.55 µs** | 7.03 µs | 0.93× |
| Reverse 4,096 owning records | 434.35 µs | **424.70 µs** | 0.98× |
| Take 1,024 of 32,768 ints | **156.76 ns** | 173.19 ns | 0.90× |
| Skip 1,024 of 32,768 ints | **3.59 µs** | 3.64 µs | 0.99× |
| Take 1,024 of 4,096 owning records | **86.56 µs** | 88.06 µs | 1.00× |
| Skip 1,024 of 4,096 owning records | **282.17 µs** | 291.19 µs | 0.99× |
| Filter by derived type, 4,097 pointers | **42.37 µs** | 43.39 µs | 1.00× |

## Qt 5.15.19, MSVC 195136260

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter 128 ints | 478.76 ns | 483.37 ns | 543.14 ns | **449.20 ns** | 4.67 µs | 0.99× |
| Filter 32,768 ints | 198.33 µs | **197.63 µs** | 315.94 µs | 201.13 µs | 386.03 µs | 0.98× |
| Project 32,768 doubles | 26.90 µs | **26.66 µs** | 133.51 µs | 130.18 µs | 206.60 µs | 1.00× |
| Sum 32,768 doubles | 34.80 µs | 35.27 µs | 34.76 µs | **34.59 µs** | 91.39 µs | 0.99× |
| Filter 32,768 trivial records | **1.29 ms** | 1.29 ms | 1.54 ms | 1.29 ms | 1.65 ms | 0.99× |
| Filter 4,096 owning records | **371.44 µs** | 382.22 µs | 402.85 µs | 376.75 µs | 1.56 ms | 1.00× |
| Filter → project → take 16, ints | 223.60 µs | 305.77 ns | 123.40 µs | **187.53 ns** | 4.74 µs | 710.11× |
| Filter → project → take 16, trivial records | 1.46 ms | 308.81 ns | 177.23 µs | **188.19 ns** | 4.75 µs | 4666.56× |
| Filter → project → take 16, owning records | 6.87 ms | 305.01 ns | 265.75 µs | **192.34 ns** | 12.77 µs | 21386.53× |
| Filter → project → take 16, trivial records, bounded sink | 1.44 ms | 303.91 ns | 194.19 ns | **189.53 ns** | 4.69 µs | 4690.22× |
| Any, first trivial record matches | 17.98 ns | 16.96 ns | 4.85 ns | **4.83 ns** | 21.81 ns | 1.06× |
| Any, last trivial record matches | **23.60 µs** | 23.77 µs | **23.60 µs** | 23.69 µs | 119.58 µs | 1.00× |
| Any, 4,096 owning records, miss | **3.91 µs** | 4.00 µs | 3.98 µs | 3.93 µs | 526.93 µs | 0.98× |
| Flatten 512 groups of ints | 10.72 µs | **10.58 µs** | 30.49 µs | 74.32 µs | 1.58 ms | 1.02× |
| Flatten 512 groups of owning records | 1.02 ms | **982.75 µs** | 1.01 ms | 1.73 ms | 3.25 ms | 1.01× |
| Sort 32,768 trivial records | 3.27 ms | 3.28 ms | 3.58 ms | **3.18 ms** | 5.34 ms | 1.00× |
| Sort 4,096 owning records | **1.44 ms** | 1.48 ms | 2.37 ms | 2.29 ms | 5.35 ms | 1.01× |
| Distinct 32,768 ints | 107.75 µs | **80.40 µs** | 1.01 ms | 666.88 µs | 890.10 µs | 1.35× |
| Distinct by key, 4,096 owning records | **611.90 µs** | 615.52 µs | 819.90 µs | 859.00 µs | 1.39 ms | 0.98× |
| Group 4,096 trivial records | 261.14 µs | **260.80 µs** | 380.16 µs | 313.81 µs | 778.90 µs | 1.00× |
| Group 4,096 owning records | **1.09 ms** | 1.15 ms | 2.14 ms | 2.17 ms | 23.61 ms | 0.95× |
| `whereTake()` → project, 32,768 ints | 318.66 ns | 305.08 ns | 196.21 ns | **188.98 ns** | 4.72 µs | 1.03× |
| `whereTake()` → project, 32,768 trivial records | 1.18 µs | 309.86 ns | 193.93 ns | **189.55 ns** | 4.73 µs | 3.88× |
| `whereTake()` → project, 32,768 owning records | 2.48 µs | 300.97 ns | 196.29 ns | **189.74 ns** | 12.80 µs | 8.17× |
| Direct `any()`, first trivial record matches | **4.67 ns** | 4.69 ns | 4.69 ns | 4.68 ns | 22.15 ns | 1.00× |
| Direct `flatten()`, 512 groups of ints | **9.34 µs** | 10.25 µs | 30.34 µs | 74.34 µs | 1.57 ms | 0.91× |
| Direct `flatten()`, 512 groups of owning records | **944.65 µs** | 968.60 µs | 952.85 µs | 1.71 ms | 3.28 ms | 0.96× |

### Multi-stage chains

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter → project → filter → skip 8 → take 16, ints | 264.45 µs | 732.62 ns | 573.75 ns | **451.90 ns** | 8.90 µs | 361.57× |
| Filter → project → filter → skip 8 → take 16, owning records | 7.61 ms | **897.07 ns** | 1.07 µs | 1.07 µs | 23.65 µs | 8318.91× |
| Filter → project → filter, all ints | 259.52 µs | 186.92 µs | 319.20 µs | **166.38 µs** | 437.13 µs | 1.38× |
| Filter → project → filter, all owning records | 491.32 µs | **48.77 µs** | 89.17 µs | 52.86 µs | 1.23 ms | 9.35× |
| Filter → project → filter → sum, ints | 259.32 µs | 151.67 µs | 150.69 µs | **149.19 µs** | 432.27 µs | 1.71× |
| Filter → sort → take 64 → project, trivial records | 3.17 ms | 1.40 ms | 2.33 ms | **934.45 µs** | 1.60 ms | 2.24× |
| Filter → sort → take 64 → project, owning records | 1.08 ms | **463.57 µs** | 1.01 ms | 554.57 µs | 3.43 ms | 2.39× |
| Flatten → filter → take 16, ints | 35.70 µs | 324.97 ns | **243.82 ns** | 1.48 µs | 28.50 µs | 107.97× |
| Flatten → filter → take 16, owning records | 1.58 ms | 2.46 µs | **2.33 µs** | 8.47 µs | 45.61 µs | 609.91× |

### Additional QtLinq operations

| Workload | Eager QtLinq | Lazy QtLinq | Eager ÷ lazy |
|---|---:|---:|---:|
| All, no early stop, 32,768 ints | 10.60 µs | **10.50 µs** | 1.01× |
| Count occurrences of one value, 32,768 ints | **18.54 µs** | 18.56 µs | 1.00× |
| Filter → project → filter → count, 4,096 owning records | 500.28 µs | **35.08 µs** | 13.97× |
| Find index of an owning record midway through 4,096 | 6.56 µs | **3.08 µs** | 2.09× |
| First match, owning record at index 64 | **116.81 ns** | 117.84 ns | 0.99× |
| First-or-default, no match in 4,096 owning records | **3.93 µs** | 3.93 µs | 1.00× |
| Minimum of 32,768 ints | 18.26 µs | **18.09 µs** | 1.01× |
| Maximum projected title, 4,096 owning records | 31.96 µs | **31.90 µs** | 1.01× |
| Owning record with the minimum key, 4,096 records | **5.07 µs** | 5.08 µs | 1.00× |
| Owning record with the maximum key, 4,096 records | **4.96 µs** | 5.17 µs | 0.99× |
| Filter → aggregate, 32,768 ints | 207.97 µs | **124.43 µs** | 1.65× |
| For each, 4,096 owning records | **8.94 µs** | 8.98 µs | 1.00× |
| Reverse 4,096 owning records | 851.85 µs | **845.42 µs** | 0.99× |
| Take 1,024 of 32,768 ints | **271.83 ns** | 288.88 ns | 0.95× |
| Skip 1,024 of 32,768 ints | **7.88 µs** | 7.91 µs | 1.00× |
| Take 1,024 of 4,096 owning records | 140.00 µs | **139.88 µs** | 1.00× |
| Skip 1,024 of 4,096 owning records | **530.80 µs** | 532.74 µs | 1.01× |
| Filter by derived type, 4,097 pointers | **46.63 µs** | 47.03 µs | 1.00× |

