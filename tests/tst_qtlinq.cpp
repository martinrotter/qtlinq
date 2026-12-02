// For license of this file, see <project-root-folder>/LICENSE.md.

#include <qtlinq/qtlinq.h>

#include <QList>
#include <QString>
#include <QUuid>
#include <QVector>
#include <QtTest>

#include <limits>

using namespace qlinq;

// Helper types for tests
struct Person {
    QString name;
    int age;

    bool operator==(const Person& other) const {
      return name == other.name && age == other.age;
    }
};

struct Animal {
    virtual ~Animal() = default;
};
struct Dog : Animal {};
struct Cat : Animal {};

class TestQtLinq : public QObject {
    Q_OBJECT

  private slots:
    void basics_size_count_empty();
    void where_and_select();
    void whereTake_short_circuits();
    void selectMany_flatten();
    void flatten_nested_lists();
    void selector_types_follow_const_references();
    void keyed_queries_own_reference_keys();
    void groupBy_mixed_integer_keys();
    void take_and_skip();
    void orderBy_and_orderByDescending();
    void ordering_preserves_input_order_for_tied_keys();
    void any_and_all();
    void any_direct_short_circuits();
    void min_max_basic();
    void min_max_selector();
    void minBy_maxBy();
    void count_value();
    void for_each_accumulate();
    void distinct_basic();
    void distinct_keeps_first_values_outside_dense_range();
    void distinctBy_keeps_first_uuid_key();
    void distinctBy_keeps_outlying_integer_keys();
    void reverse_basic();
    void sum_selector();
    void first_basic();
    void first_predicate();
    void first_throws_on_empty();
    void first_predicate_throws_when_not_found();
    void firstOrDefault_basic();
    void firstOrDefault_predicate();
    void aggregate_basic();
    void ofType_pointer_polymorphic();
    void ofType_same_pointer_type();
    void range_based_for_iteration();
    void const_query_iteration();
};

// ------------------- TEST IMPLEMENTATIONS -------------------

void TestQtLinq::basics_size_count_empty() {
  QList<int> xs;
  auto q = from(xs);

  QCOMPARE(q.count(), 0);
  QVERIFY(q.isEmpty());

  QList<int> ys{1, 2, 3};
  auto q2 = from(ys);

  QCOMPARE(q2.count(), 3);
  QVERIFY(!q2.isEmpty());
}

void TestQtLinq::where_and_select() {
  QList<int> xs{1, 2, 3, 4, 5, 6};

  auto q = from(xs)
             .where([](int x) {
               return x % 2 == 0;
             })
             .select([](int x) {
               return x * 10;
             });

  auto list = q.toList();
  QCOMPARE(list, QList<int>({20, 40, 60}));
}

void TestQtLinq::whereTake_short_circuits() {
  const Person first{QStringLiteral("Ada"), 28};
  const Person second{QStringLiteral("Lin"), 35};
  const QList<Person> people{first, {QStringLiteral("Sam"), 16}, second, {QStringLiteral("Kim"), 48}};
  QList<QString> visited;
  const auto adult = [&](const Person& person) {
    visited.append(person.name);
    return person.age >= 18;
  };
  const auto query = from(people);

  QVERIFY(query.whereTake(adult, 0).isEmpty());
  QVERIFY(visited.isEmpty());
  QCOMPARE(query.whereTake(adult, 2).toList(), QList<Person>({first, second}));
  QCOMPARE(visited, QList<QString>({first.name, QStringLiteral("Sam"), second.name}));
}

void TestQtLinq::selectMany_flatten() {
  QList<QList<int>> nested{{1, 2}, {3}, {4, 5}};

  auto flat = from(nested)
                .selectMany([](const QList<int>& l) {
                  return l;
                })
                .toList();

  QCOMPARE(flat, QList<int>({1, 2, 3, 4, 5}));
}

void TestQtLinq::flatten_nested_lists() {
  const Person first{QStringLiteral("Ada"), 28};
  const Person second{QStringLiteral("Lin"), 35};
  QList<Person> people{first, second};
  auto& previousSlot = people[0];
  const QList<QList<Person>> nested{{}, people, {}, people};

  const auto flattened = from(nested).flatten().toList();
  previousSlot.name = QStringLiteral("Changed");

  QCOMPARE(flattened, QList<Person>({first, second, first, second}));
  QVERIFY(from(QList<QList<Person>>{{}, {}}).flatten().isEmpty());
}

