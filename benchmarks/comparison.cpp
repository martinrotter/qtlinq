// For license of this file, see <project-root-folder>/LICENSE.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <QHash>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "reference/eager_qtlinq.h"
#define qlinq qlinq_lazy_benchmark
#include "../include/qtlinq/qtlinq.h"
#undef qlinq

#define LINQ_ENABLE_QT
#include <linq.hpp>
#include <linq.h>
#include <boolinq/boolinq.h>

#if defined(_MSC_VER)
#define BENCH_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define BENCH_NOINLINE __attribute__((noinline))
#else
#define BENCH_NOINLINE
#endif

namespace {

constexpr std::array libraryNames{"Eager QtLinq", "Lazy QtLinq", "cdervis/linq", "qb-linq", "boolinq"};
constexpr std::array qtLinqNames{libraryNames[0], libraryNames[1]};
constexpr std::size_t blocksPerSeed = 30;
volatile std::uint64_t consumed;

void require(bool pass, const char* message) {
  if (!pass) {
    std::cerr << message << '\n';
    std::exit(1);
  }
}

void pinBenchmarkThread() {
#if defined(_WIN32)
  DWORD_PTR available = 0;
  DWORD_PTR system = 0;
  if (GetProcessAffinityMask(GetCurrentProcess(), &available, &system) && available != 0) {
    const auto core = (available & 4) != 0 ? DWORD_PTR{4} : available & (DWORD_PTR{0} - available);
    require(SetThreadAffinityMask(GetCurrentThread(), core) != 0, "Failed to pin benchmark thread");
  }
#endif
}

enum class Library { Eager, Lazy, Dervis, Qb, Boolinq };
template <Library L>
constexpr bool isQtLinq = L == Library::Eager || L == Library::Lazy;

struct Row {
  int id;
  int rank;
  int group;
  int payload;

  bool operator==(const Row& other) const {
    return std::tie(id, rank, group, payload) == std::tie(other.id, other.rank, other.group, other.payload);
  }
};

struct Article {
  Row row;
  QString title;
  std::string body;

