// For license of this file, see <project-root-folder>/LICENSE.md.

#pragma once

#include <algorithm>
#include <bitset>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>

#include <QList>
#include <QSet>
#include <QString>
#include <QUuid>
#include <QtEndian>

namespace qlinq {
  // Test a list directly. Keep the input list stable while the predicate runs.
  template <typename T, typename Pred>
  bool any(const QList<T>& list, Pred pred) {
    for (const auto& item : list) {
      if (pred(item)) {
        return true;
      }
    }

    return false;
  }

  template <typename T>
  class Query {
      template <typename Selector>
      using Projection = decltype(std::declval<Selector&>()(std::declval<const T&>()));

      // Borrow known string types for comparison. Store the winning key by value.
      template <typename Selector>
      using ExtremumCandidate = std::conditional_t<std::is_same_v<Projection<Selector>, const QString&> ||
                                                     std::is_same_v<Projection<Selector>, const std::string&>,
                                                   Projection<Selector>, std::decay_t<Projection<Selector>>>;

    public:
      using value_type = T;

      Query() = default;
      explicit Query(const QList<T>& list) : _data(list) {}
      explicit Query(QList<T>&& list) : _data(std::move(list)) {}

      // Factory.
      static Query<T> from(const QList<T>& list) {
        return Query<T>(list);
      }

      static Query<T> from(QList<T>&& list) {
        return Query<T>(std::move(list));
      }

      // Basic iteration.
      auto begin() {
        return _data.begin();
      }

      auto end() {
        return _data.end();
      }

      auto begin() const {
        return _data.begin();
      }

      auto end() const {
        return _data.end();
      }

      // Materialization.
      QList<T> toList() const {
        return _data;
      }

      int size() const {
        return _data.size();
      }

      int count() const {
        return _data.size();
      }

      bool isEmpty() const {
        return _data.isEmpty();
      }

      // ofType<U> : filters elements where dynamic_cast<U>(item) succeeds.
      template <typename U>
      Query<U> ofType() const {
        static_assert(std::is_pointer<T>::value, "ofType<U>(): Source sequence type must be a pointer.");
        static_assert(std::is_pointer<U>::value, "ofType<U>(): Target sequence type must be a pointer.");

        using FromPointee = typename std::remove_pointer<T>::type;
        using ToPointee = typename std::remove_pointer<U>::type;

        static_assert(std::is_base_of<FromPointee, ToPointee>::value || std::is_base_of<ToPointee, FromPointee>::value,
                      "ofType<U>() requires convertible pointer types "
                      "(derived/base relationship missing).");

        QList<U> result;

        const auto size = _data.size();
        result.reserve(size);

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (size >= 8) {
          result.resizeForOverwrite(size);
          auto* const begin = result.data();
          auto* output = begin;
          for (auto ptr : _data) {
            if (auto casted = dynamic_cast<U>(ptr)) {
              *output++ = casted;
            }
          }
          result.resize(output - begin);
          return Query<U>(std::move(result));
        }
#endif

        for (auto ptr : _data) {
          if (auto casted = dynamic_cast<U>(ptr)) {
            result.append(casted);
          }
        }

        return Query<U>(std::move(result));
      }

      // where: filter items.
      template <typename Pred>
      Query<T> where(Pred pred) const {
        auto current = _data.cbegin();
        const auto end = _data.cend();
        for (; current != end; ++current) {
          if (pred(*current)) {
            break;
          }
        }
        if (current == end) {
          return {};
        }

        QList<T> result;
        const auto capacity = static_cast<decltype(_data.size())>(end - current);
        result.reserve(capacity);
        result.append(*current);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if constexpr (std::is_pointer_v<T>) {
          if (capacity >= 16) {
            for (++current; current != end; ++current) {
              if (pred(*current)) {
                break;
              }
            }
            if (current == end) {
              return Query<T>(std::move(result));
            }
            result.resizeForOverwrite(capacity);
            auto* const begin = result.data();
            auto* output = begin + 1;
            *output++ = *current;
            for (++current; current != end; ++current) {
              if (pred(*current)) {
                *output++ = *current;
              }
            }
            result.resize(output - begin);
            return Query<T>(std::move(result));
          }
        }
#endif
        for (++current; current != end; ++current) {
          if (pred(*current)) {
            result.append(*current);
          }
        }
        return Query<T>(std::move(result));
      }

