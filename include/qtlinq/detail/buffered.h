// For license of this file, see <project-root-folder>/LICENSE.

#pragma once

#include <algorithm>
#include <bitset>
#include <cstddef>
#include <functional>
#include <limits> // Qt 5.15.2's QtEndian needs this included first.
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <set>
#include <type_traits>
#include <unordered_set>
#include <utility>

#include <QHash>
#include <QList>
#include <QUuid>
#include <QtEndian>
#include <QtGlobal>

namespace qlinq::detail {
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

  template <class Key, bool Compact = std::is_integral_v<Key> && sizeof(Key) <= sizeof(quint64)>
  class SeenKeys {
    public:
      bool insert(Key key) {
        const auto position = _keys.lower_bound(key);
        if (position != _keys.end() && !_keys.key_comp()(key, *position)) {
          return false;
        }
        _keys.emplace_hint(position, std::move_if_noexcept(key));
        return true;
      }

    private:
      using Less = std::conditional_t<std::is_same_v<Key, QUuid>, UuidKeyLess, std::less<Key>>;
      std::set<Key, Less> _keys;
  };

  template <class Key>
  class SeenKeys<Key, true> {
    public:
      bool insert(Key key) {
        if (!_base) {
          const auto first = static_cast<Unsigned>(key);
          _base = static_cast<Unsigned>(first - first % (slotCount / 2));
        }
        const auto slot = static_cast<Unsigned>(static_cast<Unsigned>(key) - *_base);
        if (slot < slotCount) {
          const auto index = static_cast<std::size_t>(slot);
          if (_slots[index]) {
            return false;
          }
          _slots[index] = true;
          return true;
        }

        // The aligned window and the outlier set are disjoint for this enumeration.
        if (!_outliers) {
          _outliers.emplace();
        }
        return _outliers->insert(key).second;
      }

    private:
      using Unsigned = std::make_unsigned_t<Key>;
      static constexpr std::size_t slotCount = 8192;
      std::optional<Unsigned> _base;
      std::bitset<slotCount> _slots;
      std::optional<std::unordered_set<Key>> _outliers;
  };

  template <>
  class SeenKeys<bool, true> {
    public:
      bool insert(bool key) {
        const auto bit = key ? 2u : 1u;
        const auto unseen = (_bits & bit) == 0;
        _bits |= bit;
        return unseen;
      }

    private:
      unsigned _bits = 0;
  };

  template <typename Key>
  QList<Key> distinctIntegralList(const QList<Key>& input) {
    using Unsigned = std::make_unsigned_t<Key>;
    constexpr std::size_t slotCount = 8192;
    const auto start = input.cbegin();
    const auto end = input.cend();
    const Key first = *start;
    auto current = std::find_if(start + 1, end, [first](Key key) { return key != first; });
    if (current == end) {
      return {first};
    }
    const auto firstMinimum = static_cast<Unsigned>(*std::min_element(start, start + 32));
    const auto base = static_cast<Unsigned>(firstMinimum - firstMinimum % (slotCount / 2));
    quint64 bitmap[slotCount / 64]{};
    QList<Key> result;
    result.reserve(input.size());
    result.append(first);

    // Sample the lower end of the range before selecting the bitmap window.
    const auto firstSlot = static_cast<Unsigned>(static_cast<Unsigned>(first) - base);
    if (firstSlot < slotCount) {
      bitmap[firstSlot / 64] = quint64{1} << (firstSlot % 64);
      for (; current != end; ++current) {
        const Key key = *current;
        const auto slot = static_cast<Unsigned>(static_cast<Unsigned>(key) - base);
        if (slot >= slotCount) {
          break;
        }
        auto& word = bitmap[slot / 64];
        const auto bit = quint64{1} << (slot % 64);
        if ((word & bit) == 0) {
          word |= bit;
          result.append(key);
        }
      }
    }

    if (current != end) {
      SeenKeys<Key> seen;
      for (const Key key : std::as_const(result)) {
        seen.insert(key);
      }
      for (; current != end; ++current) {
        if (seen.insert(*current)) {
          result.append(*current);
        }
      }
    }
    return result;
  }

