// For license of this file, see <project-root-folder>/LICENSE.

#include <qtlinq/qtlinq.h>

#include <QHash>
#include <QList>
#include <QString>
#include <QtTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace {

  struct Record {
      QString title;
      std::string payload;
      int rank;
  };

  static_assert(!std::is_trivially_copyable_v<Record>);

  QList<Record> records() {
    return {{QStringLiteral("Ada"), std::string(80, 'a'), 2},
            {QStringLiteral("Ben"), std::string(80, 'b'), 1},
            {QStringLiteral("Cal"), std::string(80, 'c'), 1},
            {QStringLiteral("Dee"), std::string(80, 'd'), 0}};
  }

} // namespace

class TestQtLinqLazy : public QObject {
    Q_OBJECT

  private slots:
    void stagesEvaluateInWrittenOrder();
    void boundsAndTerminalsShortCircuit();
    void nestedQueriesPropagateShortCircuit();
    void bufferingStagesDeferAndPreserveOrder();
    void boundedOrderingPreservesStableTies();
    void temporaryAndOriginalListLifetimes();
    void repeatAndBranchFromOneQuery();
    void projectedExtremaOwnWinningKey();
    void callableStateAcrossTraversals();
    void moveOnlySelectorsAndConstReferenceOverloads();
    void exceptionsOccurOnlyOnEvaluation();
    void iteratorsWorkWithStandardAlgorithms();
    void factoryAndTerminalTypes();
    void explicitQueryVariablesRemainDeferred();
    void typedQueriesDefaultConstructAndAssign();
};

void TestQtLinqLazy::stagesEvaluateInWrittenOrder() {
  QList<QString> calls;
  const auto query = qlinq::from(QList<int>{1, 2, 3, 4, 5, 6, 7, 8})
                       .where([&](int item) {
                         calls.append(QStringLiteral("even %1").arg(item));
                         return item % 2 == 0;
                       })
                       .select([&](int item) {
                         calls.append(QStringLiteral("add %1").arg(item));
                         return item + 1;
                       })
                       .where([&](int item) {
                         calls.append(QStringLiteral("large %1").arg(item));
                         return item >= 5;
                       })
                       .take(2)
                       .select([&](int item) {
                         calls.append(QStringLiteral("double %1").arg(item));
                         return item * 2;
                       });

  QVERIFY(calls.isEmpty());
  QCOMPARE(query.toList(), QList<int>({10, 14}));
  QCOMPARE(calls, QList<QString>({QStringLiteral("even 1"), QStringLiteral("even 2"), QStringLiteral("add 2"),
                                 QStringLiteral("large 3"), QStringLiteral("even 3"), QStringLiteral("even 4"),
                                 QStringLiteral("add 4"), QStringLiteral("large 5"), QStringLiteral("double 5"),
                                 QStringLiteral("even 5"), QStringLiteral("even 6"), QStringLiteral("add 6"),
                                 QStringLiteral("large 7"), QStringLiteral("double 7")}));
}

void TestQtLinqLazy::boundsAndTerminalsShortCircuit() {
  QList<int> visited;
  const auto observed = qlinq::from(QList<int>{1, 2, 3, 4, 5, 6}).where([&](int item) {
    visited.append(item);
    return true;
  });

  QVERIFY(observed.take(0).toList().isEmpty());
  QVERIFY(observed.whereTake([](int) { return true; }, -1).toList().isEmpty());
  QVERIFY(visited.isEmpty());

  QVERIFY(observed.any([](int item) { return item == 3; }));
  QCOMPARE(visited, QList<int>({1, 2, 3}));
  visited.clear();

  QVERIFY(!observed.all([](int item) { return item < 3; }));
  QCOMPARE(visited, QList<int>({1, 2, 3}));
  visited.clear();

  QCOMPARE(observed.skip(1).first([](int item) { return item > 3; }), 4);
  QCOMPARE(visited, QList<int>({1, 2, 3, 4}));
  visited.clear();

  const auto bounded = observed.take(3).where([](int item) { return item == 3; });
  QCOMPARE(bounded.toList(), QList<int>({3}));
  QCOMPARE(visited, QList<int>({1, 2, 3}));
}

