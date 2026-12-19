// What tmux prints between field values, when a value contains it too.
//
// The separator is chosen so it cannot appear in a format *name*. It can
// appear in a format *value*: `rename-window` takes it without complaint, a
// directory may be named with it, and a program in a pane sets its own title.
// One such value used to make every listing on that server fail to split, so a
// name nobody else chose broke reads of everything.

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "libtmux/cardinality.hpp"
#include "libtmux/entities.hpp"
#include "libtmux/server.hpp"
#include "libtmux/snapshot.hpp"
#include "libtmux/testing/capabilities.hpp"
#include "libtmux/testing/scoped_server.hpp"

namespace {

using libtmux::Server;

Server connect(const libtmux::test::ScopedTmuxServer& fixture) {
  auto server = Server::at_socket_path(fixture.socket_path().string());
  EXPECT_TRUE(server.has_value());
  return server.value();
}

const std::string kSeparator{libtmux::kFormatSeparator};
const std::string kEscape{libtmux::kFormatEscape};

TEST(SnapshotFraming, AWindowNamedWithTheSeparatorIsReadBack) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);
  auto session = server.session(fixture->session_name());
  ASSERT_TRUE(session.has_value()) << session.error().diagnostic;

  // Both markers, and both next to each other, so a transform that escaped in
  // the wrong order would come back with the two confused.
  const std::string hostile = "a" + kSeparator + "b" + kEscape + "S" + kEscape + "c";
  const auto made = session->new_window(hostile);
  ASSERT_TRUE(made.has_value()) << made.error().diagnostic;
  EXPECT_EQ(made->name(), hostile);

  // And every other listing still reads, which is the part that used to break:
  // one poisoned value failed the whole snapshot, not just its own row.
  const auto windows = server.windows();
  ASSERT_TRUE(windows.has_value()) << windows.error().diagnostic;
  EXPECT_TRUE(std::ranges::any_of(
      *windows, [&](const libtmux::Window& one) { return one.name() == hostile; }));

  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  EXPECT_FALSE(panes->empty());
  const auto sessions = server.sessions();
  ASSERT_TRUE(sessions.has_value()) << sessions.error().diagnostic;
  EXPECT_FALSE(sessions->empty());
}

TEST(SnapshotFraming, APaneTitleCarriesEitherMarker) {
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server server = connect(*fixture);

  const auto panes = server.panes();
  ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
  ASSERT_FALSE(panes->empty());

  // A title is not the caller's to choose: the program running in the pane
  // sets it. This is that value arriving.
  const std::string title = kEscape + kSeparator + "title" + kSeparator;
  ASSERT_TRUE(panes->front().set_title(title).has_value());

  const auto after = server.panes();
  ASSERT_TRUE(after.has_value()) << after.error().diagnostic;
  ASSERT_FALSE(after->empty());
  EXPECT_EQ(after->front().title(), title);
}

class SnapshotFramingTransport : public ::testing::TestWithParam<bool> {};

