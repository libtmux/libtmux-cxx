#pragma once

// Value-semantic filter expressions over explicit snapshots.
//
// An expression owns every operand it compares against, so it can outlive the
// call that built it and can be stored, copied, and later translated. It is
// deliberately not an expression template: the node set is a closed variant, so
// the same value that filters a range in memory can be inspected and, later,
// compiled to a tmux `-f` format string.

#include "libtmux/abi.hpp"
#include "libtmux/lowered_node.hpp"
#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN

template <typename Kind> class EntityId;

/// How a text field is compared. `iequals` folds case; the rest do not.
enum class StringOp : std::uint8_t {
  equals,
  iequals,
  contains,
  starts_with,
  ends_with
};
/// tmux renders a count, a size and an index as text. Comparing them as text
/// puts "9" after "10", so a numeric field is its own kind with its own
/// operations rather than a string field a caller must remember to convert.
/// How a numeric field is compared, on the value rather than on its text.
enum class NumberOp : std::uint8_t {
  equals,
  not_equals,
  less,
  less_equal,
  greater,
  greater_equal
};
/// Whether a group's operands must all hold or any one of them.
enum class Combine : std::uint8_t { conjunction, disjunction };

/// A field is a named accessor: the name is what a future tmux-format lowering
/// needs, the accessor is what in-memory evaluation needs.
///
/// The two halves are only as consistent as whoever paired them, and nothing in
/// the type system pairs them. A field naming `pane_title` while reading
/// `pane_current_command` evaluates one way in memory and lowers to another,
/// and the built-in handles avoid that only by taking their name from the
/// entity's own `kFields` array rather than spelling it again.
///
/// Which is enough here and not enough everywhere. A caller may build a field
/// however they like and get whatever they built — their process, their
/// predicate. What must not follow is a forged pairing crossing a process
/// boundary, so a document arriving from anywhere else is resolved by name
/// against what this library actually queries, and a name it does not know is
/// refused rather than evaluated to nothing. That check lives with the wire
/// format, in the JSON integration, because it is the boundary that needs it.
template <typename Entity> struct StringField {
  std::string_view name;
  std::string_view (*read)(const Entity&);
};

/// A flag on an entity, named for the expression and read through a function
/// pointer rather than a member pointer so the same descriptor works for a
/// field computed from several tmux tokens.
template <typename Entity> struct BoolField {
  std::string_view name;
  bool (*read)(const Entity&);
};

/// A numeric field on an entity, read as a number rather than as the text tmux
/// sends, so `9` orders before `10`.
template <typename Entity> struct NumberField {
  std::string_view name;
  long long (*read)(const Entity&);
};

