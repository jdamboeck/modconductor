// search matcher: 1.3 stub test (passes trivially). Issue 2.3 fills it.

#include "core/search.hpp"
#include "support/check.hpp"

int main() {
  modconductor::Track t;
  CHECK(modconductor::make_filter("", {})(t));
  return check::report();
}