void TestQtLinqLazy::nestedQueriesPropagateShortCircuit() {
  QList<int> outer_visits;
  QList<int> inner_visits;
  const auto query = qlinq::from(QList<int>{1, 2, 3})
                       .selectMany([&](int prefix) {
                         outer_visits.append(prefix);
                         return qlinq::from(QList<int>{prefix * 10, prefix * 10 + 1}).select([&](int item) {
                           inner_visits.append(item);
                           return item;
                         });
                       })
                       .skip(2)
                       .take(1);

  QVERIFY(outer_visits.isEmpty());
  QVERIFY(inner_visits.isEmpty());
  QCOMPARE(query.toList(), QList<int>({20}));
  QCOMPARE(outer_visits, QList<int>({1, 2}));
  QCOMPARE(inner_visits, QList<int>({10, 11, 20}));
}

void TestQtLinqLazy::bufferingStagesDeferAndPreserveOrder() {
  QList<QString> visited;
  int key_calls = 0;
  const auto query = qlinq::from(records())
                       .where([&](const Record& item) {
                         visited.append(item.title);
                         return true;
                       })
                       .orderBy([&](const Record& item) {
                         ++key_calls;
                         return item.rank;
                       })
                       .select([](const Record& item) -> const QString& { return item.title; });

  QVERIFY(query.take(0).toList().isEmpty());
  QVERIFY(visited.isEmpty());
  QCOMPARE(key_calls, 0);
  const QList<QString> sorted_prefix{QStringLiteral("Dee"), QStringLiteral("Ben"), QStringLiteral("Cal")};
  const QList<QString> source_order{QStringLiteral("Ada"), QStringLiteral("Ben"), QStringLiteral("Cal"),
                                    QStringLiteral("Dee")};
  QCOMPARE(query.take(3).toList(), sorted_prefix);
  QCOMPARE(visited, source_order);
  QVERIFY(key_calls > 0);
  QCOMPARE(query.reverse().take(2).toList(), QList<QString>({QStringLiteral("Ada"), QStringLiteral("Cal")}));
}

void TestQtLinqLazy::boundedOrderingPreservesStableTies() {
  struct GreaterOnly {
      int rank;
      bool operator>(const GreaterOnly& other) const { return rank > other.rank; }
  };

  constexpr int length = 160;
  constexpr int bound = 13;
  constexpr int rank_count = 17;
  const auto rank = [rank_count](int item) { return item % rank_count; };
  QList<int> input;
  for (int item = 0; item < length; ++item) {
    input.append(item);
  }

  QList<int> ascending;
  QList<int> descending;
  for (int key = 0; key < rank_count; ++key) {
    for (int item : std::as_const(input)) {
      if (rank(item) == key && ascending.size() < bound) {
        ascending.append(item);
      }
      if (rank(item) == rank_count - 1 - key && descending.size() < bound) {
        descending.append(item);
      }
    }
  }

  auto sorted = qlinq::from(input).orderBy(rank);
  QCOMPARE(sorted.take(bound).toList(), ascending);
  auto reversed_order = qlinq::from(input).orderByDescending([&](int item) { return GreaterOnly{rank(item)}; });
  QCOMPARE(reversed_order.take(bound).toList(), descending);

  const auto first = sorted.begin();
  std::iter_swap(first, first + 1);
  std::iter_swap(ascending.begin(), ascending.begin() + 1);
  QCOMPARE(std::as_const(sorted).take(bound).toList(), ascending);
}

void TestQtLinqLazy::temporaryAndOriginalListLifetimes() {
  auto input = records();
  const auto captured = qlinq::from(input)
                          .where([](const Record& item) { return item.rank == 1; })
                          .select([](const Record& item) -> const QString& { return item.title; });
  input[1].title = QStringLiteral("Changed");
  input.clear();

  QCOMPARE(captured.toList(), QList<QString>({QStringLiteral("Ben"), QStringLiteral("Cal")}));

  const auto returned = [] {
    return qlinq::from(records()).skip(2).select([suffix = QStringLiteral("!")](const Record& item) {
      return item.title + suffix;
    });
  }();
  QCOMPARE(returned.toList(), QList<QString>({QStringLiteral("Cal!"), QStringLiteral("Dee!")}));

  const auto owned_payload = qlinq::from(records())
                               .select([](const Record& item) -> const std::string& { return item.payload; })
                               .first();
  QVERIFY(owned_payload == std::string(80, 'a'));
}

