// The build without libsystemd (MODCONDUCTOR_MPRIS off): an MprisServer that
// does nothing.

#include <unistd.h>

#include "mpris/mpris_server.hpp"

namespace modconductor {

struct MprisServer::Impl {};

MprisServer::MprisServer() = default;
MprisServer::~MprisServer() = default;
void MprisServer::start() {}
void MprisServer::stop() {}
bool MprisServer::wait_ready(std::chrono::milliseconds) { return false; }
void MprisServer::publish(const MprisState&) {}
std::vector<MprisCommand> MprisServer::take_commands() { return {}; }
std::string MprisServer::error() const { return {}; }
std::string MprisServer::bus_name() {
  return "org.mpris.MediaPlayer2.modconductor.instance" + std::to_string(::getpid());
}

}  // namespace modconductor