  bool operator==(const Article& other) const {
    return row == other.row && title == other.title && body == other.body;
  }
};

struct Bulletin {
  virtual ~Bulletin() = default;
  int id = 0;
  QString title;
};

struct Feature final : Bulletin {};

static_assert(std::is_trivial_v<Row> && std::is_standard_layout_v<Row>);
static_assert(!std::is_trivially_copyable_v<Article>);

template <Library L, class T>
auto source(const QList<T>& items) {
  if constexpr (L == Library::Eager) {
    return qlinq::from(items);
  }
  else if constexpr (L == Library::Lazy) {
    return qlinq_lazy_benchmark::from(items);
  }
  else if constexpr (L == Library::Dervis) {
    return linq::from(&items);
  }
  else if constexpr (L == Library::Qb) {
    return qb::linq::from(items.cbegin(), items.cend());
  }
  else {
    return boolinq::from(items.cbegin(), items.cend());
  }
}

template <class Range, bool MoveItems = false>
auto emitQtList(Range&& range, int reserve = 0) {
  using T = std::decay_t<decltype(*range.begin())>;
  QList<T> result;
  if (reserve > 0) {
    result.reserve(reserve);
  }
  for (auto&& item : range) {
    if constexpr (MoveItems) {
      result.append(std::move(item));
    }
    else {
      result.append(std::forward<decltype(item)>(item));
    }
  }
  return result;
}

template <class Query>
auto emitBoolinqList(Query query, int reserve = 0) {
  using T = typename Query::value_type;
  QList<T> result;
  if (reserve > 0) {
    result.reserve(reserve);
  }
  try {
    for (;;) {
      result.append(query.next());
    }
  }
  catch (const boolinq::LinqEndException&) {
    return result;
  }
}

template <Library L, class Range>
auto finish(Range&& range, int reserve = 0) {
  if constexpr (isQtLinq<L>) {
    return range.toList();
  }
  else if constexpr (L == Library::Dervis) {
    return range.to_qlist();
  }
  else if constexpr (L == Library::Qb) {
    return emitQtList(std::forward<Range>(range), reserve);
  }
  else {
    return emitBoolinqList(std::forward<Range>(range), reserve);
  }
}

template <Library L, class T, class Predicate>
BENCH_NOINLINE auto filter(const QList<T>& input, Predicate pred) {
  return finish<L>(source<L>(input).where(std::move(pred)), static_cast<int>(input.size()));
}

template <Library L, class T, class Projection>
BENCH_NOINLINE auto project(const QList<T>& input, Projection proj) {
  return finish<L>(source<L>(input).select(std::move(proj)), static_cast<int>(input.size()));
}

template <Library L, bool DirectSink = false, class T, class Predicate, class Projection>
BENCH_NOINLINE auto filterProjectTake(const QList<T>& input, Predicate pred, Projection proj, int limit) {
  if constexpr (L == Library::Dervis && DirectSink) {
    return emitQtList(source<L>(input).where(std::move(pred)).select(std::move(proj)).take(limit), limit);
  }
  else {
    return finish<L>(source<L>(input).where(std::move(pred)).select(std::move(proj)).take(limit), limit);
  }
}

template <Library L, class T, class Projection>
BENCH_NOINLINE auto sum(const QList<T>& input, Projection proj) {
  if constexpr (isQtLinq<L> || L == Library::Boolinq) {
    return source<L>(input).sum(std::move(proj));
  }
  else if constexpr (L == Library::Dervis) {
    using Result = std::decay_t<std::invoke_result_t<Projection&, const T&>>;
    return source<L>(input).select(std::move(proj)).sum().value_or(Result{});
  }
  else {
    return source<L>(input).select(std::move(proj)).sum();
  }
}

template <Library L, class T, class Predicate>
BENCH_NOINLINE bool any(const QList<T>& input, Predicate pred) {
  if constexpr (L == Library::Qb) {
    return source<L>(input).any_if(pred);
  }
  else {
    return source<L>(input).any(pred);
  }
}

template <Library L, class T>
BENCH_NOINLINE auto flatten(const QList<const QList<T>*>& input) {
  if constexpr (isQtLinq<L>) {
    return source<L>(input).selectMany([](const QList<T>* group) -> const QList<T>& { return *group; }).toList();
  }
  else if constexpr (L == Library::Dervis) {
    return source<L>(input).select_many([](const QList<T>* group) { return source<L>(*group); }).to_qlist();
  }
  else if constexpr (L == Library::Qb) {
    return finish<L>(source<L>(input).flat_map([](const QList<T>* group) -> const QList<T>& { return *group; }));
  }
  else {
    return finish<L>(source<L>(input).selectMany([](const QList<T>* group) { return source<L>(*group); }));
  }
}

template <Library L, class T, class Key>
BENCH_NOINLINE QList<T> sort(const QList<T>& input, Key key) {
  if constexpr (isQtLinq<L> || L == Library::Boolinq) {
    return finish<L>(source<L>(input).orderBy(std::move(key)), static_cast<int>(input.size()));
  }
  else if constexpr (L == Library::Dervis) {
    return source<L>(input).order_by(std::move(key), linq::sort_direction::ascending).to_qlist();
  }
  else {
    auto sorted = source<L>(input).order_by(qb::linq::asc(std::move(key)));
    return emitQtList<decltype(sorted)&, true>(sorted, static_cast<int>(input.size()));
  }
}

template <Library L, class T, class Key>
BENCH_NOINLINE QList<T> distinctBy(const QList<T>& input, Key key) {
  if constexpr (isQtLinq<L>) {
    return source<L>(input).distinctBy(std::move(key)).toList();
  }
  else if constexpr (L == Library::Boolinq) {
    return finish<L>(source<L>(input).distinct(std::move(key)), static_cast<int>(input.size()));
  }
  else {
    return finish<L>(source<L>(input).distinct_by(std::move(key)), static_cast<int>(input.size()));
  }
}

template <Library L, class T>
BENCH_NOINLINE QList<T> distinct(const QList<T>& input) {
  return finish<L>(source<L>(input).distinct(), static_cast<int>(input.size()));
}

template <Library L, class T, class Key>
BENCH_NOINLINE QHash<int, QList<T>> group(const QList<T>& input, Key key) {
  if constexpr (isQtLinq<L>) {
    return source<L>(input).groupBy(std::move(key));
  }
  else {
    QHash<int, QList<T>> result;
    if constexpr (L == Library::Dervis) {
      for (auto&& bucket : source<L>(input).group_by(std::move(key))) {
        const auto& items = bucket.second;
        result.insert(bucket.first, emitQtList(items, static_cast<int>(items.size())));
      }
    }
    else if constexpr (L == Library::Qb) {
      auto buckets = source<L>(input).group_by(std::move(key));
      for (auto& bucket : buckets) {
        auto& items = bucket.second;
        result.insert(bucket.first, emitQtList<decltype(items), true>(items, static_cast<int>(items.size())));
      }
    }
    else {
      auto buckets = source<L>(input).groupBy(std::move(key));
      try {
        for (;;) {
          auto bucket = buckets.next();
          result.insert(bucket.first, finish<L>(std::move(bucket.second)));
        }
      }
      catch (const boolinq::LinqEndException&) {}
    }
    return result;
  }
}

template <class T>
std::uint64_t token(const T& item) {
  if constexpr (std::is_floating_point_v<T>) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &item, sizeof(item));
    return bits;
  }
  else if constexpr (std::is_arithmetic_v<T>) {
    return static_cast<std::uint64_t>(item);
  }
  else if constexpr (std::is_pointer_v<T>) {
    return item ? token(item->id) : 0;
  }
  else if constexpr (std::is_same_v<T, QString>) {
    return static_cast<std::uint64_t>(item.size());
  }
  else if constexpr (std::is_same_v<T, Row>) {
    return static_cast<std::uint64_t>(item.id) + item.payload;
  }
  else {
    return token(item.row) + item.title.size() + item.body.size();
  }
}