  template <class T, class KeySelector, class Visit>
  auto groupValues(KeySelector& selector, Visit&& visit) {
    using Projection = decltype(selector(std::declval<const T&>()));
    using Key = std::decay_t<Projection>;
    QHash<Key, QList<T>> groups;

    if constexpr (std::is_integral_v<Key> && sizeof(Key) <= sizeof(quint64)) {
      constexpr int bucketCount = 32;
      QList<T> buckets[bucketCount];
      std::forward<Visit>(visit)([&](auto&& item) {
        const T& entry = item;
        const Key key = selector(entry);
        const auto index = static_cast<quint64>(key);
        if (index < bucketCount) {
          auto& bucket = buckets[index];
          if (bucket.isEmpty()) {
            // Install each key in the hash when it first appears.
            groups.insert(key, QList<T>{});
          }
          bucket.append(std::forward<decltype(item)>(item));
        }
        else {
          groups[key].append(std::forward<decltype(item)>(item));
        }
        return true;
      });
      for (int index = 0; index < bucketCount; ++index) {
        if (!buckets[index].isEmpty()) {
          groups[static_cast<Key>(index)] = std::move(buckets[index]);
        }
      }
    }
    else {
      std::forward<Visit>(visit)([&](auto&& item) {
        const T& entry = item;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        if constexpr (std::is_same_v<Projection, Key> && !QTypeInfo<Key>::isRelocatable &&
                      std::is_nothrow_move_constructible_v<Key>) {
          groups.tryEmplace(selector(entry)).iterator.value().append(std::forward<decltype(item)>(item));
          return true;
        }
#endif
        groups[selector(entry)].append(std::forward<decltype(item)>(item));
        return true;
      });
    }

    return groups;
  }

  template <bool Descending, class T, class KeySelector>
  auto orderComparator(KeySelector& selector) {
    return [&selector](const T& lhs, const T& rhs) {
      if constexpr (Descending) {
        return selector(lhs) > selector(rhs);
      }
      else {
        return selector(lhs) < selector(rhs);
      }
    };
  }

  template <bool Descending, class T, class KeySelector>
  void stableOrder(QList<T>& values, KeySelector& selector) {
    const auto compare = orderComparator<Descending, T>(selector);

    // Sort indices first for large owning values, then move each value into place.
    if constexpr (sizeof(T) >= 64 && !std::is_trivially_copyable_v<T> &&
                  std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>) {
      using Index = decltype(values.size());
      const auto count = values.size();
      if (count >= 128) {
        const std::unique_ptr<Index[]> order(new (std::nothrow) Index[count]);
        if (order) {
          const auto first = values.begin();
          auto* const indices = order.get();
          std::iota(indices, indices + count, Index{0});
          std::stable_sort(indices, indices + count, [&](Index lhs, Index rhs) {
            return compare(first[lhs], first[rhs]);
          });

          for (Index start = 0; start < count; ++start) {
            if (indices[start] == start) {
              continue;
            }
            T saved = std::move(first[start]);
            auto current = start;
            while (indices[current] != start) {
              const auto next = indices[current];
              first[current] = std::move(first[next]);
              indices[current] = current;
              current = next;
            }
            first[current] = std::move(saved);
            indices[current] = current;
          }
          return;
        }
      }
    }

    std::stable_sort(values.begin(), values.end(), compare);
  }

  template <bool Descending, class T, class KeySelector, class Sink>
  bool visitOrderedPrefix(QList<T> values, KeySelector& selector, decltype(values.size()) count, Sink& sink) {
    using Index = decltype(values.size());
    const auto size = values.size();
    count = (std::min)(count, size);
    if (count <= 0) {
      return true;
    }

    if (size >= 128 && count <= size / 8) {
      const std::unique_ptr<Index[]> order(new (std::nothrow) Index[size]);
      if (order) {
        const auto compare = orderComparator<Descending, T>(selector);
        auto* const indices = order.get();
        std::iota(indices, indices + size, Index{0});
        std::partial_sort(indices, indices + count, indices + size, [&](Index lhs, Index rhs) {
          // A tie belongs to the lower index, so one comparison suffices.
          if (lhs < rhs) {
            return !static_cast<bool>(compare(values.at(rhs), values.at(lhs)));
          }
          return static_cast<bool>(compare(values.at(lhs), values.at(rhs)));
        });
        for (Index i = 0; i < count; ++i) {
          if (!sink(values.at(indices[i]))) {
            return false;
          }
        }
        return true;
      }
    }

    stableOrder<Descending>(values, selector);
    for (Index i = 0; i < count; ++i) {
      if (!sink(values.at(i))) {
        return false;
      }
    }
    return true;
  }
}
