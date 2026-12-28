#pragma once

#include <cstddef>
#include <vector>
#include <string>
#include <filesystem>
#include <stdexcept>
#include <fstream>

#include <gtest/gtest.h>

#include "repr.hpp"
#include "topaz/types.hpp"

namespace fs = std::filesystem;

namespace tpz::test {

template<typename T>
concept Book = requires(T t, Request r, std::vector<Event>& o){
  t.submit(r);
  t.submit(r, o);
};

template<Book B>
inline void create_snapshot(B book, const std::vector<Request>& requests, const fs::path& path) {
  if (fs::is_directory(path)) throw std::invalid_argument("path should be a file, not a directory");

  std::string contents;
  std::vector<Event> events;
  for (Request r : requests) {
    events.clear();
    book.submit(r, events);
    contents += "> " + repr(r) + '\n';
    for (Event e : events) {
      contents += "| " + repr(e) + '\n';
    }
  }

  std::ofstream file(path);
  if (!file) throw std::invalid_argument("error writing to filepath \"" + path.string() + "\"");
  file << contents;
}

inline void compare_snapshots(const fs::path& golden, const fs::path& test) {
  std::ifstream golden_file(golden, std::ios::binary);
  ASSERT_TRUE(golden_file.is_open())
      << "could not open golden snapshot \"" << golden.string() << '"';
  std::ifstream test_file(test, std::ios::binary);
  ASSERT_TRUE(test_file.is_open())
      << "could not open test snapshot \"" << test.string() << '"';

  // Strips a trailing '\r', so a file checked out with CRLF line endings
  // compares equal to one written with LF.
  auto next_line = [](std::ifstream& file, std::string& line) -> bool {
    if (!std::getline(file, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
  };

  std::string golden_line;
  std::string test_line;
  std::size_t line_no = 1;
  while (true) {
    bool golden_has = next_line(golden_file, golden_line);
    bool test_has = next_line(test_file, test_line);

    if (!golden_has && !test_has) return;  // both ended together: match

    SCOPED_TRACE("line " + std::to_string(line_no));
    if (!golden_has) {
      ADD_FAILURE() << "test snapshot has extra lines, starting with:\n"
                    << test_line;
      return;
    }
    if (!test_has) {
      ADD_FAILURE() << "test snapshot ended early, golden continues with:\n"
                    << golden_line;
      return;
    }

    EXPECT_EQ(golden_line, test_line);
    if (golden_line != test_line) return;

    ++line_no;
  }
}

} // namespace tpz::test
