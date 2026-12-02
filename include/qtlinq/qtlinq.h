// For license of this file, see the QtLinq LICENSE.
#pragma once

#include "detail/buffered.h"
#include "detail/materialize.h"

#include <QList>
#include <QString>
#include <QStringView>
#include <QtGlobal>

#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace qlinq {
  namespace detail {
    using Size = decltype(std::declval<const QList<int>&>().size());

    struct SizeHint {
      Size upper = -1;
      bool exact = false;
    };

    template <typename Range, typename Sink>
    bool scan(Range& range, Sink& sink) {
      for (const auto& value : range) {
        if (!sink(value)) {
          return false;
        }
      }
      return true;
    }

    // Explicit Query<T> variables can hold a lazy chain with an erased plan.
    template <typename T>
    struct ListPlan {
        using Consumer = bool (*)(void*, const T&);

        struct Erased {
            virtual ~Erased() = default;
            virtual bool visit(void* context, Consumer consume) const = 0;
        };

        QList<T> list;
        std::shared_ptr<const Erased> erased;

        template <typename Sink>
        bool operator()(Sink& sink) const {
          if (erased) {
            auto forward = [&](const T& value) { return sink(value); };
            return erased->visit(std::addressof(forward), [](void* context, const T& value) {
              return (*static_cast<decltype(forward)*>(context))(value);
            });
          }
          return scan(list, sink);
        }
    };

    template <typename F>
    class Callback {
        static constexpr bool copyable = std::is_copy_constructible_v<F>;
        using Storage = std::conditional_t<copyable, F, std::shared_ptr<F>>;

      public:
        explicit Callback(F&& func) : _func(store(func)) {}

        auto forTraversal() const {
          if constexpr (copyable) {
            return _func;
          }
          else {
            return std::ref(*_func);
          }
        }

      private:
        static Storage store(F& func) {
          if constexpr (copyable) {
            return std::move_if_noexcept(func);
          }
          else {
            return std::make_shared<F>(std::move(func));
          }
        }

        Storage _func;
    };

    template <typename>
    constexpr bool isQuery = false;

    template <typename>
    constexpr bool isList = false;

    template <typename T>
    constexpr bool isList<QList<T>> = true;

    template <typename Plan, typename = void>
    constexpr bool hasCollector = false;

    template <typename Plan>
    constexpr bool hasCollector<Plan, std::void_t<decltype(std::declval<const Plan&>().collect())>> = true;

    template <typename Plan, typename = void>
    constexpr bool hasOrderedPrefix = false;

    template <typename Plan>
    constexpr bool hasOrderedPrefix<Plan, std::void_t<typename Plan::OrderedPrefix>> = true;

    struct ConstantTrue {
        template <typename T>
        constexpr bool operator()(const T&) const noexcept {
          return true;
        }
    };
  }

  template <typename T, typename Plan = detail::ListPlan<T>>
  class Query;

  namespace detail {
    template <typename T, typename Plan>
    constexpr bool isQuery<Query<T, Plan>> = true;
  }

  template <typename T, typename Pred>
  bool any(const QList<T>& list, Pred pred) {
    for (const auto& item : list) {
      if (pred(item)) {
        return true;
      }
    }
    return false;
  }

  template <typename T, typename Plan>
  class Query {
      template <typename Func>
      using Projection = decltype(std::declval<Func&>()(std::declval<const T&>()));

      using Size = detail::Size;
      static constexpr bool root = std::is_same_v<Plan, detail::ListPlan<T>>;
      using PlanStorage = std::conditional_t<root, Plan, std::optional<Plan>>;

    public:
      using value_type = T;

      Query() = default;
      explicit Query(const QList<T>& list) : _plan{list, {}} {}
      explicit Query(QList<T>&& list) : _plan{std::move(list), {}} {}
      Query(const Query&) = default;
      Query(Query&&) = default;

      Query& operator=(const Query& other) {
        return assign(other);
      }

      Query& operator=(Query&& other) {
        return assign(std::move(other));
      }

      template <typename OtherPlan, std::enable_if_t<root && !std::is_same_v<Plan, OtherPlan>, int> = 0>
      Query(Query<T, OtherPlan> query) : _hint(query.hint()) {
        _plan.erased = std::make_shared<Box<OtherPlan>>(std::move(query));
      }

      static Query<T> from(const QList<T>& list) { return Query<T>(list); }
      static Query<T> from(QList<T>&& list) { return Query<T>(std::move(list)); }

      auto begin() { return materialized().begin(); }
      auto end() { return materialized().end(); }
      auto begin() const { return std::as_const(materialized()).begin(); }
      auto end() const { return std::as_const(materialized()).end(); }

      QList<T> toList() const {
        if (const auto* list = concrete()) {
          return *list;
        }
        if constexpr (detail::hasCollector<Plan>) {
          if (_plan) {
            if (auto result = _plan->collect()) {
              return std::move(*result);
            }
          }
        }
        QList<T> result;
        const auto limit = hint();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if constexpr (std::is_scalar_v<T>) {
          if (limit.exact && limit.upper > 0) {
            result.resizeForOverwrite(limit.upper);
            auto* next = result.data();
            visit([&](const T& value) {
              *next++ = value;
              return true;
            });
            return result;
          }
          constexpr Size localCapacity = 64;
          if (limit.upper > 0 && limit.upper <= localCapacity) {
            T values[localCapacity];
            auto* next = values;
            visit([&](const T& value) {
              *next++ = value;
              return true;
            });
            return QList<T>(values, next);
          }
        }
#endif
        visit([&](auto&& value) {
          if (limit.upper > 0 && result.isEmpty()) {
            result.reserve(limit.upper);
          }
          result.append(std::forward<decltype(value)>(value));
          return true;
        });
        return result;
      }

      int size() const { return count(); }

      int count() const {
        if (const auto* list = concrete()) {
          return checkedCount(list->size());
        }
        qint64 found = 0;
        visit([&](const T&) { ++found; return true; });
        return checkedCount(found);
      }

      bool isEmpty() const {
        if (const auto* list = concrete()) {
          return list->isEmpty();
        }
        return visit([](const T&) { return false; });
      }

      template <typename Pred>
      auto where(Pred pred) const& { return filter(*this, std::move(pred)); }
      template <typename Pred>
      auto where(Pred pred) && { return filter(std::move(*this), std::move(pred)); }

      template <typename Pred>
      auto whereTake(Pred pred, int n) const& { return filter(*this, std::move(pred)).take(n); }
      template <typename Pred>
      auto whereTake(Pred pred, int n) && { return filter(std::move(*this), std::move(pred)).take(n); }

      template <typename Func>
      auto select(Func func) const& { return project(*this, std::move(func)); }
      template <typename Func>
      auto select(Func func) && { return project(std::move(*this), std::move(func)); }

      template <typename Func>
      auto selectMany(Func func) const& { return expand(*this, std::move(func)); }
      template <typename Func>
      auto selectMany(Func func) && { return expand(std::move(*this), std::move(func)); }

      template <typename List = T, typename Item = typename List::value_type,
                std::enable_if_t<std::is_same_v<T, QList<Item>>, int> = 0>
      auto flatten() const& { return expand<true>(*this, listIdentity<Item>()); }
      template <typename List = T, typename Item = typename List::value_type,
                std::enable_if_t<std::is_same_v<T, QList<Item>>, int> = 0>
      auto flatten() && { return expand<true>(std::move(*this), listIdentity<Item>()); }

      auto take(int n) const& { return slice<true>(*this, n); }
      auto take(int n) && { return slice<true>(std::move(*this), n); }
      auto skip(int n) const& { return slice<false>(*this, n); }
      auto skip(int n) && { return slice<false>(std::move(*this), n); }

      template <typename U>
      auto ofType() const& { return cast<U>(*this); }
      template <typename U>
      auto ofType() && { return cast<U>(std::move(*this)); }

      template <typename KeySelector>
      auto distinctBy(KeySelector selector) const& { return unique(*this, std::move(selector)); }
      template <typename KeySelector>
      auto distinctBy(KeySelector selector) && { return unique(std::move(*this), std::move(selector)); }

      auto distinct() const& { return unique<true>(*this, identity()); }
      auto distinct() && { return unique<true>(std::move(*this), identity()); }

      template <typename KeySelector>
      auto orderBy(KeySelector selector) const& { return order<false>(*this, std::move(selector)); }
      template <typename KeySelector>
      auto orderBy(KeySelector selector) && { return order<false>(std::move(*this), std::move(selector)); }

      template <typename KeySelector>
      auto orderByDescending(KeySelector selector) const& { return order<true>(*this, std::move(selector)); }
      template <typename KeySelector>
      auto orderByDescending(KeySelector selector) && { return order<true>(std::move(*this), std::move(selector)); }

      auto reverse() const& { return reversed(*this); }
      auto reverse() && { return reversed(std::move(*this)); }

      template <typename Pred>
      bool any(Pred pred) const {
        if (const auto* list = concrete()) {
          return qlinq::any(*list, std::ref(pred));
        }
        return !visit([&](const T& value) {
          if (pred(value)) {
            return false;
          }
          return true;
        });
      }

      template <typename Pred>
      bool all(Pred pred) const {
        if (const auto* list = concrete()) {
          return detail::allList(*list, pred);
        }
        return visit([&](const T& value) { return !pred(value) ? false : true; });
      }

      int count(const T& value) const {
        if (const auto* list = concrete()) {
          return checkedCount(detail::countList(*list, value));
        }
        qint64 found = 0;
        visit([&](const T& item) {
          if (item == value) {
            ++found;
          }
          return true;
        });
        return checkedCount(found);
      }

      template <typename Func>
      void for_each(Func func) const {
        if constexpr (!std::is_pointer_v<T>) {
          if (const auto* list = concrete()) {
            auto current = list->cbegin();
            const auto end = list->cend();
            if (current == end) {
              return;
            }
            for (auto blocks = (end - current) / 4; blocks > 0; --blocks, current += 4) {
              func(current[0]);
              func(current[1]);
              func(current[2]);
              func(current[3]);
            }
            for (; current != end; ++current) {
              func(*current);
            }
            return;
          }
        }
        visitEach(func);
      }

      template <typename Acc, typename Func>
      Acc aggregate(Acc seed, Func func) const {
        auto combine = [&](const T& item) { seed = func(seed, item); };
        visitEach(combine);
        return seed;
      }

      template <typename Func>
      auto sum(Func func) const -> std::decay_t<Projection<Func>> {
        std::decay_t<Projection<Func>> total{};
        auto add = [&](const T& item) { total += func(item); };
        visitEach(add);
        return total;
      }

      template <typename Pred>
      int indexOf(Pred pred) const {
        qint64 index = 0;
        const auto exhausted = visit([&](const T& item) {
          if (pred(item)) {
            return false;
          }
          ++index;
          return true;
        });
        return exhausted ? -1 : checkedCount(index);
      }

      std::optional<T> firstOrDefault() const { return firstOrDefault(detail::ConstantTrue{}); }

      template <typename Pred>
      std::optional<T> firstOrDefault(Pred pred) const {
        std::optional<T> result;
        visit([&](auto&& item) {
          if (pred(static_cast<const T&>(item))) {
            result.emplace(std::forward<decltype(item)>(item));
            return false;
          }
          return true;
        });
        return result;
      }

      T first() const {
        auto result = firstOrDefault();
        if (!result) {
          throw std::runtime_error("qlinq::first() called on an empty sequence");
        }
        return std::move_if_noexcept(*result);
      }

      template <typename Pred>
      T first(Pred pred) const {
        auto result = firstOrDefault(std::move_if_noexcept(pred));
        if (!result) {
          throw std::runtime_error("qlinq::first(predicate) found no matching element");
        }
        return std::move_if_noexcept(*result);
      }

      std::optional<T> min() const { return smallest<true>(); }
      std::optional<T> max() const { return smallest<false>(); }

      template <typename KeySelector>
      auto min(KeySelector selector) const -> std::optional<std::decay_t<Projection<KeySelector>>> {
        return extremumKey<true>(selector);
      }
      template <typename KeySelector>
      auto max(KeySelector selector) const -> std::optional<std::decay_t<Projection<KeySelector>>> {
        return extremumKey<false>(selector);
      }
      template <typename KeySelector>
      std::optional<T> minBy(KeySelector selector) const { return extremumItem<true>(selector); }
      template <typename KeySelector>
      std::optional<T> maxBy(KeySelector selector) const { return extremumItem<false>(selector); }

      template <typename KeySelector>
      auto groupBy(KeySelector selector) const {
        return detail::groupValues<T>(selector, [&](auto&& consumer) { return visit(consumer); });
      }

    private:
      template <typename, typename>
      friend class Query;

      template <typename OtherPlan>
      struct Box : detail::ListPlan<T>::Erased {
          explicit Box(Query<T, OtherPlan> query) : query(std::move(query)) {}

          bool visit(void* context, typename detail::ListPlan<T>::Consumer consume) const override {
            return query.visit([&](const T& item) { return consume(context, item); });
          }

          Query<T, OtherPlan> query;
      };

      Query(Plan&& plan, detail::SizeHint hint) : _plan(std::move(plan)), _hint(hint) {}

      template <typename Other>
      Query& assign(Other&& other) {
        if (this == &other) {
          return *this;
        }
        if constexpr (root) {
          _plan = std::forward<Other>(other)._plan;
        }
        else {
          // Capturing lambdas in C++17 are constructible and have deleted assignment.
          _cache.reset();
          if (other._plan) {
            _plan.emplace(*std::forward<Other>(other)._plan);
          }
          else {
            _plan.reset();
          }
        }
        _hint = other._hint;
        _cache = std::forward<Other>(other)._cache;
        return *this;
      }

      static int checkedCount(qint64 value) {
        if (value > (std::numeric_limits<int>::max)()) {
          throw std::length_error("qlinq count or index exceeds the int limit");
        }
        return static_cast<int>(value);
      }

      template <typename U, typename Self, typename Stage>
      static auto pipe(Self&& self, Stage stage, detail::SizeHint hint) {
        auto plan = [previous = std::forward<Self>(self), stage = std::move(stage)](auto& sink) {
          return stage(previous, sink);
        };
        return Query<U, decltype(plan)>(std::move(plan), hint);
      }

      template <typename Sink>
      bool visit(Sink&& sink) const {
        if (_cache) {
          return detail::scan(std::as_const(*_cache), sink);
        }
        if constexpr (root) {
          return _plan(sink);
        }
        else {
          return !_plan || (*_plan)(sink);
        }
      }

      template <typename Func>
      void visitEach(Func& func) const {
        visit([&](const T& item) { func(item); return true; });
      }

      const QList<T>* concrete() const {
        if (_cache) {
          return &*_cache;
        }
        if constexpr (root) {
          if (!_plan.erased) {
            return &_plan.list;
          }
        }
        return nullptr;
      }

      detail::SizeHint hint() const {
        if (const auto* list = concrete()) {
          return {list->size(), true};
        }
        if constexpr (!root) {
          if (!_plan) {
            return {0, true};
          }
        }
        return _hint;
      }

      QList<T>& materialized() const {
        if constexpr (root) {
          if (!_plan.erased) {
            return _plan.list;
          }
        }
        if (!_cache) {
          _cache.emplace(toList());
        }
        return *_cache;
      }

      static auto identity() { return [](const T& item) -> const T& { return item; }; }

      template <typename Item>
      static auto listIdentity() { return [](const QList<Item>& list) -> const QList<Item>& { return list; }; }

      template <typename Self, typename Pred>
      static auto filter(Self&& self, Pred&& pred) {
        const auto upper = self.hint().upper;
        using Next = FilterPlan<Pred>;
        return Query<T, Next>(Next{std::forward<Self>(self), detail::Callback<Pred>(std::move(pred))}, {upper, false});
      }

      template <typename Self, typename Func>
      static auto project(Self&& self, Func&& func) {
        using U = std::decay_t<Projection<Func>>;
        const auto limit = self.hint();
        using Next = ProjectPlan<Func, U>;
        return Query<U, Next>(Next{std::forward<Self>(self), detail::Callback<Func>(std::move(func))}, limit);
      }

      template <bool Direct = false, typename Self, typename Func>
      static auto expand(Self&& self, Func&& func) {
        using Inner = Projection<Func>;
        using U = std::decay_t<decltype(*std::declval<Inner&>().begin())>;
        using Next = ExpandPlan<Direct, Func, U>;
        return Query<U, Next>(Next{std::forward<Self>(self), detail::Callback<Func>(std::move(func))}, {});
      }

      template <bool Take, typename Self>
      static auto slice(Self&& self, int n) {
        const auto count = static_cast<Size>(qMax(0, n));
        auto limit = self.hint();
        if constexpr (Take) {
          limit.upper = limit.upper < 0 ? count : qMin(limit.upper, count);
        }
        else if (limit.upper >= 0) {
          limit.upper = qMax<Size>(0, limit.upper - count);
        }
        using Next = SlicePlan<Take>;
        return Query<T, Next>(Next{std::forward<Self>(self), count}, limit);
      }

      template <typename U, typename Self>
      static auto cast(Self&& self) {
        static_assert(std::is_pointer_v<T> && std::is_pointer_v<U>, "qlinq::ofType() requires pointer types");
        using From = std::remove_pointer_t<T>;
        using To = std::remove_pointer_t<U>;
        static_assert(std::is_base_of_v<From, To> || std::is_base_of_v<To, From>,
                      "qlinq::ofType() requires related types");
        const auto upper = self.hint().upper;
        return Query<U, CastPlan<U>>(CastPlan<U>{std::forward<Self>(self)}, {upper, false});
      }

      template <bool Identity = false, typename Self, typename Func>
      static auto unique(Self&& self, Func&& func) {
        const auto upper = self.hint().upper;
        constexpr bool integralValues = Identity && std::is_integral_v<T> && !std::is_same_v<T, bool> &&
                                        sizeof(T) <= sizeof(quint64);
        using Next = UniquePlan<Func, integralValues>;
        return Query<T, Next>(Next{std::forward<Self>(self), detail::Callback<Func>(std::move(func))}, {upper, false});
      }

      template <bool Descending, typename Self, typename Func>
      static auto order(Self&& self, Func&& func) {
        const auto limit = self.hint();
        using Next = OrderPlan<Descending, Func>;
        return Query<T, Next>(Next{std::forward<Self>(self), detail::Callback<Func>(std::move(func))}, limit);
      }

      template <typename Self>
      static auto reversed(Self&& self) {
        const auto limit = self.hint();
        using Next = ReversePlan<std::decay_t<Self>>;
        return Query<T, Next>(Next{std::forward<Self>(self)}, limit);
      }

      template <typename Pred>
      struct FilterPlan {
          Query upstream;
          detail::Callback<Pred> callback;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            auto predicate = callback.forTraversal();
            return upstream.visit([&](auto&& item) {
              if (predicate(static_cast<const T&>(item))) {
                return sink(std::forward<decltype(item)>(item));
              }
              return true;
            });
          }

          std::optional<QList<T>> collect() const {
            const auto* list = upstream.concrete();
            if (!list) {
              return std::nullopt;
            }
            auto predicate = callback.forTraversal();
            return detail::filterList(*list, predicate);
          }
      };

      template <typename Func, bool IntegralValues>
      struct UniquePlan {
          Query upstream;
          detail::Callback<Func> callback;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            auto selector = callback.forTraversal();
            using Key = std::decay_t<Projection<Func>>;
            detail::SeenKeys<Key> seen;
            return upstream.visit([&](auto&& item) {
              if (seen.insert(selector(static_cast<const T&>(item)))) {
                return sink(std::forward<decltype(item)>(item));
              }
              return true;
            });
          }

          template <bool Collect = IntegralValues, std::enable_if_t<Collect, int> = 0>
          std::optional<QList<T>> collect() const {
            const auto* list = upstream.concrete();
            if (list && list->size() >= 512) {
              return detail::distinctIntegralList(*list);
            }
            return std::nullopt;
          }
      };

      template <typename Func, typename U>
      struct ProjectPlan {
          Query upstream;
          detail::Callback<Func> callback;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            auto selector = callback.forTraversal();
            return upstream.visit([&](const T& item) { return sink(selector(item)); });
          }

          std::optional<QList<U>> collect() const {
            const auto* list = upstream.concrete();
            if (!list) {
              return std::nullopt;
            }
            auto selector = callback.forTraversal();
            return detail::projectList<U>(*list, selector);
          }
      };

      template <bool Direct, typename Func, typename U>
      struct ExpandPlan {
          using Inner = std::decay_t<Projection<Func>>;
          Query upstream;
          detail::Callback<Func> callback;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            auto selector = callback.forTraversal();
            return upstream.visit([&](const T& item) {
              decltype(auto) inner = selector(item);
              if constexpr (detail::isQuery<Inner>) {
                return inner.visit(sink);
              }
              else if constexpr (detail::isList<Inner>) {
                return detail::scan(std::as_const(inner), sink);
              }
              else {
                return detail::scan(inner, sink);
              }
            });
          }

          std::optional<QList<U>> collect() const {
            if constexpr (detail::isList<Inner>) {
              QList<U> result;
              if constexpr (Direct) {
                if (const auto* groups = upstream.concrete()) {
                  Size total = 0;
                  for (const auto& inner : *groups) {
                    if (inner.size() > (std::numeric_limits<Size>::max)() - total) {
                      throw std::length_error("qlinq::flatten() result exceeds the QList size limit");
                    }
                    total += inner.size();
                  }
                  result.reserve(total);
                }
              }
              auto selector = callback.forTraversal();
              upstream.visit([&](const T& item) {
                const auto& inner = selector(item);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
                if (result.isEmpty()) {
                  result.reserve(inner.size());
                }
#endif
                result.append(inner);
                return true;
              });
              return result;
            }
            else {
              return std::nullopt;
            }
          }
      };

      template <typename U>
      struct CastPlan {
          Query upstream;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            return upstream.visit([&](T item) {
              if (auto match = dynamic_cast<U>(item)) {
                return sink(match);
              }
              return true;
            });
          }

          std::optional<QList<U>> collect() const {
            if (const auto* list = upstream.concrete()) {
              return detail::castList<U>(*list);
            }
            return std::nullopt;
          }
      };

      template <bool Take>
      struct SlicePlan {
          Query upstream;
          Size count;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            if constexpr (Take) {
              if (count == 0) {
                return true;
              }
            }
            if (const auto* list = upstream.concrete()) {
              const auto [start, length] = bounds(list->size());
              if (length != 0) {
                for (auto current = list->cbegin() + start, last = current + length; current != last; ++current) {
                  if (!sink(*current)) {
                    return false;
                  }
                }
              }
              return true;
            }

            auto remaining = count;
            if constexpr (Take) {
              if constexpr (detail::hasOrderedPrefix<Plan>) {
                if (upstream._plan) {
                  return upstream._plan->visitPrefix(count, sink);
                }
              }
              bool stoppedBySink = false;
              upstream.visit([&](auto&& item) {
                stoppedBySink = !sink(std::forward<decltype(item)>(item));
                return !stoppedBySink && --remaining != 0;
              });
              return !stoppedBySink;
            }
            else {
              return upstream.visit([&](auto&& item) {
                if (remaining != 0) {
                  --remaining;
                  return true;
                }
                return sink(std::forward<decltype(item)>(item));
              });
            }
          }

          std::optional<QList<T>> collect() const {
            if constexpr (Take) {
              if (count == 0) {
                return QList<T>{};
              }
            }
            if (const auto* list = upstream.concrete()) {
              const auto [start, length] = bounds(list->size());
              if (length == list->size()) {
                return *list;
              }
              if (length == 0) {
                return QList<T>{};
              }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
              return list->sliced(start, length);
#else
              return list->mid(start, length);
#endif
            }
            return std::nullopt;
          }

          std::pair<Size, Size> bounds(Size size) const {
            const auto clipped = qMin(size, count);
            if constexpr (Take) {
              return {0, clipped};
            }
            else {
              return {clipped, size - clipped};
            }
          }
      };

      template <bool Descending, typename Func>
      struct OrderPlan {
          using OrderedPrefix = void;
          Query upstream;
          detail::Callback<Func> callback;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            const auto values = sorted();
            return detail::scan(values, sink);
          }

          std::optional<QList<T>> collect() const { return sorted(); }

          template <typename Sink>
          bool visitPrefix(Size count, Sink& sink) const {
            auto selector = callback.forTraversal();
            return detail::visitOrderedPrefix<Descending>(upstream.toList(), selector, count, sink);
          }

          QList<T> sorted() const {
            auto values = upstream.toList();
            auto selector = callback.forTraversal();
            detail::stableOrder<Descending>(values, selector);
            return values;
          }
      };

      template <typename Upstream>
      struct ReversePlan {
          Upstream upstream;

          template <typename Sink>
          bool operator()(Sink& sink) const {
            const auto scanBackwards = [&](const QList<T>& values) {
              for (auto current = values.crbegin(), last = values.crend(); current != last; ++current) {
                if (!sink(*current)) {
                  return false;
                }
              }
              return true;
            };
            if (const auto* list = upstream.concrete()) {
              return scanBackwards(*list);
            }
            return scanBackwards(upstream.toList());
          }

          std::optional<QList<T>> collect() const {
            auto list = upstream.toList();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            if constexpr (!std::is_trivially_copyable_v<T>) {
              return QList<T>(list.crbegin(), list.crend());
            }
#elif QT_VERSION >= QT_VERSION_CHECK(5, 13, 0)
            if constexpr (QTypeInfo<T>::isLarge || QTypeInfo<T>::isStatic) {
              list.detach();
              for (int first = 0, last = list.size() - 1; first < last; ++first, --last) {
                list.swapItemsAt(first, last);
              }
              return list;
            }
#endif
            std::reverse(list.begin(), list.end());
            return list;
          }
      };

      template <bool Minimum, typename Key>
      static bool better(const Key& candidate, const Key& best) {
        if constexpr (Minimum) {
          return candidate < best;
        }
        else {
          return best < candidate;
        }
      }

      template <bool Minimum>
      std::optional<T> smallest() const {
        if (const auto* list = concrete()) {
          return detail::listExtremum<Minimum>(*list);
        }
        std::optional<T> result;
        visit([&](auto&& item) {
          if (!result || better<Minimum>(item, *result)) {
            result.emplace(std::forward<decltype(item)>(item));
          }
          return true;
        });
        return result;
      }

      template <bool Minimum, typename KeySelector>
      auto extremumKey(KeySelector& selector) const -> std::optional<std::decay_t<Projection<KeySelector>>> {
        using Key = std::decay_t<Projection<KeySelector>>;
        using Projected = Projection<KeySelector>;
        constexpr bool useQStringView = QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) && std::is_same_v<Projected, const QString&>;
        if constexpr (useQStringView || std::is_same_v<Projected, const std::string&>) {
          if (const auto* list = concrete()) {
            auto current = list->cbegin();
            const auto end = list->cend();
            if (current == end) {
              return std::nullopt;
            }
            Key best = selector(*current);
            if constexpr (useQStringView) {
              // Selectors may return references to mutable scratch. Keep the winning key alive by value.
              QStringView bestView(best);
              while (++current != end) {
                const auto& key = selector(*current);
                const int comparison = QStringView(key).compare(bestView);
                if (Minimum ? comparison < 0 : comparison > 0) {
                  best = key;
                  bestView = QStringView(best);
                }
              }
            }
            else {
              while (++current != end) {
                const auto& key = selector(*current);
                if (better<Minimum>(key, best)) {
                  best = key;
                }
              }
            }
            return best;
          }
        }
        std::optional<Key> best;
        visit([&](const T& item) {
          decltype(auto) key = selector(item);
          if (!best || better<Minimum>(static_cast<const Key&>(key), *best)) {
            best.emplace(std::forward<decltype(key)>(key));
          }
          return true;
        });
        return best;
      }

      template <bool Minimum, typename KeySelector>
      std::optional<T> extremumItem(KeySelector& selector) const {
        using Key = std::decay_t<Projection<KeySelector>>;
        if (const auto* list = concrete()) {
          if (list->isEmpty()) {
            return std::nullopt;
          }
          auto current = list->cbegin();
          auto best = current;
          Key bestKey = selector(*current);
          for (const auto end = list->cend(); ++current != end;) {
            decltype(auto) key = selector(*current);
            if (better<Minimum>(static_cast<const Key&>(key), bestKey)) {
              best = current;
              bestKey = std::forward<decltype(key)>(key);
            }
          }
          return *best;
        }
        std::optional<Key> best;
        std::optional<T> result;
        visit([&](auto&& item) {
          decltype(auto) key = selector(static_cast<const T&>(item));
          if (!best || better<Minimum>(static_cast<const Key&>(key), *best)) {
            best.emplace(std::forward<decltype(key)>(key));
            result.emplace(std::forward<decltype(item)>(item));
          }
          return true;
        });
        return result;
      }

      mutable PlanStorage _plan;
      detail::SizeHint _hint;
      mutable std::optional<QList<T>> _cache;
  };

  template <typename T>
  Query<T> from(const QList<T>& list) { return Query<T>::from(list); }

  template <typename T>
  Query<T> from(QList<T>&& list) { return Query<T>::from(std::move(list)); }
}
