#pragma once

#include <functional>
#include <tuple>

#include "libtmux/entities.hpp"
#include "libtmux_consumers/mcp.hpp"

namespace libtmux::mcp::detail {

enum class Minimum { unbounded, zero };

template <typename Getter> struct RowField {
  const char* name;
  Getter read;
  Minimum minimum{Minimum::unbounded};
};

// The snapshot can include this process's own control clients. Both wire
// fields use the client count observed by the catalog.
struct SessionRow {
  const Session& session;
  long long client_count;
};

inline constexpr auto session_fields = std::tuple{
    RowField{"attached", [](const SessionRow& row) { return row.client_count != 0; }},
    RowField{"client_count", &SessionRow::client_count, Minimum::zero},
    RowField{"id", [](const SessionRow& row) { return row.session.id(); }},
    RowField{"name", [](const SessionRow& row) { return row.session.name(); }},
    RowField{"path", [](const SessionRow& row) { return row.session.path(); }},
    RowField{"window_count",
             [](const SessionRow& row) { return row.session.window_count(); },
             Minimum::zero},
};

inline constexpr auto window_fields = std::tuple{
    RowField{"active", &Window::active},
    RowField{"height", &Window::height, Minimum::zero},
    RowField{"id", &Window::id},
    RowField{"index", &Window::index},
    RowField{"layout", [](const Window& window) { return window.layout(); }},
    RowField{"name", [](const Window& window) { return window.name(); }},
    RowField{"pane_count", &Window::pane_count, Minimum::zero},
    RowField{"session_id", &Window::session_id},
    RowField{"width", &Window::width, Minimum::zero},
};

inline constexpr auto pane_fields = std::tuple{
    RowField{"active", &Pane::active},
    RowField{"command", [](const Pane& pane) { return pane.command(); }},
    RowField{"dead", &Pane::dead},
    RowField{"height", &Pane::height, Minimum::zero},
    RowField{"id", &Pane::id},
    RowField{"index", &Pane::index, Minimum::zero},
    RowField{"path", [](const Pane& pane) { return pane.path(); }},
    RowField{"pid", &Pane::pid, Minimum::zero},
    RowField{"session_id", &Pane::session_id},
    RowField{"title", [](const Pane& pane) { return pane.title(); }},
    RowField{"width", &Pane::width, Minimum::zero},
    RowField{"window_id", &Pane::window_id},
};

template <typename Row, typename Fields>
StructuredValue encode_row(const Row& row, const Fields& fields) {
  StructuredValue::Object result;
  const auto add = [&](const auto& field) {
    const auto value = std::invoke(field.read, row);
    if constexpr (requires { value.value(); }) {
      result.emplace(field.name, value.value());
    } else {
      result.emplace(field.name, value);
    }
  };
  std::apply([&](const auto&... field) { (add(field), ...); }, fields);
  return result;
}

} // namespace libtmux::mcp::detail