template <class T>
BENCH_NOINLINE std::uint64_t touch(const QList<T>& result) {
  if (result.isEmpty()) {
    return 0;
  }
  return result.size() + token(result.first()) + token(result.at(result.size() / 2)) + token(result.last());
}

template <class T>
BENCH_NOINLINE std::uint64_t touch(const QHash<int, QList<T>>& result) {
  const auto bucket = result.constFind(0);
  return result.size() + (bucket == result.constEnd() ? 0 : touch(bucket.value()));
}

template <class T>
BENCH_NOINLINE auto touch(const T& result) {
  return token(result);
}

template <class T>
BENCH_NOINLINE std::uint64_t touch(const std::optional<T>& result) {
  return result ? token(*result) : 0;
}

template <class Call>
double batch(const Call& call, int repeats) {
  std::uint64_t sum = 0;
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < repeats; ++i) {
    sum += touch(call());
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  consumed = sum;
  return std::chrono::duration<double, std::nano>(elapsed).count() / repeats;
}

bool checksOnly = false;

template <std::size_t Count, class... Calls>
void compareImplementations(const char* name, int size, unsigned seed, const std::array<const char*, Count>& names,
                            Calls... calls) {
  static_assert(sizeof...(Calls) == Count && blocksPerSeed % Count == 0);
  const auto functions = std::tie(calls...);
  const auto expected = std::get<0>(functions)();
  const std::array<bool, Count> same{(expected == calls())...};
  for (std::size_t i = 0; i < same.size(); ++i) {
    if (!same[i]) {
      std::cerr << name << " differs for " << names[i] << '\n';
      std::exit(1);
    }
  }
  if (checksOnly) {
    std::cerr << "Matched " << name << " across " << Count << " implementations\n";
    return;
  }
  const std::array<std::function<double(int)>, Count> batches{[&calls](int n) {
    return batch(calls, n);
  }...};
  std::array<int, Count> repeats{};
  for (std::size_t i = 0; i < Count; ++i) {
    const double estimate = std::max(std::min(batches[i](3), batches[i](3)), 1.0);
    repeats[i] = std::clamp(static_cast<int>(1'500'000.0 / estimate), 1, 150'000);
    batches[i](repeats[i]);
  }

  std::mt19937 rng(seed);
  using Order = std::array<int, Count>;
  std::array<Order, blocksPerSeed> orders{};
  for (std::size_t round = 0; round < blocksPerSeed / Count; ++round) {
    Order order;
    std::iota(order.begin(), order.end(), 0);
    std::shuffle(order.begin(), order.end(), rng);
    for (std::size_t offset = 0; offset < order.size(); ++offset) {
      orders[round * order.size() + offset] = order;
      std::rotate(order.begin(), order.begin() + 1, order.end());
    }
  }
  std::shuffle(orders.begin(), orders.end(), rng);
  for (std::size_t block = 0; block < orders.size(); ++block) {
    for (const int slot : orders[block]) {
      const auto elapsed = batches[slot](repeats[slot]);
      std::cout << name << ',' << size << ',' << block << ',' << names[slot] << ',' << repeats[slot] << ','
                << elapsed << '\n';
    }
  }
}

template <class... Calls>
void compare(const char* name, int size, unsigned seed, Calls... calls) {
  compareImplementations(name, size, seed, libraryNames, std::move(calls)...);
}

template <Library L, class T, class Method>
BENCH_NOINLINE auto callMethod(const QList<T>& input, Method method) {
  return method(source<L>(input));
}

template <class T, class Method>
void compareMethod(const char* name, const QList<T>& input, unsigned seed, Method method) {
  compareImplementations(name, static_cast<int>(input.size()), seed, qtLinqNames,
                         [&] { return callMethod<Library::Eager>(input, method); },
                         [&] { return callMethod<Library::Lazy>(input, method); });
}

// Each operation invokes the same adapter specialization with the same arguments.
#define COMPARE(name, input, operation, ...) \
  compare(name, static_cast<int>(input.size()), seed++, \
          [&] { return operation<Library::Eager>(input, __VA_ARGS__); }, \
          [&] { return operation<Library::Lazy>(input, __VA_ARGS__); }, \
          [&] { return operation<Library::Dervis>(input, __VA_ARGS__); }, \
          [&] { return operation<Library::Qb>(input, __VA_ARGS__); }, \
          [&] { return operation<Library::Boolinq>(input, __VA_ARGS__); })

template <class T>
QList<const QList<T>*> nestedPointers(const QList<QList<T>>& groups) {
  QList<const QList<T>*> pointers;
  pointers.reserve(groups.size());
  for (const auto& group : groups) {
    pointers.append(&group);
  }
  return pointers;
}

template <Library L, bool DirectSink = false, class T, class Predicate, class Projection>
int countPipelineVisits(const QList<T>& input, Predicate pred, Projection proj) {
  int visits = 0;
  const auto match = [&visits, pred](const T& item) {
    ++visits;
    return pred(item);
  };
  const auto output = filterProjectTake<L, DirectSink>(input, match, proj, 16);
  require(output.size() == 16, "Predicate-counting pipeline produced the wrong result length");
  return visits;
}

template <Library L, class T, class Predicate, class Projection>
BENCH_NOINLINE auto whereTakeProject(const QList<T>& input, Predicate pred, Projection proj) {
  return source<L>(input).whereTake(std::move(pred), 16).select(std::move(proj)).toList();
}

template <Library L, class T, class Predicate>
BENCH_NOINLINE bool directAny(const QList<T>& input, Predicate pred) {
  if constexpr (L == Library::Eager) {
    return qlinq::any(input, std::move(pred));
  }
  else {
    return qlinq_lazy_benchmark::any(input, std::move(pred));
  }
}

template <Library L, class T>
BENCH_NOINLINE auto directFlatten(const QList<QList<T>>& groups) {
  return source<L>(groups).flatten().toList();
}

template <Library L, class T, class Predicate, class Projection, class After, bool Bounded>
BENCH_NOINLINE auto filterProjectFilter(const QList<T>& input, Predicate pred, Projection proj, After after,
                                       std::bool_constant<Bounded>) {
  auto chain = source<L>(input).where(std::move(pred)).select(std::move(proj)).where(std::move(after));
  if constexpr (Bounded && L == Library::Dervis) {
    return emitQtList(chain.skip(8).take(16), 16);
  }
  else if constexpr (Bounded) {
    return finish<L>(chain.skip(8).take(16), 16);
  }
  else {
    return finish<L>(std::move(chain), static_cast<int>(input.size()));
  }
}

template <Library L, class T, class Predicate, class Projection, class After>
BENCH_NOINLINE auto filterProjectSum(const QList<T>& input, Predicate pred, Projection proj, After after) {
  auto chain = source<L>(input).where(std::move(pred)).select(std::move(proj)).where(std::move(after));
  const auto identity = [](int v) { return v; };
  if constexpr (isQtLinq<L> || L == Library::Boolinq) {
    return chain.sum(identity);
  }
  else if constexpr (L == Library::Dervis) {
    return chain.sum().value_or(0);
  }
  else {
    return chain.sum();
  }
}

template <Library L, class T, class Predicate, class Key, class Projection>
BENCH_NOINLINE auto filterSortTake(const QList<T>& input, Predicate pred, Key key, Projection proj) {
  auto filtered = source<L>(input).where(std::move(pred));
  if constexpr (L == Library::Dervis) {
    auto ordered = filtered.order_by(std::move(key), linq::sort_direction::ascending);
    return emitQtList(ordered.take(64).select(std::move(proj)), 64);
  }
  else if constexpr (L == Library::Qb) {
    auto ordered = filtered.order_by(qb::linq::asc(std::move(key)));
    return finish<L>(ordered.take(64).select(std::move(proj)), 64);
  }
  else {
    return finish<L>(filtered.orderBy(std::move(key)).take(64).select(std::move(proj)), 64);
  }
}

template <Library L, class T, class Predicate>
BENCH_NOINLINE auto flattenFilterTake(const QList<const QList<T>*>& input, Predicate pred) {
  const auto view = [](const QList<T>* group) -> const QList<T>& { return *group; };
  if constexpr (L == Library::Dervis) {
    return emitQtList(source<L>(input).select_many([](const QList<T>* group) { return source<L>(*group); })
                        .where(std::move(pred)).take(16), 16);
  }
  else if constexpr (L == Library::Qb) {
    return finish<L>(source<L>(input).flat_map(view).where(std::move(pred)).take(16), 16);
  }
  else if constexpr (L == Library::Boolinq) {
    return finish<L>(source<L>(input).selectMany([](const QList<T>* group) { return source<L>(*group); })
                       .where(std::move(pred)).take(16), 16);
  }
  else {
    return finish<L>(source<L>(input).selectMany(view).where(std::move(pred)).take(16), 16);
  }
}

} // namespace

