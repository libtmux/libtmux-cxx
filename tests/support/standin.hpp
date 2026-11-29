// Makes a stand-in for tmux from the `tmux_standin` helper. See
// support/tmux_standin.cpp for the modes and their settings.

#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#ifndef LIBTMUX_TMUX_STANDIN_PATH
#error "the test target must define LIBTMUX_TMUX_STANDIN_PATH"
#endif

namespace libtmux::test {

using StandInSetting = std::pair<std::string_view, std::string_view>;

// Copy the helper to `path` and write its settings beside it. Returns false
// when either step fails.
[[nodiscard]] inline bool make_standin(const std::filesystem::path& path,
                                       std::initializer_list<StandInSetting> settings) {
  std::error_code failure;
  std::filesystem::copy_file(LIBTMUX_TMUX_STANDIN_PATH, path,
                             std::filesystem::copy_options::overwrite_existing,
                             failure);
  if (failure) {
    return false;
  }
  std::ofstream file{path.string() + ".standin", std::ios::trunc};
  for (const auto& [key, value] : settings) {
    file << key << '\t';
    for (const char character : value) {
      if (character == '\n') {
        file << "\\n";
      } else if (character == '\t') {
        file << "\\t";
      } else if (character == '\\') {
        file << "\\\\";
      } else {
        file << character;
      }
    }
    file << '\n';
  }
  file.close();
  return static_cast<bool>(file);
}

struct CountedTmux {
  std::filesystem::path proxy;
  std::filesystem::path records;

  [[nodiscard]] int launches() const {
    std::ifstream file{records};
    int lines = 0;
    for (std::string line; std::getline(file, line);) {
      ++lines;
    }
    return lines;
  }

  void reset() const { std::ofstream{records, std::ios::trunc}; }
};

[[nodiscard]] inline CountedTmux counted_tmux(const std::filesystem::path& directory,
                                              std::chrono::milliseconds delay = {}) {
  CountedTmux counted{.proxy = directory / "counted-tmux",
                      .records = directory / "counted-tmux.launches"};
  if (!make_standin(counted.proxy, {{"mode", "count"},
                                    {"records", counted.records.string()},
                                    {"delay_ms", std::to_string(delay.count())},
                                    {"real", "tmux"}})) {
    throw std::runtime_error{"could not install the counting tmux stand-in"};
  }
  counted.reset();
  return counted;
}

} // namespace libtmux::test
