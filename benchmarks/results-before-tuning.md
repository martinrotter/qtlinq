# Lazy QtLinq performance comparison

Windows x64, Intel Core i5-9400F, MSVC 19.51.36260, /O2 /DNDEBUG. C++17 Release builds.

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
Lazy header `detail/buffered.h` SHA-256 `939a70380354cd33477d9243fdd89dd4942086ed46de6093588c0531394feeb5`.
Lazy header `detail/materialize.h` SHA-256 `56b09e8b686e146ffe09083221ca2dfc98bd48b5ec03e6255af85c0530fdd9bd`.
Lazy header `qtlinq.h` SHA-256 `0cde7ea049b1eb7ceaab73b0ca10d9c271a6a4837196b67df68efe9f24457668`.

- [cdervis/linq 8ddcaea](https://github.com/cdervis/linq/tree/8ddcaea9901061836db3473ca38d8db5f12f468c)
- [qb-linq 68119cb](https://github.com/isndev/qb-linq/tree/68119cbcb304639693ebc803432010905f5228c6)
- [boolinq 2f0e648](https://github.com/k06a/boolinq/tree/2f0e6485ed7c42cf14a6289c04df1fcace354aac)

## Qt 6.11.0, MSVC 195136260

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter 128 ints | 283.49 ns | 296.06 ns | 326.57 ns | **250.45 ns** | 4.14 µs | 0.95× |
| Filter 32,768 ints | **151.62 µs** | 159.91 µs | 280.38 µs | 152.08 µs | 332.29 µs | 0.95× |
| Project 32,768 doubles | **17.62 µs** | 17.63 µs | 77.23 µs | 77.28 µs | 138.25 µs | 1.00× |
| Sum 32,768 doubles | 34.22 µs | 34.24 µs | 34.25 µs | **34.20 µs** | 94.30 µs | 1.00× |
| Filter 32,768 trivial records | **151.51 µs** | 151.71 µs | 272.48 µs | 152.99 µs | 403.50 µs | 1.00× |
| Filter 4,096 owning records | 194.34 µs | 196.91 µs | 211.48 µs | **192.62 µs** | 1.03 ms | 1.02× |
| Filter → project → take 16, ints | 161.71 µs | 219.44 ns | 118.23 µs | **148.78 ns** | 4.38 µs | 732.42× |
| Filter → project → take 16, trivial records | 163.04 µs | 223.25 ns | 120.45 µs | **145.88 ns** | 4.40 µs | 729.74× |
| Filter → project → take 16, owning records | 3.93 ms | 220.66 ns | 150.98 µs | **144.79 ns** | 12.26 µs | 17067.27× |
| Filter → project → take 16, trivial records, bounded sink | 163.05 µs | 220.48 ns | 147.47 ns | **146.09 ns** | 4.37 µs | 738.91× |
| Any, first trivial record matches | 13.74 ns | 13.77 ns | **2.32 ns** | 2.43 ns | 17.36 ns | 1.00× |
| Any, last trivial record matches | 16.56 µs | 17.23 µs | 16.50 µs | **16.44 µs** | 93.86 µs | 0.96× |
| Any, 4,096 owning records, miss | 2.82 µs | 2.83 µs | **2.81 µs** | 2.81 µs | 351.34 µs | 1.00× |
| Flatten 512 groups of ints | **7.65 µs** | 7.73 µs | 16.25 µs | 61.20 µs | 1.46 ms | 0.99× |
| Flatten 512 groups of owning records | 767.80 µs | 750.70 µs | **432.95 µs** | 1.20 ms | 2.49 ms | 1.01× |
| Sort 32,768 trivial records | **593.70 µs** | 614.98 µs | 1.21 ms | 816.80 µs | 2.42 ms | 0.97× |
| Sort 4,096 owning records | **630.72 µs** | 669.76 µs | 2.02 ms | 1.16 ms | 4.13 ms | 0.96× |
| Distinct 32,768 ints | **91.09 µs** | 113.52 µs | 968.25 µs | 637.17 µs | 843.65 µs | 0.80× |
| Distinct by key, 4,096 owning records | 257.93 µs | **247.89 µs** | 520.82 µs | 463.55 µs | 670.15 µs | 1.02× |
| Group 4,096 trivial records | **32.04 µs** | 34.86 µs | 125.87 µs | 67.83 µs | 462.35 µs | 0.92× |
| Group 4,096 owning records | **650.23 µs** | 654.25 µs | 1.35 ms | 899.20 µs | 16.43 ms | 0.98× |
| `whereTake()` → project, 32,768 ints | 245.48 ns | 219.00 ns | 148.61 ns | **147.98 ns** | 4.31 µs | 1.12× |
| `whereTake()` → project, 32,768 trivial records | 243.35 ns | 217.35 ns | 147.58 ns | **145.88 ns** | 4.36 µs | 1.12× |
| `whereTake()` → project, 32,768 owning records | 1.95 µs | 216.21 ns | 147.28 ns | **144.20 ns** | 11.91 µs | 9.02× |
| Direct `any()`, first trivial record matches | 2.83 ns | 2.83 ns | **2.32 ns** | 2.83 ns | 17.18 ns | 1.00× |
| Direct `flatten()`, 512 groups of ints | **6.47 µs** | 6.71 µs | 16.18 µs | 61.59 µs | 1.46 ms | 0.96× |
| Direct `flatten()`, 512 groups of owning records | **338.80 µs** | 341.10 µs | 364.95 µs | 1.01 ms | 2.30 ms | 1.00× |

### Multi-stage chains

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter → project → filter → skip 8 → take 16, ints | 205.62 µs | 608.93 ns | 525.08 ns | **394.33 ns** | 8.10 µs | 337.20× |
| Filter → project → filter → skip 8 → take 16, owning records | 4.18 ms | **760.94 ns** | 831.30 ns | 780.67 ns | 21.72 µs | 5475.30× |
| Filter → project → filter, all ints | 205.19 µs | 182.11 µs | 309.44 µs | **151.48 µs** | 403.88 µs | 1.13× |
| Filter → project → filter, all owning records | 291.41 µs | **42.83 µs** | 78.87 µs | 43.77 µs | 1.11 ms | 6.69× |
| Filter → project → filter → sum, ints | 206.43 µs | 152.12 µs | **150.00 µs** | 151.39 µs | 404.65 µs | 1.35× |
| Filter → sort → take 64 → project, trivial records | 762.48 µs | **214.33 µs** | 1.95 ms | 779.45 µs | 1.40 ms | 3.52× |
| Filter → sort → take 64 → project, owning records | 556.68 µs | **228.33 µs** | 900.25 µs | 509.47 µs | 3.06 ms | 2.43× |
| Flatten → filter → take 16, ints | 23.08 µs | 225.33 ns | **187.67 ns** | 1.42 µs | 26.77 µs | 102.19× |
| Flatten → filter → take 16, owning records | 736.42 µs | 1.47 µs | **1.38 µs** | 5.86 µs | 39.62 µs | 507.12× |

### Additional QtLinq operations

| Workload | Eager QtLinq | Lazy QtLinq | Eager ÷ lazy |
|---|---:|---:|---:|
| All, no early stop, 32,768 ints | **9.54 µs** | 9.57 µs | 1.00× |
| Count occurrences of one value, 32,768 ints | **1.87 µs** | 1.93 µs | 0.98× |
| Filter → project → filter → count, 4,096 owning records | 262.23 µs | **36.51 µs** | 7.08× |
| Find index of an owning record midway through 4,096 | 2.20 µs | **1.28 µs** | 1.72× |
| First match, owning record at index 64 | **107.82 ns** | 110.07 ns | 0.99× |
| First-or-default, no match in 4,096 owning records | **2.81 µs** | 2.91 µs | 0.96× |
| Minimum of 32,768 ints | 3.29 µs | **3.28 µs** | 1.00× |
| Maximum projected title, 4,096 owning records | **50.19 µs** | 58.31 µs | 0.86× |
| Owning record with the minimum key, 4,096 records | **3.55 µs** | 3.56 µs | 1.00× |
| Owning record with the maximum key, 4,096 records | 3.60 µs | **3.53 µs** | 1.02× |
| Filter → aggregate, 32,768 ints | 152.35 µs | **119.97 µs** | 1.27× |
| For each, 4,096 owning records | **5.30 µs** | 6.01 µs | 0.89× |
| Reverse 4,096 owning records | 313.51 µs | **313.49 µs** | 1.00× |
| Take 1,024 of 32,768 ints | **161.43 ns** | 179.07 ns | 0.90× |
| Skip 1,024 of 32,768 ints | **3.04 µs** | 3.10 µs | 0.99× |
| Take 1,024 of 4,096 owning records | **81.04 µs** | 81.05 µs | 1.00× |
| Skip 1,024 of 4,096 owning records | **240.17 µs** | 240.63 µs | 1.00× |
| Filter by derived type, 4,097 pointers | **39.05 µs** | 39.07 µs | 1.00× |

## Qt 5.15.19, MSVC 195136260

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter 128 ints | 501.71 ns | 488.25 ns | 522.90 ns | **453.97 ns** | 4.46 µs | 1.01× |
| Filter 32,768 ints | 191.92 µs | **191.02 µs** | 308.50 µs | 197.42 µs | 362.43 µs | 1.01× |
| Project 32,768 doubles | **25.92 µs** | 25.97 µs | 141.25 µs | 128.35 µs | 220.17 µs | 1.00× |
| Sum 32,768 doubles | 33.90 µs | 34.03 µs | **33.82 µs** | 33.86 µs | 97.18 µs | 1.00× |
| Filter 32,768 trivial records | **1.07 ms** | 1.08 ms | 1.24 ms | 1.08 ms | 1.35 ms | 1.00× |
| Filter 4,096 owning records | 296.91 µs | 298.00 µs | 315.27 µs | **296.55 µs** | 1.23 ms | 1.00× |
| Filter → project → take 16, ints | 205.00 µs | 306.46 ns | 117.02 µs | **191.07 ns** | 4.35 µs | 668.63× |
| Filter → project → take 16, trivial records | 1.20 ms | 301.57 ns | 147.69 µs | **192.94 ns** | 4.47 µs | 3944.92× |
| Filter → project → take 16, owning records | 5.29 ms | 305.40 ns | 187.73 µs | **195.52 ns** | 11.98 µs | 17063.31× |
| Filter → project → take 16, trivial records, bounded sink | 1.37 ms | 303.18 ns | 200.07 ns | **193.65 ns** | 4.51 µs | 4424.83× |
| Any, first trivial record matches | 18.09 ns | 16.65 ns | **4.33 ns** | 4.93 ns | 22.31 ns | 1.06× |
| Any, last trivial record matches | 22.58 µs | 22.92 µs | 22.64 µs | **22.47 µs** | 111.09 µs | 1.00× |
| Any, 4,096 owning records, miss | **3.39 µs** | 3.44 µs | 3.46 µs | 3.45 µs | 383.14 µs | 1.00× |
| Flatten 512 groups of ints | **10.22 µs** | 10.39 µs | 29.34 µs | 69.44 µs | 1.49 ms | 0.98× |
| Flatten 512 groups of owning records | 737.20 µs | 685.50 µs | **676.45 µs** | 1.36 ms | 2.84 ms | 1.00× |
| Sort 32,768 trivial records | **2.97 ms** | 2.99 ms | 3.26 ms | 3.04 ms | 4.84 ms | 1.01× |
| Sort 4,096 owning records | **1.01 ms** | 1.06 ms | 1.46 ms | 1.48 ms | 3.67 ms | 1.00× |
| Distinct 32,768 ints | **106.58 µs** | 122.73 µs | 971.25 µs | 626.42 µs | 810.25 µs | 0.87× |
| Distinct by key, 4,096 owning records | 400.63 µs | **387.07 µs** | 578.92 µs | 590.98 µs | 970.60 µs | 1.03× |
| Group 4,096 trivial records | 248.17 µs | **243.28 µs** | 348.25 µs | 292.96 µs | 709.52 µs | 1.01× |
| Group 4,096 owning records | **656.75 µs** | **656.75 µs** | 1.28 ms | 1.24 ms | 16.66 ms | 0.99× |
| `whereTake()` → project, 32,768 ints | 318.52 ns | 308.26 ns | 198.78 ns | **196.43 ns** | 4.39 µs | 1.03× |
| `whereTake()` → project, 32,768 trivial records | 1.17 µs | 304.34 ns | 199.49 ns | **194.47 ns** | 4.50 µs | 3.86× |
| `whereTake()` → project, 32,768 owning records | 2.41 µs | 307.06 ns | 201.54 ns | **197.42 ns** | 12.19 µs | 7.90× |
| Direct `any()`, first trivial record matches | **4.45 ns** | 4.45 ns | 4.46 ns | 4.93 ns | 22.00 ns | 1.00× |
| Direct `flatten()`, 512 groups of ints | **8.75 µs** | 9.38 µs | 29.31 µs | 70.43 µs | 1.49 ms | 0.92× |
| Direct `flatten()`, 512 groups of owning records | **627.40 µs** | 663.10 µs | 665.27 µs | 1.28 ms | 2.74 ms | 0.99× |

### Multi-stage chains

| Workload | Eager QtLinq | Lazy QtLinq | cdervis/linq | qb-linq | boolinq | Eager ÷ lazy |
|---|---:|---:|---:|---:|---:|---:|
| Filter → project → filter → skip 8 → take 16, ints | 259.20 µs | 713.63 ns | 590.03 ns | **445.34 ns** | 8.28 µs | 363.87× |
| Filter → project → filter → skip 8 → take 16, owning records | 6.33 ms | **883.06 ns** | 1.07 µs | 1.06 µs | 22.42 µs | 6998.64× |
| Filter → project → filter, all ints | 255.73 µs | 181.44 µs | 317.41 µs | **160.06 µs** | 414.87 µs | 1.41× |
| Filter → project → filter, all owning records | 423.47 µs | **46.14 µs** | 86.97 µs | 51.47 µs | 1.10 ms | 9.21× |
| Filter → project → filter → sum, ints | 258.36 µs | 150.25 µs | **149.81 µs** | 152.64 µs | 407.73 µs | 1.72× |
| Filter → sort → take 64 → project, trivial records | 3.01 ms | 1.42 ms | 2.25 ms | **904.15 µs** | 1.54 ms | 2.14× |
| Filter → sort → take 64 → project, owning records | 893.15 µs | **402.99 µs** | 859.75 µs | 484.80 µs | 2.99 ms | 2.28× |
| Flatten → filter → take 16, ints | 35.17 µs | 337.17 ns | **245.58 ns** | 1.47 µs | 28.30 µs | 104.86× |
| Flatten → filter → take 16, owning records | 1.51 ms | 2.42 µs | **2.31 µs** | 8.37 µs | 45.74 µs | 611.48× |

### Additional QtLinq operations

| Workload | Eager QtLinq | Lazy QtLinq | Eager ÷ lazy |
|---|---:|---:|---:|
| All, no early stop, 32,768 ints | 10.44 µs | **10.31 µs** | 1.00× |
| Count occurrences of one value, 32,768 ints | **17.54 µs** | 17.85 µs | 1.00× |
| Filter → project → filter → count, 4,096 owning records | 420.42 µs | **34.51 µs** | 12.08× |
| Find index of an owning record midway through 4,096 | 9.10 µs | **2.85 µs** | 3.21× |
| First match, owning record at index 64 | **114.44 ns** | 115.92 ns | 0.99× |
| First-or-default, no match in 4,096 owning records | **3.51 µs** | 3.53 µs | 0.99× |
| Minimum of 32,768 ints | 17.42 µs | **17.37 µs** | 1.00× |
| Maximum projected title, 4,096 owning records | 31.38 µs | **31.09 µs** | 1.01× |
| Owning record with the minimum key, 4,096 records | 4.66 µs | **4.65 µs** | 0.99× |
| Owning record with the maximum key, 4,096 records | 4.81 µs | **4.74 µs** | 1.00× |
| Filter → aggregate, 32,768 ints | 199.88 µs | **123.32 µs** | 1.61× |
| For each, 4,096 owning records | **8.73 µs** | 10.27 µs | 0.85× |
| Reverse 4,096 owning records | **580.80 µs** | 585.45 µs | 1.00× |
| Take 1,024 of 32,768 ints | **265.12 ns** | 282.31 ns | 0.94× |
| Skip 1,024 of 32,768 ints | 8.03 µs | **8.02 µs** | 1.00× |
| Take 1,024 of 4,096 owning records | 130.76 µs | **130.22 µs** | 1.00× |
| Skip 1,024 of 4,096 owning records | 432.50 µs | **429.48 µs** | 1.00× |
| Filter by derived type, 4,097 pointers | 45.48 µs | **45.30 µs** | 1.00× |