/// A filter over one entity type, as a value.
///
/// Owns every operand it compares against, so it outlives the call that built
/// it and can be stored and copied. The node set is a closed variant rather
/// than an expression template, which is what lets the same value both filter
/// a range already in memory and be translated to a tmux `-f` format later.
template <typename Entity> class FilterExpr {
public:
  /// A text field compared against an operand this node owns.
  struct StringTest {
    StringField<Entity> field;
    StringOp op;
    std::string operand;
  };

  /// A flag compared against an expected value.
  struct BoolTest {
    BoolField<Entity> field;
    bool expected;
  };

  /// A numeric field compared against a number.
  struct NumberTest {
    NumberField<Entity> field;
    NumberOp op;
    long long operand;
  };

  /// Several expressions combined, all of them or any of them.
  struct Group {
    Combine combine;
    std::vector<FilterExpr> operands;
  };

  /// One expression inverted. Held indirectly because a node cannot contain
  /// itself by value.
  struct Negation {
    std::unique_ptr<FilterExpr> operand;
  };

  /// A relation crosses to another entity type, so its child expression cannot
  /// live in this variant. The node keeps the relation name and quantifier for
  /// inspection and owns the evaluation by value.
  struct RelationTest {
    std::string relation;
    int quantifier;
    std::function<bool(const Entity&)> evaluate;
    /// The child compares another entity, so it cannot live in this variant.
    /// Its lowered form can, which is what keeps a relation translatable.
    LoweredExpression child;
  };

  using Node = std::variant<StringTest, BoolTest, NumberTest, Group, Negation,
                            std::unique_ptr<RelationTest>>;

  explicit FilterExpr(Node node) : node_{std::move(node)} {}

  FilterExpr(const FilterExpr& other) : node_{clone(other.node_)} {}
  FilterExpr& operator=(const FilterExpr& other) {
    if (this != &other) {
      node_ = clone(other.node_);
    }
    return *this;
  }
  FilterExpr(FilterExpr&&) noexcept = default;
  FilterExpr& operator=(FilterExpr&&) noexcept = default;
  ~FilterExpr() = default;

  [[nodiscard]] bool operator()(const Entity& entity) const {
    return std::visit([&entity](const auto& node) { return evaluate(node, entity); },
                      node_);
  }

  [[nodiscard]] const Node& node() const noexcept { return node_; }

  [[nodiscard]] static FilterExpr combine(Combine mode, FilterExpr left,
                                          FilterExpr right) {
    std::vector<FilterExpr> operands;
    if (auto* left_group = std::get_if<Group>(&left.node_);
        left_group != nullptr && left_group->combine == mode) {
      operands = std::move(left_group->operands);
    } else {
      operands.reserve(2);
      operands.push_back(std::move(left));
    }
    if (auto* right_group = std::get_if<Group>(&right.node_);
        right_group != nullptr && right_group->combine == mode) {
      operands.reserve(operands.size() + right_group->operands.size());
      for (FilterExpr& operand : right_group->operands) {
        operands.push_back(std::move(operand));
      }
    } else {
      operands.push_back(std::move(right));
    }
    return FilterExpr{Group{mode, std::move(operands)}};
  }

private:
  static Node clone(const Node& node) {
    return std::visit(
        [](const auto& alternative) -> Node {
          using Alternative = std::decay_t<decltype(alternative)>;
          if constexpr (std::is_same_v<Alternative, Negation>) {
            return Negation{std::make_unique<FilterExpr>(*alternative.operand)};
          } else if constexpr (std::is_same_v<Alternative,
                                              std::unique_ptr<RelationTest>>) {
            return alternative ? std::make_unique<RelationTest>(*alternative)
                               : std::unique_ptr<RelationTest>{};
          } else {
            return alternative;
          }
        },
        node);
  }

  static bool evaluate(const StringTest& test, const Entity& entity) {
    const std::string_view value = test.field.read(entity);
    const std::string_view operand = test.operand;
    switch (test.op) {
    case StringOp::equals:
      return value == operand;
    case StringOp::iequals:
      return value.size() == operand.size() &&
             std::ranges::equal(value, operand, [](char left, char right) {
               return fold(left) == fold(right);
             });
    case StringOp::contains:
      return value.find(operand) != std::string_view::npos;
    case StringOp::starts_with:
      return value.starts_with(operand);
    case StringOp::ends_with:
      return value.ends_with(operand);
    }
    return false;
  }

  static bool evaluate(const BoolTest& test, const Entity& entity) {
    return test.field.read(entity) == test.expected;
  }

  static bool evaluate(const NumberTest& test, const Entity& entity) {
    const long long value = test.field.read(entity);
    switch (test.op) {
    case NumberOp::equals:
      return value == test.operand;
    case NumberOp::not_equals:
      return value != test.operand;
    case NumberOp::less:
      return value < test.operand;
    case NumberOp::less_equal:
      return value <= test.operand;
    case NumberOp::greater:
      return value > test.operand;
    case NumberOp::greater_equal:
      return value >= test.operand;
    }
    return false;
  }

  static bool evaluate(const Group& group, const Entity& entity) {
    // An empty conjunction is true and an empty disjunction is false, so a
    // group folded from no operands never silently matches everything.
    const auto matches = [&entity](const FilterExpr& operand) {
      return operand(entity);
    };
    return group.combine == Combine::conjunction
               ? std::ranges::all_of(group.operands, matches)
               : std::ranges::any_of(group.operands, matches);
  }

  static bool evaluate(const Negation& negation, const Entity& entity) {
    return !(*negation.operand)(entity);
  }

  static bool evaluate(const std::unique_ptr<RelationTest>& test,
                       const Entity& entity) {
    return test != nullptr && test->evaluate(entity);
  }

  static constexpr char fold(char value) noexcept {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
  }

  Node node_;
};

/// Whether `Type` is a type whose purpose is to name a character. `char` is
/// one; `signed char` and `unsigned char` (`int8_t`, `uint8_t`) are small
/// integers and are not.
template <typename Type>
inline constexpr bool is_character_type_v =
    std::same_as<Type, char> || std::same_as<Type, wchar_t> ||
    std::same_as<Type, char8_t> || std::same_as<Type, char16_t> ||
    std::same_as<Type, char32_t>;

/// What a flag field is compared with: a `bool`, and nothing that merely
/// converts to one. A pointer converts to `bool`, so `field == "false"` once
/// built a node that tested for true.
template <typename Type>
concept FlagOperand = std::same_as<Type, bool>;

