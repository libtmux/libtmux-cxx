// The server's cut buffers.
//
// Behavior evidence for the buffer capabilities, one case each.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <chrono>
#include <gtest/gtest.h>
#include <thread>

#include <sys/stat.h>

#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::Server;

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

TEST(Buffers, AServerHoldingNoneAnswersWithAnEmptyList) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  // Empty, not a failure: a server with no buffers is an ordinary state and
  // tmux reports it by printing nothing.
  const auto empty = server.buffers().list();
  ASSERT_TRUE(empty.has_value()) << empty.error().diagnostic;
  EXPECT_TRUE(empty->empty());
}

TEST(Buffers, SetNamesABufferAndListingReportsIt) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  ASSERT_TRUE(server.buffers().set("greeting", "hello buffer").has_value());
  const auto listed = server.buffers().list();
  ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
  ASSERT_EQ(listed->size(), 1U);
  EXPECT_EQ(listed->front().name(), "greeting");
  EXPECT_EQ(listed->front().size(), 12);
  EXPECT_EQ(listed->front().sample(), "hello buffer");

  // An unnamed buffer gets a name from tmux rather than replacing the
  // named one.
  ASSERT_TRUE(server.buffers().set("", "anonymous").has_value());
  const auto both = server.buffers().list();
  ASSERT_TRUE(both.has_value()) << both.error().diagnostic;
  EXPECT_EQ(both->size(), 2U);
}

TEST(Buffers, ContentsReadBackExactlyWhatWentIn) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  // Leading dash, embedded newline, and no trailing one: tmux prints a
  // buffer's bytes verbatim, so a round trip has to be exact rather than
  // line-shaped.
  const std::string awkward = "-not-a-flag\nsecond line";
  ASSERT_TRUE(server.buffers().set("awkward", awkward).has_value());
  const auto listed = server.buffers().list();
  ASSERT_TRUE(listed.has_value()) << listed.error().diagnostic;
  ASSERT_EQ(listed->size(), 1U);

  const auto read = listed->front().contents();
  ASSERT_TRUE(read.has_value()) << read.error().diagnostic;
  EXPECT_EQ(*read, awkward);
}

TEST(Buffers, RemoveTakesOneAwayAndLeavesTheRest) {
  LIBTMUX_REQUIRES_TMUX(3, 4, "deleting a named buffer");
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  ASSERT_TRUE(server.buffers().set("keep", "kept").has_value());
  ASSERT_TRUE(server.buffers().set("drop", "dropped").has_value());

  const auto before = server.buffers().list();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  ASSERT_EQ(before->size(), 2U);
  const auto doomed = std::ranges::find_if(
      *before, [](const libtmux::Buffer& one) { return one.name() == "drop"; });
  ASSERT_NE(doomed, before->end());

  ASSERT_TRUE(doomed->remove().has_value());

  const auto after = server.buffers().list();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  ASSERT_EQ(after->size(), 1U);
  EXPECT_EQ(after->front().name(), "keep");

  // Reading a buffer that has gone is a failure, not empty contents.
  EXPECT_FALSE(doomed->contents().has_value());
}

