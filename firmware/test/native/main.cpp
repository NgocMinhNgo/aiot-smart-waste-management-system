#include "test.h"

namespace t {

int checks = 0;
int failures = 0;

Case*& cases() {
  static Case* head = 0;
  return head;
}

void fail(const char* file, int line, const char* expression, const std::string& detail) {
  ++failures;
  printf("    FAIL %s:%d  %s%s%s\n", file, line, expression, detail.empty() ? "" : "\n         ", detail.c_str());
}

void equalInt(const char* file, int line, const char* expression, long long actual, long long expected) {
  ++checks;
  if (actual == expected) return;
  char detail[96];
  snprintf(detail, sizeof(detail), "got %ld, expected %ld", static_cast<long>(actual), static_cast<long>(expected));
  fail(file, line, expression, detail);
}

void equalText(const char* file, int line, const char* expression, const std::string& actual, const std::string& expected) {
  ++checks;
  if (actual == expected) return;
  fail(file, line, expression, "got      " + actual + "\n         expected " + expected);
}

}  // namespace t

int main() {
  // Cases register themselves in reverse order; count and run them all.
  int total = 0;
  int failedCases = 0;
  for (t::Case* entry = t::cases(); entry; entry = entry->next) {
    const int before = t::failures;
    entry->run();
    ++total;
    if (t::failures != before) ++failedCases;
    printf("%s %s\n", t::failures == before ? "ok  " : "FAIL", entry->name);
  }
  printf("\n%d tests, %d checks, %d failed\n", total, t::checks, failedCases);
  return failedCases ? 1 : 0;
}