void TestQtLinqLazy::repeatAndBranchFromOneQuery() {
  int visits = 0;
  const auto query = qlinq::from(QList<int>{1, 1, 2, 2, 3, 3, 4}).where([&](int item) {
    ++visits;
    return item != 3;
  }).distinct();

  const auto prefix = query.take(2);
  const auto suffix = query.skip(1);
  const auto copy = query;
  QCOMPARE(visits, 0);
  QCOMPARE(prefix.toList(), QList<int>({1, 2}));
  QCOMPARE(visits, 3);
  QCOMPARE(suffix.toList(), QList<int>({2, 4}));
  QCOMPARE(visits, 10);
  QCOMPARE(copy.toList(), QList<int>({1, 2, 4}));
  QCOMPARE(query.toList(), QList<int>({1, 2, 4}));
  QCOMPARE(visits, 24);
}

void TestQtLinqLazy::projectedExtremaOwnWinningKey() {
  const auto query = qlinq::from(records());
  QList<QString> visited;
  QString titleScratch;
  const auto projectTitle = [&](const Record& item) -> const QString& {
    visited.append(item.title);
    titleScratch = item.title;
    return titleScratch;
  };

  QCOMPARE(query.min(projectTitle).value(), QStringLiteral("Ada"));
  QCOMPARE(visited, QList<QString>({QStringLiteral("Ada"), QStringLiteral("Ben"),
                                   QStringLiteral("Cal"), QStringLiteral("Dee")}));

  std::string payloadScratch;
  const auto projectPayload = [&](const Record& item) -> const std::string& {
    payloadScratch = item.title == QStringLiteral("Ben") ? std::string(80, 'z') : item.payload;
    return payloadScratch;
  };
  QVERIFY(query.max(projectPayload).value() == std::string(80, 'z'));
}

void TestQtLinqLazy::callableStateAcrossTraversals() {
  const auto copyable = qlinq::from(QList<int>{1, 2, 3}).where([calls = 0](int) mutable {
    return ++calls <= 2;
  });
  QCOMPARE(copyable.toList(), QList<int>({1, 2}));
  QCOMPARE(copyable.toList(), QList<int>({1, 2}));

  const auto move_only = qlinq::from(QList<int>{0, 0}).select([calls = std::make_unique<int>(0)](int) mutable {
    return ++*calls;
  }).take(1);
  QCOMPARE(move_only.toList(), QList<int>({1}));
  QCOMPARE(move_only.toList(), QList<int>({2}));
}

void TestQtLinqLazy::moveOnlySelectorsAndConstReferenceOverloads() {
  struct Selector {
      double operator()(const int& item) const { return item + 0.5; }
      int operator()(int&& item) const { return item; }
  };

  const auto selected = qlinq::from(records())
                          .where([rank = std::make_unique<int>(1)](const Record& item) mutable {
                            return item.rank == *rank;
                          })
                          .select([offset = std::make_unique<int>(2)](const Record& item) mutable {
                            return item.rank + *offset;
                          })
                          .select(Selector{});

  static_assert(std::is_same_v<typename decltype(selected)::value_type, double>);
  QCOMPARE(selected.toList(), QList<double>({3.5, 3.5}));
  QCOMPARE(selected.toList(), QList<double>({3.5, 3.5}));
}

void TestQtLinqLazy::exceptionsOccurOnlyOnEvaluation() {
  QList<int> visited;
  const auto query = qlinq::from(QList<int>{1, 2, 3, 4}).select([&](int item) {
    visited.append(item);
    if (item == 3) {
      throw std::runtime_error("projection failed");
    }
    return item;
  });

  QVERIFY(visited.isEmpty());
  QCOMPARE(query.take(2).toList(), QList<int>({1, 2}));
  visited.clear();
  QVERIFY_EXCEPTION_THROWN(query.toList(), std::runtime_error);
  QCOMPARE(visited, QList<int>({1, 2, 3}));
  QCOMPARE(query.take(1).toList(), QList<int>({1}));
}