TEST(Buffers, PasteDeliversTheTextAndLeavesTheBuffer) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto session = server.session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  // Two panes, and the paste aimed at the one that is not active: with a
  // single pane tmux would paste there anyway, and the test could not tell
  // whether the target was honoured.
  const auto window = session->active_window();
  ASSERT_TRUE(window.has_value()) << window.error().diagnostic;
  const auto second = window->split();
  ASSERT_TRUE(second.has_value()) << second.error().diagnostic;
  const auto active = session->active_pane();
  ASSERT_TRUE(active.has_value()) << active.error().diagnostic;
  const auto quiet =
      active->id().str() == second->id().str() ? window->panes()->front() : *second;
  ASSERT_NE(quiet.id().str(), active->id().str());
  // Wait for the pane's shell to be reading before pasting into it. A paste
  // delivered to a shell that has not started yet is simply lost, and no
  // amount of waiting afterwards brings it back — which is what a ten-second
  // wait on the capture proved on a slower machine. A drawn prompt is the
  // signal that something is there to receive it.
  const auto ready_by = std::chrono::steady_clock::now() + std::chrono::seconds{10};
  while (std::chrono::steady_clock::now() < ready_by) {
    const auto drawn = quiet.capture();
    if (drawn.has_value() && !drawn->empty()) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }

  ASSERT_TRUE(server.buffers().set("payload", "pasted-marker").has_value());
  const auto held = server.buffers().list();
  ASSERT_TRUE(held.has_value()) << held.error().diagnostic;
  ASSERT_EQ(held->size(), 1U);

  ASSERT_TRUE(quiet.paste(held->front()).has_value());

  // The text lands on the command line of the pane it was aimed at, without
  // being run: that is the whole difference between pasting and sending
  // keys, and the other pane never sees it.
  // tmux delivers the paste to the pane's input, and the shell has to draw it
  // before a capture can see it. Reading once turns "not yet" into "never".
  std::string shown_text;
  const auto visible_by = std::chrono::steady_clock::now() + std::chrono::seconds{10};
  for (;;) {
    // Joined, because the pane is 80 columns and a runner whose hostname fills
    // 76 of them wraps the pasted text mid-word: the capture held "past",
    // a line break, then "ed-marker". The text arrived exactly as intended and
    // the search was looking at the terminal's line wrapping.
    const auto shown = quiet.capture({.join_wrapped = true});
    ASSERT_TRUE(shown.has_value()) << shown.error().diagnostic;
    shown_text = *shown;
    if (shown_text.find("pasted-marker") != std::string::npos ||
        std::chrono::steady_clock::now() >= visible_by) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
  }
  EXPECT_NE(shown_text.find("pasted-marker"), std::string::npos)
      << "pane " << quiet.id().str() << " running "
      << quiet.expand("#{pane_current_command}").value_or("?")
      << ", dead=" << quiet.expand("#{pane_dead}").value_or("?") << ", "
      << quiet.expand("#{pane_width}").value_or("?") << "x"
      << quiet.expand("#{pane_height}").value_or("?") << ", capture is "
      << shown_text.size() << " bytes: [" << shown_text << "]";
  const auto elsewhere = active->capture();
  ASSERT_TRUE(elsewhere.has_value()) << elsewhere.error().diagnostic;
  EXPECT_EQ(elsewhere->find("pasted-marker"), std::string::npos);

  // Pasting reads the buffer; it does not consume it.
  const auto after = server.buffers().list();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_EQ(after->size(), 1U);
}

TEST(Buffers, PasteCanConsumeTheBufferItDelivered) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto session = server.session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;
  const auto pane = session->active_pane();
  ASSERT_TRUE(pane.has_value()) << pane.error().diagnostic;
  ASSERT_TRUE(server.buffers().set("once", "one-shot").has_value());
  const auto held = server.buffers().list();
  ASSERT_TRUE(held.has_value()) << held.error().diagnostic;
  ASSERT_EQ(held->size(), 1U);

  ASSERT_TRUE(pane->paste(held->front(), {.consume = true}).has_value());

  const auto after = server.buffers().list();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  EXPECT_TRUE(after->empty());
}

TEST(Buffers, AFileRoundTripsThroughABufferUnchanged) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  // Under the fixture's own directory, which it removes: the server reads
  // and writes these, so they must outlive the call and nothing else.
  const auto in = fixture->tmux_tmpdir() / "in.txt";
  const auto out = fixture->tmux_tmpdir() / "out.txt";
  // No trailing newline, and an embedded one, so a line-shaped
  // implementation would show up as a difference.
  const std::string original = "from a file\nsecond line";
  {
    std::ofstream writing{in, std::ios::binary};
    writing << original;
  }

  ASSERT_TRUE(server.buffers().load("loaded", in).has_value());
  const auto held = server.buffers().list();
  ASSERT_TRUE(held.has_value()) << held.error().diagnostic;
  ASSERT_EQ(held->size(), 1U);
  const auto contents = held->front().contents();
  ASSERT_TRUE(contents.has_value()) << contents.error().diagnostic;
  EXPECT_EQ(*contents, original);

  ASSERT_TRUE(server.buffers().save("loaded", out).has_value());
  std::ifstream reading{out, std::ios::binary};
  const std::string written{std::istreambuf_iterator<char>{reading},
                            std::istreambuf_iterator<char>{}};
  EXPECT_EQ(written, original);
}

class ScopedUmask final {
public:
  explicit ScopedUmask(mode_t mask) : previous_{::umask(mask)} {}
  ~ScopedUmask() { ::umask(previous_); }
  ScopedUmask(const ScopedUmask&) = delete;
  ScopedUmask& operator=(const ScopedUmask&) = delete;

private:
  mode_t previous_;
};

class BufferExecutor final : public libtmux::CommandExecutor {
public:
  using Execute = std::function<libtmux::expected<std::string, libtmux::CommandFailure>(
      const libtmux::CommandRequest&)>;
  explicit BufferExecutor(Execute execute) : execute_{std::move(execute)} {}

  libtmux::expected<std::string, libtmux::CommandFailure>
  run(const libtmux::CommandRequest& command, std::optional<std::chrono::milliseconds>,
      std::optional<std::size_t>) const override {
    return execute_(command);
  }

private:
  Execute execute_;
};