int main(int argc, char** argv) {
  checksOnly = argc > 1 && std::string(argv[1]) == "check";
  unsigned seed = argc > 1 && !checksOnly ? std::strtoul(argv[1], nullptr, 10) : 56123;
  if (!checksOnly) {
    pinBenchmarkThread();
    std::cout << "case,input_items,block,library,iterations,ns\n";
  }
  std::cerr << "Qt " << qVersion();
#if defined(_MSC_FULL_VER)
  std::cerr << ", MSVC " << _MSC_FULL_VER;
#endif
  std::cerr << ", seed " << seed << '\n';

  constexpr int large = 32768;
  constexpr int medium = 4096;
  QList<int> ints;
  QList<double> decimals;
  QList<Row> rows;
  QList<Article> articles;
  ints.reserve(large);
  decimals.reserve(large);
  rows.reserve(large);
  articles.reserve(large);
  std::mt19937 data(94617);
  for (int i = 0; i < large; ++i) {
    const auto value = static_cast<int>(data() % 4096);
    const Row row{i, (i * 591 + 199) & (large - 1), value & 15, value};
    ints.append(value);
    decimals.append((value - 2048) * 0.125);
    rows.append(row);
    articles.append({row, QStringLiteral("Article %1").arg(i), std::string(80 + i % 23, 'a' + i % 20)});
  }
  const auto smallInts = ints.mid(0, 128);
  const auto mediumRows = rows.mid(0, medium);
  const auto mediumArticles = articles.mid(0, medium);
  QList<QList<int>> intGroups;
  QList<QList<Article>> articleGroups;
  int cursor = 0;
  for (int i = 0; i < 512; ++i) {
    const int count = i % 17;
    intGroups.append(ints.mid(cursor, count));
    articleGroups.append(articles.mid(cursor, count));
    cursor += count;
  }
  const auto intPointers = nestedPointers(intGroups);
  const auto articlePointers = nestedPointers(articleGroups);

  const auto even = [](int v) { return (v & 1) == 0; };
  const auto selectInt = [](int v) { return v * 3 + 1; };
  const auto selectDouble = [](double v) { return v * 2.0 + 1.0; };
  const auto sameDouble = [](double v) { return v; };
  const auto rowEven = [](const Row& row) { return (row.payload & 1) == 0; };
  const auto articleEven = [](const Article& article) { return (article.row.payload & 1) == 0; };
  const auto rowId = [](const Row& row) { return row.id; };
  const auto articleId = [](const Article& article) { return article.row.id; };
  const auto rowRank = [](const Row& row) { return row.rank; };
  const auto articleRank = [](const Article& article) { return article.row.rank; };
  const auto articleKey = [](const Article& article) { return article.row.payload; };
  const auto rowGroup = [](const Row& row) { return row.group; };
  const auto articleGroup = [](const Article& article) { return article.row.group; };

  COMPARE("where-int-128", smallInts, filter, even);
  COMPARE("where-int-32768", ints, filter, even);
  COMPARE("select-double-32768", decimals, project, selectDouble);
  COMPARE("sum-double-32768", decimals, sum, sameDouble);
  COMPARE("where-row-32768", rows, filter, rowEven);
  COMPARE("where-article-4096", mediumArticles, filter, articleEven);
  COMPARE("where-select-take-int-32768", ints, filterProjectTake, even, selectInt, 16);
  COMPARE("where-select-take-row-32768", rows, filterProjectTake, rowEven, rowId, 16);
  COMPARE("where-select-take-article-32768", articles, filterProjectTake, articleEven, articleId, 16);
  compare("where-select-take-row-bounded-sink-32768", rows.size(), seed++,
          [&] { return filterProjectTake<Library::Eager>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Lazy>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Dervis, true>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Qb>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Boolinq>(rows, rowEven, rowId, 16); });
  COMPARE("any-row-first", rows, any, [](const Row& row) { return row.id == 0; });
  COMPARE("any-row-last", rows, any, [](const Row& row) { return row.id == large - 1; });
  COMPARE("any-article-miss-4096", mediumArticles, any, [](const Article& article) { return article.row.id < 0; });
  compare("flatten-int-512-groups", intPointers.size(), seed++,
          [&] { return flatten<Library::Eager>(intPointers); }, [&] { return flatten<Library::Lazy>(intPointers); },
          [&] { return flatten<Library::Dervis>(intPointers); },
          [&] { return flatten<Library::Qb>(intPointers); }, [&] { return flatten<Library::Boolinq>(intPointers); });
  compare("flatten-article-512-groups", articlePointers.size(), seed++,
          [&] { return flatten<Library::Eager>(articlePointers); },
          [&] { return flatten<Library::Lazy>(articlePointers); },
          [&] { return flatten<Library::Dervis>(articlePointers); },
          [&] { return flatten<Library::Qb>(articlePointers); }, [&] { return flatten<Library::Boolinq>(articlePointers); });
  COMPARE("order-by-row-32768", rows, sort, rowRank);
  COMPARE("order-by-article-4096", mediumArticles, sort, articleRank);
  compare("distinct-int-32768", ints.size(), seed++,
          [&] { return distinct<Library::Eager>(ints); }, [&] { return distinct<Library::Lazy>(ints); },
          [&] { return distinct<Library::Dervis>(ints); },
          [&] { return distinct<Library::Qb>(ints); }, [&] { return distinct<Library::Boolinq>(ints); });
  COMPARE("distinct-by-article-4096", mediumArticles, distinctBy, articleKey);
  COMPARE("group-by-row-4096", mediumRows, group, rowGroup);
  COMPARE("group-by-article-4096", mediumArticles, group, articleGroup);

  compare("where-take-select-int-32768", ints.size(), seed++,
          [&] { return whereTakeProject<Library::Eager>(ints, even, selectInt); },
          [&] { return whereTakeProject<Library::Lazy>(ints, even, selectInt); },
          [&] { return filterProjectTake<Library::Dervis, true>(ints, even, selectInt, 16); },
          [&] { return filterProjectTake<Library::Qb>(ints, even, selectInt, 16); },
          [&] { return filterProjectTake<Library::Boolinq>(ints, even, selectInt, 16); });
  compare("where-take-select-row-32768", rows.size(), seed++,
          [&] { return whereTakeProject<Library::Eager>(rows, rowEven, rowId); },
          [&] { return whereTakeProject<Library::Lazy>(rows, rowEven, rowId); },
          [&] { return filterProjectTake<Library::Dervis, true>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Qb>(rows, rowEven, rowId, 16); },
          [&] { return filterProjectTake<Library::Boolinq>(rows, rowEven, rowId, 16); });
  compare("where-take-select-article-32768", articles.size(), seed++,
          [&] { return whereTakeProject<Library::Eager>(articles, articleEven, articleId); },
          [&] { return whereTakeProject<Library::Lazy>(articles, articleEven, articleId); },
          [&] { return filterProjectTake<Library::Dervis, true>(articles, articleEven, articleId, 16); },
          [&] { return filterProjectTake<Library::Qb>(articles, articleEven, articleId, 16); },
          [&] { return filterProjectTake<Library::Boolinq>(articles, articleEven, articleId, 16); });
  const auto rowFirst = [](const Row& row) { return row.id == 0; };
  compare("any-row-first-direct", rows.size(), seed++,
          [&] { return directAny<Library::Eager>(rows, rowFirst); },
          [&] { return directAny<Library::Lazy>(rows, rowFirst); },
          [&] { return any<Library::Dervis>(rows, rowFirst); },
          [&] { return any<Library::Qb>(rows, rowFirst); },
          [&] { return any<Library::Boolinq>(rows, rowFirst); });
  compare("flatten-int-512-groups-direct", intGroups.size(), seed++,
          [&] { return directFlatten<Library::Eager>(intGroups); },
          [&] { return directFlatten<Library::Lazy>(intGroups); },
          [&] { return flatten<Library::Dervis>(intPointers); },
          [&] { return flatten<Library::Qb>(intPointers); },
          [&] { return flatten<Library::Boolinq>(intPointers); });
  compare("flatten-article-512-groups-direct", articleGroups.size(), seed++,
          [&] { return directFlatten<Library::Eager>(articleGroups); },
          [&] { return directFlatten<Library::Lazy>(articleGroups); },
          [&] { return flatten<Library::Dervis>(articlePointers); },
          [&] { return flatten<Library::Qb>(articlePointers); },
          [&] { return flatten<Library::Boolinq>(articlePointers); });

  const auto smallValue = [](int value) { return value % 7 == 0; };
  const auto title = [](const Article& article) { return article.title; };
  const auto titleMatch = [](const QString& name) { return name.size() % 3 != 0; };
  COMPARE("chain-bounded-int", ints, filterProjectFilter, even, selectInt, smallValue, std::true_type{});
  COMPARE("chain-bounded-article", articles, filterProjectFilter, articleEven, title, titleMatch, std::true_type{});
  COMPARE("chain-full-int", ints, filterProjectFilter, even, selectInt, smallValue, std::false_type{});
  COMPARE("chain-full-article", mediumArticles, filterProjectFilter, articleEven, title, titleMatch, std::false_type{});
  COMPARE("chain-sum-int", ints, filterProjectSum, even, selectInt, smallValue);
  COMPARE("chain-sort-row", rows, filterSortTake, rowEven, rowRank, rowId);
  COMPARE("chain-sort-article", mediumArticles, filterSortTake, articleEven, articleRank, articleId);
  COMPARE("chain-flatten-int", intPointers, flattenFilterTake, even);
  COMPARE("chain-flatten-article", articlePointers, flattenFilterTake, articleEven);

  compareMethod("qt-all-int", ints, seed++, [](const auto& query) {
    return query.all([](int value) { return value >= 0; });
  });
  compareMethod("qt-count-value-int", ints, seed++, [](const auto& query) { return query.count(17); });
  compareMethod("qt-count-projected-article", mediumArticles, seed++, [&](const auto& query) {
    return query.where(articleEven).select(title).where(titleMatch).count();
  });
  compareMethod("qt-index-article", mediumArticles, seed++, [](const auto& query) {
    return query.indexOf([](const Article& article) { return article.row.id == 2048; });
  });
  compareMethod("qt-first-article", mediumArticles, seed++, [](const auto& query) {
    return query.first([](const Article& article) { return article.row.id == 64; });
  });
  compareMethod("qt-first-or-default-article", mediumArticles, seed++, [](const auto& query) {
    return query.firstOrDefault([](const Article& article) { return article.row.id < 0; });
  });
  compareMethod("qt-min-int", ints, seed++, [](const auto& query) { return query.min(); });
  compareMethod("qt-max-key-article", mediumArticles, seed++, [](const auto& query) {
    return query.max([](const Article& article) -> const QString& { return article.title; });
  });
  compareMethod("qt-min-by-article", mediumArticles, seed++, [&](const auto& query) {
    return query.minBy(articleRank);
  });
  compareMethod("qt-max-by-article", mediumArticles, seed++, [&](const auto& query) {
    return query.maxBy(articleRank);
  });
  compareMethod("qt-aggregate-int", ints, seed++, [&](const auto& query) {
    return query.where(even).aggregate(std::uint64_t{0}, [](std::uint64_t acc, int value) { return acc + value; });
  });
  compareMethod("qt-for-each-article", mediumArticles, seed++, [](const auto& query) {
    std::uint64_t accumulated = 0;
    query.for_each([&](const Article& article) { accumulated += article.title.size(); });
    return accumulated;
  });
  compareMethod("qt-reverse-article", mediumArticles, seed++, [](const auto& query) {
    return query.reverse().toList();
  });
  compareMethod("qt-take-int", ints, seed++, [](const auto& query) { return query.take(1024).toList(); });
  compareMethod("qt-skip-int", ints, seed++, [](const auto& query) { return query.skip(1024).toList(); });
  compareMethod("qt-take-article", mediumArticles, seed++, [](const auto& query) { return query.take(1024).toList(); });
  compareMethod("qt-skip-article", mediumArticles, seed++, [](const auto& query) { return query.skip(1024).toList(); });

  std::vector<Bulletin> bulletins(medium / 2);
  std::vector<Feature> features(medium / 2);
  QList<const Bulletin*> polymorphic;
  polymorphic.reserve(medium + 1);
  polymorphic.append(nullptr);
  for (int i = 0; i < medium / 2; ++i) {
    bulletins[i].id = 2 * i;
    bulletins[i].title = QStringLiteral("Bulletin %1").arg(i);
    features[i].id = 2 * i + 1;
    features[i].title = QStringLiteral("Feature %1").arg(i);
    polymorphic.append(&bulletins[i]);
    polymorphic.append(&features[i]);
  }
  compareMethod("qt-of-type-article", polymorphic, seed++, [](const auto& query) {
    return query.template ofType<const Feature*>().toList();
  });

  if (checksOnly) {
    int directVisits = 0;
    const auto directRows = whereTakeProject<Library::Eager>(rows, [&](const Row& row) {
      ++directVisits;
      return rowEven(row);
    }, rowId);
    require(directRows.size() == 16 && directVisits == 33, "QtLinq whereTake() evaluated a different number of rows");
    std::cerr << "QtLinq whereTake(16) predicate calls on trivial records: " << directVisits << '\n';
    const auto eagerVisits = countPipelineVisits<Library::Eager>(rows, rowEven, rowId);
    const auto lazyVisits = countPipelineVisits<Library::Lazy>(rows, rowEven, rowId);
    require(lazyVisits == 33, "Lazy take evaluated beyond the sixteenth match");
    std::cerr << "Filter/project/take(16) predicate calls, eager, lazy, cdervis/linq, qb-linq, boolinq: "
              << eagerVisits << ", " << lazyVisits << ", "
              << countPipelineVisits<Library::Dervis>(rows, rowEven, rowId) << ", "
              << countPipelineVisits<Library::Qb>(rows, rowEven, rowId) << ", "
              << countPipelineVisits<Library::Boolinq>(rows, rowEven, rowId) << '\n';
    std::cerr << "cdervis/linq predicate calls with a 16-slot QList sink: "
              << countPipelineVisits<Library::Dervis, true>(rows, rowEven, rowId) << '\n';
  }
}
