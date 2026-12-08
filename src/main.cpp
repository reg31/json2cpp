/*
MIT License

Copyright (c) 2026 Jason Turner, Regis Duflaut-Averty

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

#include "json2cpp.hpp"
#include <CLI/CLI.hpp>

namespace {
// JSON2CPP_VERSION is the CMake project version, set in src/CMakeLists.txt.
#ifdef JSON2CPP_VERSION
constexpr const char *json2cpp_version = JSON2CPP_VERSION;
#else
constexpr const char *json2cpp_version = "unknown";
#endif
}// namespace

int main(int argc, const char **argv)
{
  try {
    const std::string version_text = std::string{ "json2cpp version " } + json2cpp_version;
    CLI::App app(version_text);

    std::string document_name;
    std::filesystem::path input_file_name;
    std::filesystem::path output_base_name;

    // Prints the version and exits successfully before the positional arguments are required.
    app.set_version_flag("--version", version_text, "Show version information");
    app.add_option("<document_name>", document_name)->required();
    app.add_option("<input_file_name>", input_file_name)->required();
    app.add_option("<output_base_name>", output_base_name)->required();
    CLI11_PARSE(app, argc, argv);

    compile_to(document_name, input_file_name, output_base_name);
    return EXIT_SUCCESS;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "json2cpp failed: %s\n", e.what());
  } catch (...) {
    std::fputs("json2cpp failed: unknown exception\n", stderr);
  }
  return EXIT_FAILURE;
}