void TestQtLinqLazy::iteratorsWorkWithStandardAlgorithms() {
  auto query = qlinq::from(QList<int>{1, 2, 3, 4}).where([](int item) { return item % 2 == 0; });
  auto found = std::find(query.begin(), query.end(), 4);
  QVERIFY(found != query.end());
  QCOMPARE(*found, 4);
  *found = 7;
  QCOMPARE(query.toList(), QList<int>({2, 7}));
  QCOMPARE(query.select([](int item) { return item * 2; }).toList(), QList<int>({4, 14}));

  const auto& const_query = query;
  const auto missing = std::find(const_query.begin(), const_query.end(), 3);
  QVERIFY(missing == const_query.end());
  QCOMPARE(QList<int>(const_query.begin(), const_query.end()), QList<int>({2, 7}));
}

void TestQtLinqLazy::factoryAndTerminalTypes() {
  const auto query = qlinq::Query<Record>::from(records());
  static_assert(std::is_same_v<decltype(query), const qlinq::Query<Record>>);
  static_assert(std::is_same_v<decltype(query.toList()), QList<Record>>);
  static_assert(std::is_same_v<decltype(query.firstOrDefault()), std::optional<Record>>);
  static_assert(std::is_same_v<decltype(query.count()), int>);

  const auto titles = query.select([](const Record& item) { return item.title; });
  const auto groups = titles.groupBy([](const QString& title) { return title.at(0); });
  static_assert(std::is_same_v<decltype(groups), const QHash<QChar, QList<QString>>>);
  QCOMPARE(groups.value(QChar('B')), QList<QString>({QStringLiteral("Ben")}));
}

void TestQtLinqLazy::explicitQueryVariablesRemainDeferred() {
  int visits = 0;
  const auto staged = qlinq::from(QList<int>{1, 2, 3, 4, 5}).where([&](int item) {
    ++visits;
    return item % 2 == 0;
  }).select([](int item) { return item * 10; });
  const qlinq::Query<int> initialized = staged;
  qlinq::Query<int> assigned;
  assigned = staged.take(1);
  QCOMPARE(visits, 0);
  QCOMPARE(initialized.first(), 20);
  QCOMPARE(visits, 2);
  QCOMPARE(assigned.toList(), QList<int>({20}));
  QCOMPARE(visits, 4);

  const qlinq::Query<int> owned = qlinq::from(QList<int>{10, 20}).select([n = std::make_unique<int>(7)](int item) {
    return item + *n;
  });
  QCOMPARE(owned.toList(), QList<int>({17, 27}));
}

void TestQtLinqLazy::typedQueriesDefaultConstructAndAssign() {
  struct AtLeast {
      const int threshold;
      int& visits;

      bool operator()(int item) const {
        ++visits;
        return item >= threshold;
      }
  };

  int visits = 0;
  const auto make_query = [&](QList<int> source, int threshold) {
    return qlinq::from(std::move(source)).where(AtLeast{threshold, visits}).take(2);
  };
  using TypedQuery = decltype(make_query(QList<int>{}, 0));
  static_assert(std::is_default_constructible_v<TypedQuery>);
  static_assert(std::is_copy_assignable_v<TypedQuery>);
  static_assert(std::is_move_assignable_v<TypedQuery>);

  TypedQuery empty;
  QVERIFY(empty.isEmpty());
  QVERIFY(empty.toList().isEmpty());

  auto destination = make_query(QList<int>{1, 2, 3}, 2);
  const auto replacement = make_query(QList<int>{4, 5, 6}, 4);
  destination = replacement;
  QCOMPARE(visits, 0);
  QCOMPARE(destination.toList(), QList<int>({4, 5}));
  QCOMPARE(visits, 2);
  QCOMPARE(replacement.toList(), QList<int>({4, 5}));
  QCOMPARE(visits, 4);

  auto moved = make_query(QList<int>{7, 8, 9}, 7);
  *moved.begin() = 70;
  QCOMPARE(visits, 6);
  destination = std::move(moved);
  QCOMPARE(destination.toList(), QList<int>({70, 8}));
  const auto& alias = destination;
  destination = alias;
  QCOMPARE(destination.toList(), QList<int>({70, 8}));
  QCOMPARE(visits, 6);

  destination = empty;
  QVERIFY(destination.toList().isEmpty());
  QCOMPARE(visits, 6);
}

QTEST_APPLESS_MAIN(TestQtLinqLazy)
#include "tst_qtlinq_lazy.moc"