void TestQtLinq::selector_types_follow_const_references() {
  struct ScalarSelector {
      double operator()(const int& value) const {
        return value + 0.5;
      }

      int operator()(int&& value) const {
        return value;
      }
  };
  struct Range {
      QList<double> values;

      auto begin() & {
        return values.begin();
      }

      auto end() & {
        return values.end();
      }
  };
  struct SequenceSelector {
      Range operator()(const int& value) const {
        return {{value + 0.5, value + 0.75}};
      }

      QList<int> operator()(int&& value) const {
        return {value};
      }
  };

  const auto query = from(QList<int>{1, 3});
  QCOMPARE(query.select(ScalarSelector{}).toList(), QList<double>({1.5, 3.5}));
  QCOMPARE(query.selectMany(SequenceSelector{}).toList(), QList<double>({1.5, 1.75, 3.5, 3.75}));
  QCOMPARE(query.min(ScalarSelector{}).value(), 1.5);
  QCOMPARE(query.max(ScalarSelector{}).value(), 3.5);
  QCOMPARE(query.sum(ScalarSelector{}), 5.0);
}

void TestQtLinq::keyed_queries_own_reference_keys() {
  const auto key = [](const Person& person) -> const QString& {
    return person.name;
  };
  const QList<Person> people{{QStringLiteral("A"), 1}, {QStringLiteral("B"), 2}, {QStringLiteral("A"), 3}};
  auto grouped = from(people).groupBy(key);
  QCOMPARE(grouped.size(), 2);
  QCOMPARE(grouped.value(QStringLiteral("A")), QList<Person>({people.at(0), people.at(2)}));
  QCOMPARE(grouped.value(QStringLiteral("B")), QList<Person>({people.at(1)}));
  QCOMPARE(from(people).distinctBy(key).toList(), QList<Person>({people.at(0), people.at(1)}));
}

void TestQtLinq::groupBy_mixed_integer_keys() {
  const int keys[] = {31, -1, 0, 32};
  QList<Person> people;
  QHash<int, QList<Person>> expected;
  for (int i = 0; i < 160; ++i) {
    const Person person{QString::number(i), keys[i % 4]};
    people.append(person);
    expected[person.age].append(person);
  }
  int calls = 0;
  const auto groups = from(people).groupBy([&](const Person& person) {
    ++calls;
    return person.age;
  });
  QCOMPARE(groups, expected);
  QCOMPARE(calls, 160);
}

void TestQtLinq::take_and_skip() {
  QList<int> xs{1, 2, 3, 4, 5};

  auto taken = from(xs).take(3).toList();
  auto skipped = from(xs).skip(2).toList();

  QCOMPARE(taken, QList<int>({1, 2, 3}));
  QCOMPARE(skipped, QList<int>({3, 4, 5}));
}

void TestQtLinq::orderBy_and_orderByDescending() {
  QList<int> xs{5, 3, 1, 4, 2};

  auto asc = from(xs)
               .orderBy([](int x) {
                 return x;
               })
               .toList();
  auto desc = from(xs)
                .orderByDescending([](int x) {
                  return x;
                })
                .toList();

  QCOMPARE(asc, QList<int>({1, 2, 3, 4, 5}));
  QCOMPARE(desc, QList<int>({5, 4, 3, 2, 1}));
}

void TestQtLinq::ordering_preserves_input_order_for_tied_keys() {
  constexpr int item_count = 128;
  static constexpr int key_count = 5;
  QList<int> ids;
  for (int id = 0; id < item_count; ++id) {
    ids.append(id);
  }

  QList<int> ascending;
  QList<int> descending;
  for (int key = 0; key < key_count; ++key) {
    for (int id = key; id < item_count; id += key_count) {
      ascending.append(id);
    }
    for (int id = key_count - key - 1; id < item_count; id += key_count) {
      descending.append(id);
    }
  }

  const auto query = from(ids);
  const auto key = [](int id) { return id % key_count; };
  QCOMPARE(query.orderBy(key).toList(), ascending);
  QCOMPARE(query.orderByDescending(key).toList(), descending);
}

void TestQtLinq::any_and_all() {
  QList<int> xs{2, 4, 6};

  auto q = from(xs);

  QVERIFY(q.all([](int x) {
    return x % 2 == 0;
  }));
  QVERIFY(!q.any([](int x) {
    return x % 2 == 1;
  }));
}

