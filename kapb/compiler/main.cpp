#include "compare.hpp"
#include "generate.hpp"
#include "schema.hpp"

#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

using namespace kapb::compiler;

Schema read(const std::string& path) {
  std::ifstream file{path, std::ios::binary};
  if (!file) {
    throw std::runtime_error(path + ": cannot be opened");
  }
  const std::string text{std::istreambuf_iterator<char>{file}, {}};
  try {
    return parse(text);
  } catch (const SchemaError& error) {
    throw std::runtime_error(path + ": " + error.what());
  }
}

void write(const std::string& path, const std::string& text) {
  std::ofstream file{path, std::ios::binary};
  file << text;
  file.close();
  if (!file) {
    throw std::runtime_error(path + ": cannot be written");
  }
}

bool compare(const std::string& before, const std::string& after) {
  const auto problems = findBreakingChanges(read(before), read(after));
  for (const auto& problem : problems) {
    std::cerr << after << ": " << problem << "\n";
  }
  return problems.empty();
}

} // namespace

int main(const int count, char** arguments) {
  try {
    if (count == 4 && std::string{arguments[1]} == "compare") {
      return compare(arguments[2], arguments[3]) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    if (count == 3) {
      write(arguments[2], generate(read(arguments[1])));
      return EXIT_SUCCESS;
    }
    std::cerr << "usage: kapbc <schema> <header>\n"
              << "       kapbc compare <old schema> <new schema>\n";
  } catch (const std::exception& error) {
    std::cerr << error.what() << "\n";
  }
  return EXIT_FAILURE;
}