/// What a numeric field is compared with: an integer that is neither a `bool`
/// nor a character type, and whose every value the field's `long long` holds.
/// A floating-point operand would be truncated, a character would become its
/// code, and an unsigned type as wide as `long long` could wrap to a negative
/// number, so none of them is an operand; `std::uint8_t` and `unsigned int`
/// are. A caller who means one of the refused types converts it first and owns
/// the conversion.
template <typename Type>
concept NumberOperand =
    std::integral<Type> && !std::same_as<Type, bool> && !is_character_type_v<Type> &&
    std::in_range<long long>(std::numeric_limits<Type>::max()) &&
    std::in_range<long long>(std::numeric_limits<Type>::min());

/// A typed field handle. Only the operations a field's type actually supports
/// are declared, so `pane::active.starts_with(...)` is a compile error rather
/// than a runtime surprise.
///
/// A handle also reads a row, so the same name serves as a ranges projection —
/// and a flag handle as a predicate — rather than a lambda that spells the
/// accessor a second time. `sort(panes, {}, pane::index)` then orders by the
/// number tmux rendered, where projecting the text puts `%10` before `%9`.
template <typename Entity> struct StringFieldHandle {
  StringField<Entity> field;

  [[nodiscard]] std::string_view
  operator()(const Entity& row LIBTMUX_LIFETIMEBOUND) const {
    return field.read(row);
  }
  std::string_view operator()(const Entity&&) const =
      LIBTMUX_DELETED("keep the entity alive while reading a string field");

  [[nodiscard]] FilterExpr<Entity> operator==(std::string_view operand) const {
    return make(StringOp::equals, operand);
  }
  [[nodiscard]] FilterExpr<Entity> operator!=(std::string_view operand) const {
    return !(*this == operand);
  }
  [[nodiscard]] FilterExpr<Entity> iequals(std::string_view operand) const {
    return make(StringOp::iequals, operand);
  }
  [[nodiscard]] FilterExpr<Entity> contains(std::string_view operand) const {
    return make(StringOp::contains, operand);
  }
  [[nodiscard]] FilterExpr<Entity> starts_with(std::string_view operand) const {
    return make(StringOp::starts_with, operand);
  }
  [[nodiscard]] FilterExpr<Entity> ends_with(std::string_view operand) const {
    return make(StringOp::ends_with, operand);
  }

private:
  [[nodiscard]] FilterExpr<Entity> make(StringOp op, std::string_view operand) const {
    return FilterExpr<Entity>{
        typename FilterExpr<Entity>::StringTest{field, op, std::string{operand}}};
  }
};

/// A typed entity-id field handle. Keeps the id kind intact across filter
/// comparisons and relation joins while still accepting plain text literals.
template <typename Entity, typename Kind> struct IdFieldHandle {
  StringField<Entity> field;

  [[nodiscard]] std::string_view
  operator()(const Entity& row LIBTMUX_LIFETIMEBOUND) const {
    return field.read(row);
  }
  std::string_view operator()(const Entity&&) const =
      LIBTMUX_DELETED("keep the entity alive while reading an id field");

  [[nodiscard]] constexpr StringFieldHandle<Entity> as_string_field() const noexcept {
    return {field};
  }

  [[nodiscard]] FilterExpr<Entity> operator==(const EntityId<Kind>& operand) const {
    return make(StringOp::equals, operand.value());
  }
  [[nodiscard]] FilterExpr<Entity> operator!=(const EntityId<Kind>& operand) const {
    return !(*this == operand);
  }
  template <typename OtherKind>
    requires(!std::same_as<OtherKind, Kind>)
  FilterExpr<Entity> operator==(const EntityId<OtherKind>&) const =
      LIBTMUX_DELETED("compare an id field only with its own EntityId kind");
  template <typename OtherKind>
    requires(!std::same_as<OtherKind, Kind>)
  FilterExpr<Entity> operator!=(const EntityId<OtherKind>&) const =
      LIBTMUX_DELETED("compare an id field only with its own EntityId kind");

  [[nodiscard]] FilterExpr<Entity> operator==(std::string_view operand) const {
    return make(StringOp::equals, operand);
  }
  [[nodiscard]] FilterExpr<Entity> operator!=(std::string_view operand) const {
    return !(*this == operand);
  }
  [[nodiscard]] FilterExpr<Entity> iequals(std::string_view operand) const {
    return make(StringOp::iequals, operand);
  }
  [[nodiscard]] FilterExpr<Entity> contains(std::string_view operand) const {
    return make(StringOp::contains, operand);
  }
  [[nodiscard]] FilterExpr<Entity> starts_with(std::string_view operand) const {
    return make(StringOp::starts_with, operand);
  }
  [[nodiscard]] FilterExpr<Entity> ends_with(std::string_view operand) const {
    return make(StringOp::ends_with, operand);
  }

private:
  [[nodiscard]] FilterExpr<Entity> make(StringOp op, std::string_view operand) const {
    return FilterExpr<Entity>{
        typename FilterExpr<Entity>::StringTest{field, op, std::string{operand}}};
  }
};

