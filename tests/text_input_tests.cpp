// TextInput: 1.3 stub test (passes trivially). Issue 2.3 fills it.

#include <string>

#include "ui/text_input.hpp"
#include "support/check.hpp"

int main() {
  using namespace modconductor::ui;
  TextInput in;
  CHECK(in.handle(KeyEvent::character(U'a')));
  CHECK_EQ(in.text(), std::string("a"));
  CHECK_EQ(in.cursor(), 1);
  return check::report();
}