void TestQtLinq::any_direct_short_circuits() {
  const QList<Person> people{{QStringLiteral("Ada"), 17}, {QStringLiteral("Lin"), 30}, {QStringLiteral("Sam"), 42}};
  QList<QString> visited;
  const auto adult = [&](const Person& person) {
    visited.append(person.name);
    return person.age >= 18;
  };

  QVERIFY(!qlinq::any(QList<Person>{}, adult));
  QVERIFY(visited.isEmpty());
  QVERIFY(qlinq::any(people, adult));
  QCOMPARE(visited, QList<QString>({people.at(0).name, people.at(1).name}));
}

void TestQtLinq::min_max_basic() {
  QList<int> xs{5, 1, 9, 3};

  auto q = from(xs);

  QCOMPARE(q.min().value(), 1);
  QCOMPARE(q.max().value(), 9);
}

void TestQtLinq::min_max_selector() {
  QList<Person> people{{"A", 30}, {"B", 20}, {"C", 40}};

  auto q = from(people);

  auto youngest = q.min([](const auto& p) {
    return p.age;
  });
  auto oldest = q.max([](const auto& p) {
    return p.age;
  });

  QCOMPARE(youngest.value(), 20);
  QCOMPARE(oldest.value(), 40);
}

void TestQtLinq::minBy_maxBy() {
  QList<Person> people{{"A", 30}, {"B", 20}, {"C", 40}};

  auto q = from(people);

  auto youngest = q.minBy([](const Person& p) {
    return p.age;
  });
  auto oldest = q.maxBy([](const Person& p) {
    return p.age;
  });

  QCOMPARE(youngest.value().name, QString("B"));
  QCOMPARE(oldest.value().name, QString("C"));
}

void TestQtLinq::count_value() {
  QList<int> xs{1, 2, 3, 2, 2};

  auto q = from(xs);

  QCOMPARE(q.count(), 5);
  QCOMPARE(q.count(2), 3);
}

void TestQtLinq::for_each_accumulate() {
  QList<int> xs{1, 2, 3};

  int sum = 0;
  from(xs).for_each([&](int x) {
    sum += x;
  });

  QCOMPARE(sum, 6);
}

void TestQtLinq::distinct_basic() {
  QList<int> xs{1, 2, 2, 3, 1, 4, 4, 5};

  auto d = from(xs).distinct().toList();

  QCOMPARE(d, QList<int>({1, 2, 3, 4, 5}));
}

void TestQtLinq::distinct_keeps_first_values_outside_dense_range() {
  QList<int> values;
  for (int i = -2048; i < -1920; ++i) {
    values.append(i);
  }
  const auto minimum = (std::numeric_limits<int>::min)();
  const auto maximum = (std::numeric_limits<int>::max)();
  const auto expected = values + QList<int>{-3, 5, maximum, 7, minimum, -5};
  values.append(QList<int>{-2001, -3, 5, -3, maximum, -3, 7, maximum, minimum, 7});
  for (int i = 0; i < 512; ++i) {
    values.append(-5);
  }

  QCOMPARE(from(values).distinct().toList(), expected);

  QList<int> few_keys;
  for (int i = 0; i < 512; ++i) {
    few_keys.append(i < 128 ? -1 : i % 3);
  }
  few_keys.append(QList<int>{maximum, 2, maximum, 0, minimum});
  QCOMPARE(from(few_keys).distinct().toList(), QList<int>({-1, 2, 0, 1, maximum, minimum}));
}

void TestQtLinq::distinctBy_keeps_first_uuid_key() {
  const QUuid base(123, 123, 123, 0x80, 2, 3, 4, 5, 6, 7, 8);
  auto different_variant = base;
  different_variant.data4[0] = 0xc0;
  auto different_last_byte = base;
  different_last_byte.data4[7] = 9;
  const QList<QUuid> keys{QUuid{}, base, different_last_byte, base, different_variant, QUuid{}};
  const QList<Person> people{{QStringLiteral("Ada"), 0}, {QStringLiteral("Lin"), 1}, {QStringLiteral("Kim"), 2},
                             {QStringLiteral("Sam"), 3}, {QStringLiteral("Jo"), 4}, {QStringLiteral("Alex"), 5}};
  const auto selected = from(people).distinctBy([&](const Person& person) -> const QUuid& {
    return keys.at(person.age);
  }).toList();
  QCOMPARE(selected, QList<Person>({people.at(0), people.at(1), people.at(2), people.at(4)}));
}