      // whereTake: keep the first n matches and stop evaluating the predicate.
      template <typename Pred>
      Query<T> whereTake(Pred pred, int n) const {
        if (n <= 0) {
          return {};
        }
        if (n >= _data.size()) {
          return where([&pred](const T& item) -> decltype(auto) {
            return pred(item);
          });
        }

        using Size = decltype(_data.size());
        QList<T> result;
        const auto end = _data.cend();
        for (auto current = _data.cbegin(); current != end; ++current) {
          if (pred(*current)) {
            if (result.isEmpty()) {
              result.reserve(qMin<Size>(n, end - current));
            }
            result.append(*current);
            if (--n == 0) {
              break;
            }
          }
        }
        return Query<T>(std::move(result));
      }

      // select: project items.
      template <typename Func>
      auto select(Func func) const -> Query<std::decay_t<Projection<Func>>> {
        using ResultType = std::decay_t<Projection<Func>>;

        QList<ResultType> result;
        const auto size = _data.size();
        result.reserve(size);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if constexpr (std::is_scalar_v<ResultType>) {
          if (size != 0) {
            result.resizeForOverwrite(size);
            auto* output = result.data();
            for (const auto& item : _data) {
              *output++ = func(item);
            }
          }
          return Query<ResultType>(std::move(result));
        }
#elif QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        if constexpr (std::is_same_v<T, ResultType> && std::is_scalar_v<T> && !QTypeInfo<T>::isLarge &&
                      !QTypeInfo<T>::isStatic && !QTypeInfo<T>::isComplex) {
          if (size >= 16) {
            // Qt 5 copies inline primitive slots in bulk when appending a list.
            result.append(_data);
            auto output = result.begin();
            for (const auto& item : _data) {
              *output++ = func(item);
            }
            return Query<ResultType>(std::move(result));
          }
        }
#endif
        for (const auto& item : _data) {
          result.append(func(item));
        }
        return Query<ResultType>(std::move(result));
      }

      // selectMany: project each item to a sequence and flatten.
      template <typename Func>
      auto selectMany(Func func) const -> Query<std::decay_t<decltype(*std::declval<Projection<Func>&>().begin())>> {
        using InnerList = Projection<Func>;
        using InnerType = std::decay_t<decltype(*std::declval<InnerList&>().begin())>;

        using Sequence = std::remove_const_t<InnerList>;
        QList<InnerType> result;

        for (const auto& item : _data) {
          InnerList inner = func(item);
          if constexpr (std::is_same_v<Sequence, QList<InnerType>> ||
                        std::is_same_v<Sequence, const QList<InnerType>&>) {
            appendInnerList(result, inner);
          }
          else if constexpr (std::is_same_v<Sequence, Query<InnerType>> ||
                             std::is_same_v<Sequence, const Query<InnerType>&>) {
            appendInnerList(result, inner._data);
          }
          else {
            for (const auto& x : inner) {
              result.append(x);
            }
          }
        }

        return Query<InnerType>(std::move(result));
      }

      // flatten: concatenate an existing list of QLists.
      template <typename List = T, typename Item = typename List::value_type,
                std::enable_if_t<std::is_same_v<T, QList<Item>>, int> = 0>
      Query<Item> flatten() const {
        using Size = decltype(_data.size());
        Size total = 0;
        for (const auto& inner : _data) {
          const auto count = inner.size();
          if (count > (std::numeric_limits<Size>::max)() - total) {
            throw std::length_error("qlinq::flatten() result exceeds the QList size limit");
          }
          total += count;
        }

        QList<Item> result;
        result.reserve(total);
        for (const auto& inner : _data) {
          appendInnerList(result, inner);
        }
        return Query<Item>(std::move(result));
      }

