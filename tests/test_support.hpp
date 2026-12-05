#pragma once

#include <string>

// Shared by the test files: the check counters and macro, and file helpers. Each test file keeps its
// own tests in an anonymous namespace and exposes one run<Area>Tests() function that main() calls.
namespace testSupport {

extern int failures;
extern int checkCount;

void reportFailure(const char* file, int line, const char* expression);

// The folder of the test executable, with a trailing backslash.
std::wstring executableDirectory();
// A file below the executable folder; empty when it cannot be read.
std::string readTestFile(const std::wstring& relativePath);
// %TEMP%\mod_browser_test_<pid>; the tests add a suffix per test.
std::wstring makeTempDirectory();
// data\archives\<name> next to the executable.
std::wstring archivePath(const wchar_t* name);
// The whole file, or "<missing>" when it cannot be opened.
std::string readWholeFile(const std::wstring& path);
bool writeWholeFile(const std::wstring& path, const std::string& bytes);

}

// One per test file besides mod_browser_tests.cpp; main() calls them after its own tests.
void runNetworkTests();
void runImageTests();
void runInstallTests();
void runOAuthTests();

#define CHECK(expression) \
    do { \
        ++testSupport::checkCount; \
        if (!(expression)) \
            testSupport::reportFailure(__FILE__, __LINE__, #expression); \
    } while (false)
