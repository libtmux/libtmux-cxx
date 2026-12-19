#pragma once

#include "backend.hpp"
#include "libtmux/command.hpp"
#include "libtmux/options.hpp"
#include "libtmux/server.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

LIBTMUX_NAMESPACE_BEGIN
namespace detail::server_internal {

[[nodiscard]] inline bool
refuses_feature(const std::shared_ptr<const detail::Backend>& backend,
                ServerFeature feature) noexcept {
  return backend != nullptr && backend->capabilities().refuses(feature);
}

[[nodiscard]] inline expected<std::string, CommandFailure>
run_with_policy(const std::shared_ptr<const detail::Backend>& backend,
                const CommandRequest& command) {
  const ExecutionPolicy& policy = backend->policy();
  return backend->run(command, policy.timeout, policy.output_limit);
}

[[nodiscard]] inline expected<std::vector<OptionEntry>, CommandFailure>
show_options_table(const std::shared_ptr<const detail::Backend>& backend,
                   std::vector<std::string> request, std::string_view target) {
  if (!target.empty()) {
    request.emplace_back("-t");
    request.emplace_back(target);
  }
  auto output = run_with_policy(backend, request);
  if (!output.has_value()) {
    return unexpected(output.error());
  }
  return parse_options(*output);
}

[[nodiscard]] inline expected<void, CommandFailure>
applied(expected<std::string, CommandFailure> reply) {
  if (!reply.has_value()) {
    return unexpected(reply.error());
  }
  return {};
}

[[nodiscard]] inline CommandFailure
unsupported_psmux_state(std::string_view operation) {
  return CommandFailure{.kind = FailureKind::unsupported,
                        .delivery = DeliveryStatus::not_started,
                        .exit_code = 0,
                        .diagnostic = "psmux cannot provide " + std::string{operation} +
                                      " through the typed API"};
}

} // namespace detail::server_internal
LIBTMUX_NAMESPACE_END