      // take: first n items.
      Query<T> take(int n) const {
        if (n <= 0) {
          return Query<T>(QList<T>{});
        }

        if (n >= _data.size()) {
          return *this;
        }

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        return Query<T>(_data.mid(0, n));
#else
        return Query<T>(_data.first(n));
#endif
      }

      // skip: skip first n items.
      Query<T> skip(int n) const {
        if (n <= 0) {
          return *this;
        }

        if (n >= _data.size()) {
          return Query<T>(QList<T>{});
        }

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        return Query<T>(_data.mid(n));
#else
        return Query<T>(_data.sliced(n));
#endif
      }

      // orderBy: sort by key selector (ascending).
      template <typename KeySelector>
      Query<T> orderBy(KeySelector keySelector) const {
        return stableOrder([&](const T& a, const T& b) {
          return keySelector(a) < keySelector(b);
        });
      }

      // orderByDescending: sort by key selector (descending).
      template <typename KeySelector>
      Query<T> orderByDescending(KeySelector keySelector) const {
        return stableOrder([&](const T& a, const T& b) {
          return keySelector(a) > keySelector(b);
        });
      }

      // any: does any element match?
      template <typename Pred>
      bool any(Pred pred) const {
        return qlinq::any(_data, std::ref(pred));
      }

      // all: do all elements match?
      template <typename Pred>
      bool all(Pred pred) const {
        auto current = _data.cbegin();
        const auto end = _data.cend();
        if (current == end) {
          return true;
        }
        if (!pred(*current)) {
          return false;
        }
        ++current;
        const auto remaining = end - current;
        if (remaining >= 32) {
          const auto fails = [&pred](const T& item) {
            return static_cast<bool>(!pred(item));
          };
          const auto blockEnd = end - remaining % 4;
          for (; current != blockEnd; current += 4) {
            if (fails(current[0]) || fails(current[1]) || fails(current[2]) || fails(current[3])) {
              return false;
            }
          }
        }
        for (; current != end; ++current) {
          if (!pred(*current)) {
            return false;
          }
        }
        return true;
      }

      // min: return smallest element (requires operator< on T).
      std::optional<T> min() const {
        if (_data.isEmpty()) {
          return std::nullopt;
        }

        if constexpr (std::is_integral_v<T>) {
          return integralExtremum<true>();
        }

        const T* best = &_data.first();

        for (const auto& item : _data) {
          if (item < *best) {
            best = &item;
          }
        }

        return *best;
      }

      // min(selector): return the minimum selector value (not the element).
      template <typename KeySelector>
      auto min(KeySelector keySelector) const -> std::optional<std::decay_t<Projection<KeySelector>>> {
        using R = std::decay_t<Projection<KeySelector>>;

        if (_data.isEmpty()) {
          return std::nullopt;
        }

        std::optional<R> bestValue;
        for (const auto& item : _data) {
          ExtremumCandidate<KeySelector> k = keySelector(item);

          if (!bestValue.has_value() || k < *bestValue) {
            bestValue = k;
          }
        }

        return bestValue;
      }

      // min with key selector (like LINQ's MinBy).
      template <typename KeySelector>
      std::optional<T> minBy(KeySelector keySelector) const {
        if (_data.isEmpty()) {
          return std::nullopt;
        }

        const T* best = &_data.first();
        auto bestKey = keySelector(*best);

        for (const auto& item : _data) {
          ExtremumCandidate<KeySelector> k = keySelector(item);

          if (k < bestKey) {
            best = &item;
            bestKey = k;
          }
        }

        return *best;
      }

      // max: return largest element (requires operator< on T).
      std::optional<T> max() const {
        if (_data.isEmpty()) {
          return std::nullopt;
        }

        if constexpr (std::is_integral_v<T>) {
          return integralExtremum<false>();
        }

        const T* best = &_data.first();

        for (const auto& item : _data) {
          if (*best < item) {
            best = &item;
          }
        }

        return *best;
      }