TEST(Buffers, SavingCreatesOwnerOnlyFilesWithUsualUmask) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  ASSERT_TRUE(server.buffers().set("mode", "sample buffer").has_value());
  std::vector<Server> routes{server};
  const auto supported = server.available(libtmux::ServerFeature::control_mode);
  ASSERT_TRUE(supported.has_value()) << supported.error().diagnostic;
  if (*supported) {
    const auto controlled = server.over_control(fixture->session_name());
    ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
    routes.push_back(*controlled);
  }

  const ScopedUmask usual{0022};
  for (std::size_t index = 0; index < routes.size(); ++index) {
    SCOPED_TRACE(index);
    const auto out = fixture->tmux_tmpdir() / (std::to_string(index) + ".txt");
    const auto saved = routes[index].buffers().save("mode", out);
    ASSERT_TRUE(saved.has_value()) << saved.error().diagnostic;
    struct stat metadata {};
    ASSERT_EQ(::stat(out.c_str(), &metadata), 0);
    EXPECT_EQ(metadata.st_mode & 0777, 0600);
    std::ifstream reading{out, std::ios::binary};
    EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                           std::istreambuf_iterator<char>{}}),
              "sample buffer");
  }
}

TEST(Buffers, SavingPreservesTheExistingFileMode) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  ASSERT_TRUE(server.buffers().set("mode", "replacement").has_value());
  const auto out = fixture->tmux_tmpdir() / "existing.txt";
  {
    std::ofstream writing{out};
    writing << "old";
  }
  ASSERT_EQ(::chmod(out.c_str(), 0640), 0);

  const auto saved = server.buffers().save("mode", out);
  ASSERT_TRUE(saved.has_value()) << saved.error().diagnostic;
  struct stat metadata {};
  ASSERT_EQ(::stat(out.c_str(), &metadata), 0);
  EXPECT_EQ(metadata.st_mode & 0777, 0640);
  std::ifstream reading{out, std::ios::binary};
  EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                         std::istreambuf_iterator<char>{}}),
            "replacement");
}

TEST(Buffers, AFailedSaveRemovesOnlyTheFileItCreated) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  const auto fresh = fixture->tmux_tmpdir() / "failed.txt";
  const auto failed = server.buffers().save("absent", fresh);
  ASSERT_FALSE(failed.has_value());
  EXPECT_FALSE(std::filesystem::exists(fresh));

  const auto existing = fixture->tmux_tmpdir() / "kept.txt";
  {
    std::ofstream writing{existing};
    writing << "keep me";
  }
  ASSERT_EQ(::chmod(existing.c_str(), 0640), 0);
  EXPECT_FALSE(server.buffers().save("absent", existing).has_value());
  struct stat metadata {};
  ASSERT_EQ(::stat(existing.c_str(), &metadata), 0);
  EXPECT_EQ(metadata.st_mode & 0777, 0640);
  std::ifstream reading{existing, std::ios::binary};
  EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                         std::istreambuf_iterator<char>{}}),
            "keep me");
}

TEST(Buffers, SavingUsesLiteralLocalPaths) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  ASSERT_TRUE(server.buffers().set("literal", "sample").has_value());
  std::vector<Server> routes{server};
  const auto supported = server.available(libtmux::ServerFeature::control_mode);
  ASSERT_TRUE(supported.has_value()) << supported.error().diagnostic;
  if (*supported) {
    const auto controlled = server.over_control(fixture->session_name());
    ASSERT_TRUE(controlled.has_value()) << controlled.error().diagnostic;
    routes.push_back(*controlled);
  }

  for (std::size_t index = 0; index < routes.size(); ++index) {
    SCOPED_TRACE(index);
    const auto out =
        fixture->tmux_tmpdir() / (std::to_string(index) + "-#{session_name}.txt");
    const auto relative = std::filesystem::relative(out);
    const auto saved = routes[index].buffers().save("literal", relative);
    ASSERT_TRUE(saved.has_value()) << saved.error().diagnostic;
    std::ifstream reading{out, std::ios::binary};
    EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                           std::istreambuf_iterator<char>{}}),
              "sample");
  }
}

TEST(Buffers, SavingCreatesThePrivateFileBeforeCallingTheExecutor) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server fallback = connect(*fixture);
  ASSERT_TRUE(fallback.buffers().set("mode", "sample").has_value());
  const auto out = fixture->tmux_tmpdir() / "before.txt";
  bool dispatched = false;
  const auto executor =
      std::make_shared<BufferExecutor>([&](const libtmux::CommandRequest& command) {
        if (command.argv().front() == "save-buffer") {
          dispatched = true;
          struct stat metadata {};
          EXPECT_EQ(::stat(out.c_str(), &metadata), 0);
          EXPECT_EQ(metadata.st_mode & 0777, 0600);
          EXPECT_EQ(metadata.st_size, 0);
        }
        return fallback.run(command);
      });
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 8}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  const ScopedUmask usual{0022};
  const auto saved = server->buffers().save("mode", out);
  ASSERT_TRUE(saved.has_value()) << saved.error().diagnostic;
  EXPECT_TRUE(dispatched);
  std::ifstream reading{out, std::ios::binary};
  EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                         std::istreambuf_iterator<char>{}}),
            "sample");
}

