// Playlist panel: 1.3 stub test (passes trivially). Issue 2.1 fills it.

#include "ui/panels/playlist.hpp"
#include "support/check.hpp"

using namespace modconductor::ui;
int main() {
  PlaylistPanel p;
  CHECK(p.id() == modconductor::ui::PanelId::Playlist);
  return check::report();
}