      // max(selector): return the maximum selector value (not the element).
      template <typename KeySelector>
      auto max(KeySelector keySelector) const -> std::optional<std::decay_t<Projection<KeySelector>>> {
        using R = std::decay_t<Projection<KeySelector>>;

        if (_data.isEmpty()) {
          return std::nullopt;
        }

        std::optional<R> bestValue;
        for (const auto& item : _data) {
          ExtremumCandidate<KeySelector> k = keySelector(item);

          if (!bestValue.has_value() || *bestValue < k) {
            bestValue = k;
          }
        }

        return bestValue;
      }

      // max with key selector (like LINQ's MaxBy).
      template <typename KeySelector>
      std::optional<T> maxBy(KeySelector keySelector) const {
        if (_data.isEmpty()) {
          return std::nullopt;
        }

        const T* best = &_data.first();
        auto bestKey = keySelector(*best);

        for (const auto& item : _data) {
          ExtremumCandidate<KeySelector> k = keySelector(item);

          if (bestKey < k) {
            best = &item;
            bestKey = k;
          }
        }

        return *best;
      }

      // count(value) – count occurrences of a specific value.
      int count(const T& value) const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        constexpr bool usesContiguousStorage = true;
#else
        constexpr bool usesContiguousStorage = sizeof(T) == sizeof(void*);
#endif
        if constexpr (usesContiguousStorage && (std::is_integral_v<T> || std::is_pointer_v<T>)) {
          if (_data.size() >= 16) {
            return static_cast<int>(_data.count(value));
          }
        }