TEST_P(SnapshotFramingTransport, PaneListingsPreserveNewlinesInADirectory) {
  if (GetParam()) {
    LIBTMUX_REQUIRES_TMUX(3, 7, "library-managed control mode");
  }
  auto fixture = libtmux::test::ScopedTmuxServer::start();
  ASSERT_TRUE(fixture.has_value()) << fixture.error();
  const Server subprocess = connect(*fixture);
  auto selected = GetParam()
                      ? subprocess.over_control(fixture->session_name())
                      : libtmux::expected<Server, libtmux::CommandFailure>{subprocess};
  ASSERT_TRUE(selected.has_value()) << selected.error().diagnostic;
  const Server& server = *selected;

  const auto before = server.panes();
  ASSERT_TRUE(before.has_value()) << before.error().diagnostic;
  const auto directory =
      fixture->tmux_tmpdir() / ("\nline\nbreak" + kSeparator + kEscape + "E\n");
  ASSERT_TRUE(std::filesystem::create_directory(directory));
  const std::string expected_path = std::filesystem::canonical(directory).string();
  const auto created =
      server.run({"new-window", "-d", "-c", directory.string(), "exec cat"});
  ASSERT_TRUE(created.has_value()) << created.error().diagnostic;

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
  do {
    const auto panes = server.panes();
    ASSERT_TRUE(panes.has_value()) << panes.error().diagnostic;
    ASSERT_EQ(panes->size(), before->size() + 1U);
    if (std::ranges::any_of(*panes, [&](const libtmux::Pane& pane) {
          return pane.path() == expected_path;
        })) {
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  } while (std::chrono::steady_clock::now() < deadline);
  FAIL() << "the pane directory did not round-trip";
}

INSTANTIATE_TEST_SUITE_P(SubprocessAndControl, SnapshotFramingTransport,
                         ::testing::Bool());

TEST(SnapshotFraming, NewlinesInsideRecordedValuesDoNotEndTheRow) {
  constexpr std::array<std::string_view, 2> fields{"first", "last"};
  const std::string output = "\nhead\n" + kEscape + "S" + kSeparator + "\ntail\n" +
                             kEscape + "E" + kSeparator + "\nnext" + kSeparator +
                             kSeparator;
  for (const std::string_view terminator : {"", "\n"}) {
    const auto snapshot =
        libtmux::Snapshot::from_recording(fields, output + std::string{terminator});
    ASSERT_NE(snapshot, nullptr);
    ASSERT_EQ(snapshot->rows().size(), 2U);
    EXPECT_EQ(snapshot->rows()[0][0], "\nhead\n" + kSeparator);
    EXPECT_EQ(snapshot->rows()[0][1], "\ntail\n" + kEscape);
    EXPECT_EQ(snapshot->rows()[1][0], "next");
    EXPECT_TRUE(snapshot->rows()[1][1].empty());
  }
}

TEST(SnapshotFraming, RejectsIncompleteRecordsAndBytesAfterTheLastField) {
  constexpr std::array<std::string_view, 2> fields{"first", "last"};
  for (const std::string& output :
       {"head" + kSeparator + "\n", "head" + kSeparator + "tail" + kSeparator + "extra",
        "head" + kSeparator + "tail" + kSeparator + kSeparator + "\n",
        "head" + kSeparator + "tail" + kSeparator + "\nshort" + kSeparator + "\n"}) {
    EXPECT_EQ(libtmux::Snapshot::from_recording(fields, output), nullptr);
  }
  EXPECT_NE(libtmux::Snapshot::from_recording(fields, ""), nullptr);
  EXPECT_EQ(libtmux::Snapshot::from_recording({}, "value"), nullptr);
}

// The encode and decode halves, without tmux: every value has to survive the
// round trip, including the ones made entirely of markers.
TEST(SnapshotFraming, DecodingInvertsTheEscapingItWasBuiltFor) {
  const auto encoded = [](std::string_view value) {
    std::string out;
    for (std::size_t index = 0; index < value.size();) {
      if (value.compare(index, kEscape.size(), kEscape) == 0) {
        out += kEscape + "E";
        index += kEscape.size();
      } else if (value.compare(index, kSeparator.size(), kSeparator) == 0) {
        out += kEscape + "S";
        index += kSeparator.size();
      } else {
        out += value[index++];
      }
    }
    return out;
  };

  for (const std::string& value :
       {std::string{}, std::string{"plain"}, kSeparator, kEscape, kEscape + kSeparator,
        kSeparator + kEscape, kEscape + "S", kEscape + "E",
        kEscape + kEscape + kSeparator + kSeparator,
        std::string{"a"} + kEscape + "b"}) {
    std::string buffer = encoded(value);
    const std::size_t size =
        libtmux::detail::decode_value(buffer.data(), buffer.size());
    EXPECT_EQ(std::string_view(buffer.data(), size), value)
        << "escaped form was: " << encoded(value);
  }
}

// The escaping is in the format tmux is asked for, so it is visible in the
// request rather than applied afterwards to something already ambiguous.
TEST(SnapshotFraming, TheRequestAsksTmuxToEscapeRatherThanRepairingLater) {
  const std::array<std::string_view, 1> fields{std::string_view{"window_name"}};
  const std::string request = libtmux::detail::format_request(fields);
  EXPECT_NE(request.find("#{s/"), std::string::npos);
  EXPECT_NE(request.find("window_name"), std::string::npos);
  EXPECT_TRUE(request.ends_with(kSeparator));
}

} // namespace
