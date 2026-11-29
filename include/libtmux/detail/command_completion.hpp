#pragma once

#include "libtmux/abi.hpp"
#include "libtmux/command.hpp"
#include "libtmux/expected.hpp"

#include <memory>
#include <optional>
#include <string>

LIBTMUX_NAMESPACE_BEGIN

class Server;
class CommandRuntime;

namespace detail {

class OperationRelay;

struct CommandCancellation final {
  std::shared_ptr<OperationRelay> relay;
  void operator()() const noexcept;
};

class CommandCompletion {
public:
  using Result = expected<std::string, CommandFailure>;

  [[nodiscard]] static std::optional<CommandFailure>
  submit(const Server&, CommandRuntime&, CommandRequest, CommandCompletion&);

  virtual void bind_cancellation(CommandCancellation) noexcept = 0;
  virtual void finish(Result) noexcept = 0;

protected:
  ~CommandCompletion() = default;
};

} // namespace detail
LIBTMUX_NAMESPACE_END