        int c = 0;
        for (const auto& item : _data) {
          if (item == value) {
            ++c;
          }
        }
        return c;
      }

      // for_each – apply a lambda to every element.
      template <typename Func>
      void for_each(Func func) const {
        auto current = _data.cbegin();
        const auto end = _data.cend();
        if constexpr (!std::is_pointer_v<T>) {
          if (current == end) {
            return;
          }
          for (auto blocks = (end - current) / 4; blocks > 0; --blocks, current += 4) {
            func(current[0]);
            func(current[1]);
            func(current[2]);
            func(current[3]);
          }
        }
        for (; current != end; ++current) {
          func(*current);
        }
      }

      template <typename KeySelector>
      auto groupBy(KeySelector keySelector) const {
        using Key = std::decay_t<Projection<KeySelector>>;
        QHash<Key, QList<T>> groups;

        if constexpr (std::is_integral_v<Key> && sizeof(Key) <= sizeof(quint64)) {
          if (_data.size() >= 128) {
            constexpr int bucketCount = 32;
            QList<T> buckets[bucketCount];
            for (const auto& item : _data) {
              const Key key = keySelector(item);
              const auto index = static_cast<quint64>(key);
              if (index < bucketCount) {
                auto& bucket = buckets[index];
                if (bucket.isEmpty()) {
                  // Install the key on its first occurrence, as in the general path.
                  groups.insert(key, QList<T>{});
                }
                bucket.append(item);
              }
              else {
                groups[key].append(item);
              }
            }
            for (int index = 0; index < bucketCount; ++index) {
              if (!buckets[index].isEmpty()) {
                groups[static_cast<Key>(index)] = std::move(buckets[index]);
              }
            }
            return groups;
          }
        }

        for (const auto& item : _data) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
          if constexpr (std::is_same_v<Projection<KeySelector>, Key> && !QTypeInfo<Key>::isRelocatable &&
                        std::is_nothrow_move_constructible_v<Key>) {
            groups.tryEmplace(keySelector(item)).iterator.value().append(item);
            continue;
          }
#endif
          groups[keySelector(item)].append(item);
        }

        return groups;
      }

      // indexOf(predicate) - return index of first matching element, or -1 if not found.
      template <typename Pred>
      int indexOf(Pred pred) const {
        for (int i = 0; i < _data.size(); ++i) {
          if (pred(_data[i])) {
            return i;
          }
        }

        return -1;
      }

      // distinct: keep the first value in each ordering-equivalent group.
      Query<T> distinct() const {
        using SeenValue = std::conditional_t<std::is_same_v<T, std::string>, std::string_view, T>;
        std::set<SeenValue> seen;
        QList<T> result;

        result.reserve(_data.size());

        const auto appendIfNew = [&](const T& item) {
          const SeenValue& key = item;
          const auto position = seen.lower_bound(key);
          if (position == seen.end() || seen.key_comp()(key, *position)) {
            seen.emplace_hint(position, key);
            result.append(item);
          }
        };

        auto current = _data.cbegin();
        const auto end = _data.cend();
        if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool> && sizeof(T) <= sizeof(quint64)) {
          if (_data.size() >= 512) {
            // An ordered set is cheap when only a few values are distinct.
            const auto prefixEnd = current + 128;
            for (; current != prefixEnd; ++current) {
              appendIfNew(*current);
            }
            current = appendDistinctInRange(current, end, result, seen);
            if (current == end) {
              return Query<T>(std::move(result));
            }
            if (result.size() >= distinctHashThreshold) {
              std::unordered_set<T> hashed(result.cbegin(), result.cend());
              T previous = *(current - 1);
              for (; current != end; ++current) {
                const T value = *current;
                if (value != previous && hashed.insert(value).second) {
                  result.append(value);
                }
                previous = value;
              }
              return Query<T>(std::move(result));
            }
          }
        }
        for (; current != end; ++current) {
          appendIfNew(*current);
        }

        return Query<T>(std::move(result));
      }

      // distinctBy – remove duplicates based on a key selector.
      template <typename KeySelector>
      Query<T> distinctBy(KeySelector keySelector) const {
        using Key = std::decay_t<Projection<KeySelector>>;
        using KeyLess = std::conditional_t<std::is_same_v<Key, QUuid>, UuidKeyLess, std::less<Key>>;
        std::set<Key, KeyLess> seenKeys;
        QList<T> result;

        result.reserve(_data.size());

        const auto appendIfNew = [&](const T& item, Key& key) {
          const auto position = seenKeys.lower_bound(key);
          if (position != seenKeys.end() && !seenKeys.key_comp()(key, *position)) {
            return;
          }
          seenKeys.emplace_hint(position, std::move_if_noexcept(key));
          result.append(item);
        };

        auto current = _data.cbegin();
        const auto end = _data.cend();
        if constexpr (std::is_integral_v<Key> && !std::is_same_v<Key, bool> && sizeof(Key) <= sizeof(quint64)) {
          if (_data.size() >= 512) {
            // Use the same hash threshold as distinct() for integral keys.
            const auto prefixEnd = current + 128;
            Key previous{};
            for (; current != prefixEnd; ++current) {
              const auto& item = *current;
              previous = keySelector(item);
              appendIfNew(item, previous);
            }
            if (result.size() >= distinctHashThreshold) {
              appendDistinctByFromPrefix(current, end, result, seenKeys, keySelector, previous);
              return Query<T>(std::move(result));
            }
          }
        }
        for (; current != end; ++current) {
          const auto& item = *current;
          Key key = keySelector(item);
          appendIfNew(item, key);
        }
        return Query<T>(std::move(result));
      }

      // reverse – return elements in reversed order.
      Query<T> reverse() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        if constexpr (!std::is_trivially_copyable_v<T>) {
          return Query<T>(QList<T>(_data.crbegin(), _data.crend()));
        }
#elif QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
        if constexpr (QTypeInfo<T>::isLarge || QTypeInfo<T>::isStatic) {
          QList<T> result = _data;
          result.detach();
          for (int first = 0, last = result.size() - 1; first < last; ++first, --last) {
            result.swapItemsAt(first, last);
          }
          return Query<T>(std::move(result));
        }