TEST(Buffers, AnUncertainSaveRetainsItsPrivateFile) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  for (const auto delivery :
       {libtmux::DeliveryStatus::written, libtmux::DeliveryStatus::indeterminate}) {
    const auto executor = std::make_shared<BufferExecutor>(
        [delivery](const libtmux::CommandRequest&)
            -> libtmux::expected<std::string, libtmux::CommandFailure> {
          return libtmux::unexpected(
              libtmux::CommandFailure{.kind = libtmux::FailureKind::timeout,
                                      .delivery = delivery,
                                      .exit_code = 0,
                                      .diagnostic = "the write may still be pending"});
        });
    auto server =
        Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                                .version = libtmux::Version{.major = 3, .minor = 8}});
    ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
    const auto out = fixture->tmux_tmpdir() / std::string{libtmux::to_string(delivery)};
    const auto saved = server->buffers().save("mode", out);
    ASSERT_FALSE(saved.has_value());
    EXPECT_EQ(saved.error().delivery, delivery);
    struct stat metadata {};
    ASSERT_EQ(::stat(out.c_str(), &metadata), 0);
    EXPECT_EQ(metadata.st_mode & 0777, 0600);
  }
}

TEST(Buffers, AFailedSaveKeepsAReplacementAtTheDestination) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const auto out = fixture->tmux_tmpdir() / "replaced.txt";
  const auto executor = std::make_shared<BufferExecutor>(
      [&](const libtmux::CommandRequest&)
          -> libtmux::expected<std::string, libtmux::CommandFailure> {
        std::filesystem::remove(out);
        {
          std::ofstream writing{out};
          writing << "replacement";
        }
        return libtmux::unexpected(
            libtmux::CommandFailure{.kind = libtmux::FailureKind::refused,
                                    .delivery = libtmux::DeliveryStatus::replied,
                                    .exit_code = 1,
                                    .diagnostic = "the save was refused"});
      });
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 8}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;

  EXPECT_FALSE(server->buffers().save("mode", out).has_value());
  std::ifstream reading{out, std::ios::binary};
  EXPECT_EQ((std::string{std::istreambuf_iterator<char>{reading},
                         std::istreambuf_iterator<char>{}}),
            "replacement");
}

TEST(Buffers, SavingRejectsUnprotectableLocalPathsBeforeDispatch) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  int calls = 0;
  const auto executor = std::make_shared<BufferExecutor>(
      [&](const libtmux::CommandRequest&)
          -> libtmux::expected<std::string, libtmux::CommandFailure> {
        ++calls;
        return std::string{};
      });
  auto server =
      Server::over(executor, {.implementation = libtmux::ServerImplementation::tmux,
                              .version = libtmux::Version{.major = 3, .minor = 8}});
  ASSERT_TRUE(server.has_value()) << server.error().diagnostic;
  const auto missing = fixture->tmux_tmpdir() / "absent" / "file.txt";
  const auto link = fixture->tmux_tmpdir() / "symlink";
  std::filesystem::create_symlink(fixture->tmux_tmpdir() / "target.txt", link);
  const auto nul = fixture->tmux_tmpdir() / std::string{"embedded\0nul", 12};
  for (const auto& path : {std::filesystem::path{}, std::filesystem::path{"-"}, missing,
                           link, fixture->tmux_tmpdir(), nul}) {
    const auto saved = server->buffers().save("mode", path);
    ASSERT_FALSE(saved.has_value()) << path;
    EXPECT_EQ(saved.error().kind, libtmux::FailureKind::validation);
    EXPECT_EQ(saved.error().delivery, libtmux::DeliveryStatus::not_started);
  }
  EXPECT_EQ(calls, 0);
  EXPECT_FALSE(std::filesystem::exists(fixture->tmux_tmpdir() / "target.txt"));
}

TEST(Buffers, LoadingSaysWhenTheFileIsNotThere) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto missing =
      server.buffers().load("absent", fixture->tmux_tmpdir() / "no.txt");
  ASSERT_FALSE(missing.has_value());
  EXPECT_FALSE(missing.error().diagnostic.empty());

  // An unnamed buffer is refused before anything is dispatched, because
  // tmux would otherwise pick a name and the caller could not find it.
  const auto unnamed = server.buffers().load("", fixture->tmux_tmpdir() / "no.txt");
  ASSERT_FALSE(unnamed.has_value());
  EXPECT_EQ(unnamed.error().kind, libtmux::FailureKind::validation);
  EXPECT_EQ(unnamed.error().delivery, libtmux::DeliveryStatus::not_started);
}

} // namespace
