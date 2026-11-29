// Song map panel: 1.3 stub test (passes trivially). Issue 3.1 fills it.

#include "ui/panels/song_map.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  SongMapPanel p;
  CHECK(p.id() == modconductor::ui::PanelId::SongMap);
  return check::report();
}