#endif
        QList<T> result = _data;
        std::reverse(result.begin(), result.end());
        return Query<T>(std::move(result));
      }

      // sum(selector) – sum values produced by selector.
      template <typename Selector>
      auto sum(Selector selector) const -> std::decay_t<Projection<Selector>> {
        using R = std::decay_t<Projection<Selector>>;
        R total{};
        auto current = _data.cbegin();
        const auto end = _data.cend();
        if constexpr (std::is_integral_v<R> && !std::is_same_v<R, bool> && !std::is_pointer_v<T>) {
          for (auto blocks = _data.size() / 4; blocks > 0; --blocks, current += 4) {
            total += selector(current[0]);
            total += selector(current[1]);
            total += selector(current[2]);
            total += selector(current[3]);
          }
        }
        for (; current != end; ++current) {
          total += selector(*current);
        }
        return total;
      }

      // first(): return first element, throw if empty.
      T first() const {
        if (_data.isEmpty()) {
          throw std::runtime_error("qlinq::first() called on an empty sequence");
        }

        return _data.first();
      }

      // first(predicate): return first matching element, throw if not found.
      template <typename Pred>
      T first(Pred pred) const {
        for (const auto& item : _data) {
          if (pred(item)) {
            return item;
          }
        }

        throw std::runtime_error("qlinq::first(predicate) found no matching element");
      }

      // firstOrDefault: optional first element.
      std::optional<T> firstOrDefault() const {
        if (_data.isEmpty()) {
          return std::nullopt;
        }

        return _data.first();
      }

      // firstOrDefault: optional first element matching predicate.
      template <typename Pred>
      std::optional<T> firstOrDefault(Pred pred) const {
        for (const auto& item : _data) {
          if (pred(item)) {
            return item;
          }
        }

        return std::nullopt;
      }

      // aggregate: fold with seed.
      template <typename Acc, typename Func>
      Acc aggregate(Acc seed, Func func) const {
        if constexpr (std::is_integral_v<Acc> && !std::is_pointer_v<T>) {
          for_each([&](const T& item) {
            seed = func(seed, item);
          });
        }
        else {
          for (const auto& item : _data) {
            seed = func(seed, item);
          }
        }
        return seed;
      }

    private:
      template <typename>
      friend class Query;

      template <typename U>
      static void appendInnerList(QList<U>& result, const QList<U>& inner) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        // Qt 5 would otherwise share the first inner list with the result.
        if (result.isEmpty()) {
          result.reserve(inner.size());
        }
#endif
        result.append(inner);
      }

      template <typename Compare>
      Query<T> stableOrder(Compare compare) const {
        QList<T> result = _data;
        if constexpr (sizeof(T) >= 64 && !std::is_trivially_copyable_v<T> &&
                      std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>) {
          if (result.size() >= 128 && stableSortByIndex(result, compare)) {
            return Query<T>(std::move(result));
          }
        }
        std::stable_sort(result.begin(), result.end(), compare);
        return Query<T>(std::move(result));
      }

      template <typename Compare>
      static bool stableSortByIndex(QList<T>& values, Compare& compare) {
        using Index = decltype(values.size());
        const Index count = values.size();
        const std::unique_ptr<Index[]> order(new (std::nothrow) Index[count]);
        if (!order) {
          return false;
        }

        const auto first = values.begin();
        auto* const indices = order.get();
        std::iota(indices, indices + count, Index{0});
        std::stable_sort(indices, indices + count, [&first, &compare](Index a, Index b) {
          return compare(first[a], first[b]);
        });

        // Apply the permutation one cycle at a time.
        for (Index start = 0; start < count; ++start) {
          if (indices[start] == start) {
            continue;
          }
          T saved = std::move(first[start]);
          Index current = start;
          while (indices[current] != start) {
            const Index next = indices[current];
            first[current] = std::move(first[next]);
            indices[current] = current;
            current = next;
          }
          first[current] = std::move(saved);
          indices[current] = current;
        }
        return true;
      }

      template <bool Minimum>
      T integralExtremum() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        if constexpr (sizeof(T) <= sizeof(qint32)) {
          const auto size = _data.size();
          if (size >= 32) {
            const auto* begin = _data.constData();
            if constexpr (Minimum) {
              return *std::min_element(begin, begin + size);
            }
            else {
              return *std::max_element(begin, begin + size);
            }
          }
        }
