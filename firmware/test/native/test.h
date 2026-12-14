// Minimal unit-test harness: plain C++11, nothing to install.
#pragma once

#include <stdio.h>
#include <string.h>

#include <string>

namespace t {

struct Case {
  const char* name;
  void (*run)();
  Case* next;
};

Case*& cases();
extern int checks;
extern int failures;

struct Register {
  Register(Case* entry) {
    entry->next = cases();
    cases() = entry;
  }
};

void fail(const char* file, int line, const char* expression, const std::string& detail);
void equalInt(const char* file, int line, const char* expression, long long actual, long long expected);
void equalText(const char* file, int line, const char* expression, const std::string& actual, const std::string& expected);

}  // namespace t

#define TEST(name)                                         \
  static void name();                                      \
  static t::Case case_##name = {#name, name, 0};           \
  static t::Register register_##name(&case_##name);        \
  static void name()

#define CHECK(condition)                                                    \
  do {                                                                      \
    ++t::checks;                                                            \
    if (!(condition)) t::fail(__FILE__, __LINE__, #condition, "");          \
  } while (0)

// Integers and enums.
#define CHECK_EQ(actual, expected) \
  t::equalInt(__FILE__, __LINE__, #actual " == " #expected, static_cast<long long>(actual), static_cast<long long>(expected))

// C strings and std::string.
#define CHECK_STR(actual, expected) \
  t::equalText(__FILE__, __LINE__, #actual " == " #expected, std::string(actual), std::string(expected))