/// The value a numeric field name resolves to in an expression, whose
/// comparison operators build the node rather than comparing anything.
template <typename Entity> struct NumberFieldHandle {
  NumberField<Entity> field;

  [[nodiscard]] long long operator()(const Entity& row) const {
    return field.read(row);
  }

  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator==(Operand operand) const {
    return make(NumberOp::equals, operand);
  }
  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator!=(Operand operand) const {
    return make(NumberOp::not_equals, operand);
  }
  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator<(Operand operand) const {
    return make(NumberOp::less, operand);
  }
  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator<=(Operand operand) const {
    return make(NumberOp::less_equal, operand);
  }
  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator>(Operand operand) const {
    return make(NumberOp::greater, operand);
  }
  template <NumberOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator>=(Operand operand) const {
    return make(NumberOp::greater_equal, operand);
  }

private:
  [[nodiscard]] FilterExpr<Entity> make(NumberOp op, long long operand) const {
    return FilterExpr<Entity>{
        typename FilterExpr<Entity>::NumberTest{field, op, operand}};
  }
};

/// The value a flag's name resolves to in an expression. Converts to a filter
/// on its own, so naming the field is the same as testing it for true.
template <typename Entity> struct BoolFieldHandle {
  BoolField<Entity> field;

  [[nodiscard]] bool operator()(const Entity& row) const { return field.read(row); }

  [[nodiscard]] operator FilterExpr<Entity>() const {
    return FilterExpr<Entity>{typename FilterExpr<Entity>::BoolTest{field, true}};
  }
  template <FlagOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator==(Operand expected) const {
    return FilterExpr<Entity>{typename FilterExpr<Entity>::BoolTest{field, expected}};
  }
  template <FlagOperand Operand>
  [[nodiscard]] FilterExpr<Entity> operator!=(Operand expected) const {
    return *this == !expected;
  }
};

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator&&(FilterExpr<Entity> left,
                                            FilterExpr<Entity> right) {
  return FilterExpr<Entity>::combine(Combine::conjunction, std::move(left),
                                     std::move(right));
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator||(FilterExpr<Entity> left,
                                            FilterExpr<Entity> right) {
  return FilterExpr<Entity>::combine(Combine::disjunction, std::move(left),
                                     std::move(right));
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator!(FilterExpr<Entity> operand) {
  return FilterExpr<Entity>{typename FilterExpr<Entity>::Negation{
      std::make_unique<FilterExpr<Entity>>(std::move(operand))}};
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator&&(FilterExpr<Entity> left,
                                            BoolFieldHandle<Entity> right) {
  return std::move(left) && FilterExpr<Entity>{right};
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator&&(BoolFieldHandle<Entity> left,
                                            FilterExpr<Entity> right) {
  return FilterExpr<Entity>{left} && std::move(right);
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator||(FilterExpr<Entity> left,
                                            BoolFieldHandle<Entity> right) {
  return std::move(left) || FilterExpr<Entity>{right};
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator||(BoolFieldHandle<Entity> left,
                                            FilterExpr<Entity> right) {
  return FilterExpr<Entity>{left} || std::move(right);
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator!(BoolFieldHandle<Entity> operand) {
  return !FilterExpr<Entity>{operand};
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator&&(BoolFieldHandle<Entity> left,
                                            BoolFieldHandle<Entity> right) {
  return FilterExpr<Entity>{left} && FilterExpr<Entity>{right};
}

template <typename Entity>
[[nodiscard]] FilterExpr<Entity> operator||(BoolFieldHandle<Entity> left,
                                            BoolFieldHandle<Entity> right) {
  return FilterExpr<Entity>{left} || FilterExpr<Entity>{right};
}

/// The query vocabulary has a namespace of its own, so a caller composing views
/// can say where an adaptor came from without importing the whole library:
///
///   using namespace libtmux::tmuxq;
///   auto interesting = panes | matching(pane::active);
///
/// It is a home, not a second surface — `libtmux::matching` below names these
/// same functions, so there is one definition to reason about.
namespace tmuxq {

/// `matching(expr)` is a range adaptor closure so it composes with std views.
template <typename Entity> [[nodiscard]] auto matching(FilterExpr<Entity> expr) {
  return std::views::filter(
      [expr = std::move(expr)](const Entity& entity) { return expr(entity); });
}

/// A bare flag field is a complete question, so it adapts a range directly.
template <typename Entity> [[nodiscard]] auto matching(BoolFieldHandle<Entity> field) {
  return matching(FilterExpr<Entity>{field});
}

} // namespace tmuxq

using tmuxq::matching;

LIBTMUX_NAMESPACE_END
