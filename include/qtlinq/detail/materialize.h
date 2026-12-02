// For license of this file, see the QtLinq LICENSE.

#pragma once

#include <algorithm>
#include <optional>
#include <type_traits>

#include <QList>
#include <QtGlobal>

namespace qlinq::detail {
  template <class Result, class T, class Func>
  QList<Result> projectList(const QList<T>& list, Func& selector) {
    const auto size = list.size();
    if (size == 0) {
      return {};
    }

    QList<Result> result;
    result.reserve(size);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if constexpr (std::is_scalar_v<Result>) {
      result.resizeForOverwrite(size);
      auto* output = result.data();
      for (const auto& item : list) {
        *output++ = selector(item);
      }
      return result;
    }
#elif QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    if constexpr (std::is_same_v<T, Result> && std::is_scalar_v<T> && !QTypeInfo<T>::isLarge &&
                  !QTypeInfo<T>::isStatic && !QTypeInfo<T>::isComplex) {
      if (size >= 16) {
        // Qt 5 appends inline primitive slots in bulk when given another list.
        result.append(list);
        auto output = result.begin();
        for (const auto& item : list) {
          *output++ = selector(item);
        }
        return result;
      }
    }
#endif
    for (const auto& item : list) {
      result.append(selector(item));
    }
    return result;
  }

  template <class T, class Pred>
  QList<T> filterList(const QList<T>& list, Pred& predicate) {
    auto current = list.cbegin();
    const auto end = list.cend();
    for (; current != end; ++current) {
      if (predicate(*current)) {
        break;
      }
    }
    if (current == end) {
      return {};
    }

    QList<T> result;
    const auto capacity = static_cast<decltype(list.size())>(end - current);
    result.reserve(capacity);
    result.append(*current);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if constexpr (std::is_pointer_v<T>) {
      if (capacity >= 16) {
        for (++current; current != end; ++current) {
          if (predicate(*current)) {
            break;
          }
        }
        if (current == end) {
          return result;
        }
        result.resizeForOverwrite(capacity);
        auto* const begin = result.data();
        auto* output = begin + 1;
        *output++ = *current;
        for (++current; current != end; ++current) {
          if (predicate(*current)) {
            *output++ = *current;
          }
        }
        result.resize(output - begin);
        return result;
      }
    }
#endif
    for (++current; current != end; ++current) {
      if (predicate(*current)) {
        result.append(*current);
      }
    }
    return result;
  }

  template <class T, class Pred>
  bool allList(const QList<T>& list, Pred& predicate) {
    auto current = list.cbegin();
    const auto end = list.cend();
    if (current == end) {
      return true;
    }
    if (!predicate(*current)) {
      return false;
    }

    ++current;
    const auto remaining = end - current;
    if (remaining >= 32) {
      const auto fails = [&](const T& item) { return static_cast<bool>(!predicate(item)); };
      const auto blockEnd = end - remaining % 4;
      for (; current != blockEnd; current += 4) {
        if (fails(current[0]) || fails(current[1]) || fails(current[2]) || fails(current[3])) {
          return false;
        }
      }
    }
    for (; current != end; ++current) {
      if (!predicate(*current)) {
        return false;
      }
    }
    return true;
  }

  template <class U, class T>
  QList<U> castList(const QList<T>& list) {
    QList<U> result;
    const auto size = list.size();
    result.reserve(size);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (size >= 8) {
      result.resizeForOverwrite(size);
      auto* const begin = result.data();
      auto* output = begin;
      for (auto item : list) {
        if (auto match = dynamic_cast<U>(item)) {
          *output++ = match;
        }
      }
      result.resize(output - begin);
      return result;
    }
#endif
    for (auto item : list) {
      if (auto match = dynamic_cast<U>(item)) {
        result.append(match);
      }
    }
    return result;
  }

  template <bool Minimum, class T>
  std::optional<T> listExtremum(const QList<T>& list) {
    if (list.isEmpty()) {
      return std::nullopt;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if constexpr (std::is_integral_v<T> && sizeof(T) <= sizeof(qint32)) {
      const auto size = list.size();
      if (size >= 32) {
        const auto* begin = list.constData();
        if constexpr (Minimum) {
          return *std::min_element(begin, begin + size);
        }
        else {
          return *std::max_element(begin, begin + size);
        }
      }
    }
#endif
    auto current = list.cbegin();
    const auto end = list.cend();
    if constexpr (std::is_integral_v<T>) {
      auto best = *current;
      for (++current; current != end; ++current) {
        if (Minimum ? *current < best : best < *current) {
          best = *current;
        }
      }
      return best;
    }
    else {
      auto best = current;
      for (++current; current != end; ++current) {
        if (Minimum ? *current < *best : *best < *current) {
          best = current;
        }
      }
      return *best;
    }
  }

  template <class T>
  auto countList(const QList<T>& list, const T& value) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    constexpr bool contiguous = true;
#else
    constexpr bool contiguous = sizeof(T) == sizeof(void*);
#endif
    if constexpr (contiguous && (std::is_integral_v<T> || std::is_pointer_v<T>)) {
      if (list.size() >= 16) {
        return list.count(value);
      }
    }
    decltype(list.size()) found = 0;
    for (const auto& item : list) {
      if (item == value) {
        ++found;
      }
    }
    return found;
  }
}