#endif

        auto current = _data.cbegin();
        const auto end = _data.cend();
        T best = *current;
        for (++current; current != end; ++current) {
          if (Minimum ? *current < best : best < *current) {
            best = *current;
          }
        }
        return best;
      }

      static constexpr int distinctHashThreshold = 64;

      template <typename Key>
      class DistinctKeyRange {
          using Unsigned = std::make_unsigned_t<Key>;

        public:
          static constexpr std::size_t slotCount = 8192;

          explicit DistinctKeyRange(Key minimum) : _base(static_cast<Unsigned>(minimum)) {
            // Round down to leave room for nearby values below the prefix minimum.
            _base -= _base % (slotCount / 2);
          }

          Unsigned slotFor(Key value) const {
            return static_cast<Unsigned>(static_cast<Unsigned>(value) - _base);
          }

        private:
          Unsigned _base;
      };

      // Keep the bitmap storage off the stack for small and non-integral lists.
      template <typename Iterator>
      static Q_NEVER_INLINE Iterator appendDistinctInRange(Iterator current, Iterator end, QList<T>& result,
                                                          std::set<T>& ordered) {
        const DistinctKeyRange<T> range(*ordered.cbegin());
        if (range.slotFor(*ordered.crbegin()) >= range.slotCount) {
          return current;
        }

        const auto prefixSize = result.size();
        std::bitset<range.slotCount> seen;
        for (const T value : std::as_const(result)) {
          seen[range.slotFor(value)] = true;
        }
        T previous = *(current - 1);
        for (; current != end; ++current) {
          const T value = *current;
          if (value == previous) {
            continue;
          }
          const auto slot = range.slotFor(value);
          if (slot >= range.slotCount) {
            break;
          }
          if (!seen[slot]) {
            seen[slot] = true;
            result.append(value);
          }
          previous = value;
        }
        if (current != end && result.size() < distinctHashThreshold && result.size() != prefixSize) {
          // Resume the ordered path with any values added by the bitmap.
          ordered.insert(result.cbegin() + prefixSize, result.cend());
        }
        return current;
      }

      template <typename Key, typename Iterator, typename KeySelector>
      static Q_NEVER_INLINE void appendDistinctByFromPrefix(Iterator current, Iterator end, QList<T>& result,
                                                            const std::set<Key>& ordered, KeySelector& keySelector,
                                                            Key previous) {
        const DistinctKeyRange<Key> range(*ordered.cbegin());
        if (range.slotFor(*ordered.crbegin()) >= range.slotCount) {
          std::unordered_set<Key> hashed(ordered.cbegin(), ordered.cend());
          for (; current != end; ++current) {
            const auto& item = *current;
            const Key key = keySelector(item);
            if (key != previous && hashed.insert(key).second) {
              result.append(item);
            }
            previous = key;
          }
          return;
        }

        std::bitset<range.slotCount> seen;
        for (const Key key : ordered) {
          seen[range.slotFor(key)] = true;
        }
        // Keep outlying keys separately so every selector runs once, even when its key is outside the bitmap.
        std::optional<std::unordered_set<Key>> outliers;
        for (; current != end; ++current) {
          const auto& item = *current;
          const Key key = keySelector(item);
          if (key == previous) {
            continue;
          }
          previous = key;
          const auto slot = range.slotFor(key);
          if (slot < range.slotCount) {
            if (seen[slot]) {
              continue;
            }
            seen[slot] = true;
          }
          else {
            if (!outliers) {
              outliers.emplace();
            }
            if (!outliers->insert(key).second) {
              continue;
            }
          }
          result.append(item);
        }
      }

      // Only key equivalence matters here. Compare the UUID fields directly.
      struct UuidKeyLess {
        bool operator()(const QUuid& lhs, const QUuid& rhs) const noexcept {
          if (lhs.data1 != rhs.data1) {
            return lhs.data1 < rhs.data1;
          }
          if (lhs.data2 != rhs.data2) {
            return lhs.data2 < rhs.data2;
          }
          if (lhs.data3 != rhs.data3) {
            return lhs.data3 < rhs.data3;
          }
          return qFromBigEndian<quint64>(lhs.data4) < qFromBigEndian<quint64>(rhs.data4);
        }
      };

      QList<T> _data;
  };

  // Helper free function so you can write qlinq::from(list).
  template <typename T>
  Query<T> from(const QList<T>& list) {
    return Query<T>::from(list);
  }

  template <typename T>
  Query<T> from(QList<T>&& list) {
    return Query<T>::from(std::move(list));
  }

} // namespace qlinq