void TestQtLinq::distinctBy_keeps_outlying_integer_keys() {
  QList<Person> people;
  for (int i = 0; i < 640; ++i) {
    people.append({QString::number(i), i});
  }

  for (int key_count : {3, 130}) {
    QList<int> visited;
    const auto selected = from(people).distinctBy([&](const Person& person) {
      const auto i = person.age;
      visited.append(i);
      if (i == 132 || i == 135) {
        return (std::numeric_limits<int>::max)();
      }
      if (i == 133 || i == 137) {
        return (std::numeric_limits<int>::min)();
      }
      return i % key_count - 65;
    }).toList();

    QCOMPARE(selected, people.mid(0, key_count) + QList<Person>({people.at(132), people.at(133)}));
    QCOMPARE(visited.size(), people.size());
    for (int i = 0; i < visited.size(); ++i) {
      QCOMPARE(visited.at(i), i);
    }
  }
}

void TestQtLinq::reverse_basic() {
  QList<int> xs{1, 2, 3};

  auto r = from(xs).reverse().toList();

  QCOMPARE(r, QList<int>({3, 2, 1}));
}

void TestQtLinq::sum_selector() {
  QList<Person> people{{"A", 1}, {"B", 2}, {"C", 3}};

  auto q = from(people);

  QCOMPARE(q.sum([](const Person& p) {
    return p.age;
  }),
           6);
}

void TestQtLinq::first_basic() {
  QList<int> xs{10, 20, 30};

  auto v = from(xs).first();

  QCOMPARE(v, 10);
}

void TestQtLinq::first_predicate() {
  QList<int> xs{1, 3, 4, 6};

  auto v = from(xs).first([](int x) {
    return x % 2 == 0;
  });

  QCOMPARE(v, 4);
}

void TestQtLinq::first_throws_on_empty() {
  QList<int> empty;

  QVERIFY_EXCEPTION_THROWN(from(empty).first(), std::runtime_error);
}

void TestQtLinq::first_predicate_throws_when_not_found() {
  QList<int> xs{1, 3, 5};

  QVERIFY_EXCEPTION_THROWN(from(xs).first([](int x) {
    return x % 2 == 0;
  }),
                           std::runtime_error);
}

void TestQtLinq::firstOrDefault_basic() {
  QList<int> xs{5, 10};

  auto v = from(xs).firstOrDefault();
  QVERIFY(v.has_value());
  QCOMPARE(v.value(), 5);
}

void TestQtLinq::firstOrDefault_predicate() {
  QList<int> xs{1, 3, 4};

  auto v = from(xs).firstOrDefault([](int x) {
    return x % 2 == 0;
  });
  QVERIFY(v.has_value());
  QCOMPARE(v.value(), 4);
}

void TestQtLinq::aggregate_basic() {
  QList<int> xs{1, 2, 3, 4};

  int product = from(xs).aggregate(1, [](int acc, int x) {
    return acc * x;
  });

  QCOMPARE(product, 24);
}

// -------------------- ofType Tests --------------------

void TestQtLinq::ofType_pointer_polymorphic() {
  QList<Animal*> animals;
  animals.append(new Dog());
  animals.append(new Cat());
  animals.append(new Dog());

  auto q = from(animals);

  auto dogs = q.ofType<Dog*>().toList();
  auto cats = q.ofType<Cat*>().toList();

  QCOMPARE(dogs.size(), 2);
  QCOMPARE(cats.size(), 1);

  for (Animal* a : animals) {
    delete a;
  }
}

void TestQtLinq::ofType_same_pointer_type() {
  QList<Dog*> dogs;
  dogs.append(new Dog());
  dogs.append(new Dog());

  auto q = from(dogs);

  auto same = q.ofType<Dog*>().toList();
  QCOMPARE(same.size(), 2);

  for (Dog* d : dogs) {
    delete d;
  }
}

// -------------------- for-range tests --------------------

void TestQtLinq::range_based_for_iteration() {
  QList<int> xs{1, 2, 3, 4};

  int sum = 0;
  for (int v : from(xs).where([](int n) {
         return n % 2 == 0;
       })) {
    sum += v;
  }

  QCOMPARE(sum, 6);
}

void TestQtLinq::const_query_iteration() {
  QList<int> xs{5, 10, 15};

  const auto q = from(xs);
  int sum = 0;

  for (const int& v : q) {
    sum += v;
  }

  QCOMPARE(sum, 30);
}

QTEST_APPLESS_MAIN(TestQtLinq)
#include "tst_qtlinq.moc"
