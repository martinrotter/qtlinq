// For license of this file, see <project-root-folder>/LICENSE.md.

#pragma once

#include <algorithm>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <QList>
#include <QSet>
#include <QString>

namespace qlinq {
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
        for (const auto& item : _data) {
          if (pred(item)) {
            return true;
          }
        }

        return false;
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

        for (const auto& item : _data) {
          const SeenValue& key = item;
          const auto position = seen.lower_bound(key);
          if (position == seen.end() || seen.key_comp()(key, *position)) {
            seen.emplace_hint(position, key);
            result.append(item);
          }
        }

        return Query<T>(std::move(result));
      }

      // distinctBy – remove duplicates based on a key selector.
      template <typename KeySelector>
      Query<T> distinctBy(KeySelector keySelector) const {
        using Key = std::decay_t<Projection<KeySelector>>;
        std::set<Key> seenKeys;
        QList<T> result;

        result.reserve(_data.size());

        for (const auto& item : _data) {
          Key key = keySelector(item);
          const auto position = seenKeys.lower_bound(key);
          if (position == seenKeys.end() || seenKeys.key_comp()(key, *position)) {
            seenKeys.emplace_hint(position, std::move_if_noexcept(key));
            result.append(item);
          }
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
