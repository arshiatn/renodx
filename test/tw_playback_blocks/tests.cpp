// The helper player's block-size rule (R-470, khc_1204 SHOULD 1), on the CPU: recording::BlockFitsItsVersion checks
// each recorded request's block against its OWN version (its first word), not the first request's. A resident dump with
// a kind-scoped newer-field edit (rt_serve.h ParseField "rt_restir_flags@bounce") records the bounce blocks lifted to
// v32 and the trace blocks at v31; when a lifted block comes first, the old rule (every block >= the first's version's
// size) refused the dump's v31 blocks (CONTROL below: it must refuse, or the case does not test anything).
// Also read: rt_d3d12.hpp's LoadPlayback calls recording::BlockFitsItsVersion on every request's block.
// tests.exe <repository>: exit 0 when every case passes and the CONTROL refuses the mixed dump.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_recording.h"

namespace {

namespace bridge = twattila::dlaa_bridge;
namespace recording = twattila::dlaa_helper::recording;

// A recorded block as the recorder writes it: SharedBytes(version) bytes, its first word the version.
std::vector<uint8_t> Block(uint32_t version, size_t bytes) {
  std::vector<uint8_t> block(bytes);
  if (bytes >= sizeof(version)) std::memcpy(block.data(), &version, sizeof(version));
  return block;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::puts("usage: tests.exe <repository>");
    return 2;
  }
  int failures = 0;
  const auto check = [&](bool passed, const char* what) {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", what);
    failures += passed ? 0 : 1;
  };
  uint32_t version = 0;
  // The mixed dump: a lifted v32 bounce block first, then a v31 trace block.
  const std::vector<uint8_t> lifted = Block(32, bridge::SharedBytes(32));
  const std::vector<uint8_t> trace = Block(31, bridge::SharedBytes(31));
  check(recording::BlockFitsItsVersion(lifted, &version) && version == 32, "lifted v32 block plays");
  check(recording::BlockFitsItsVersion(trace, &version) && version == 31, "v31 block after a lifted first block plays");
  const bool old_rule_refuses = trace.size() < bridge::SharedBytes(32);
  check(old_rule_refuses, "CONTROL: the old rule (the first request's version) refuses that v31 block");
  // Refusals: a block without its version field, one shorter than its own version's.
  check(!recording::BlockFitsItsVersion(Block(0, 3), &version), "a 3-byte block is refused");
  check(!recording::BlockFitsItsVersion(Block(32, bridge::SharedBytes(31)), &version),
        "a v32 block of v31's size is refused");
  check(recording::BlockFitsItsVersion(Block(bridge::VERSION, sizeof(bridge::Shared)), &version),
        "a whole current block plays");
  // The player uses the rule on every request's block.
  std::ifstream source(std::string(argv[1]) + "/src/games/twattila/dlaa_helper/rt_d3d12.hpp");
  std::stringstream text;
  text << source.rdbuf();
  check(text.str().find("recording::BlockFitsItsVersion(file.block, &block_version)") != std::string::npos,
        "rt_d3d12.hpp LoadPlayback checks each block with BlockFitsItsVersion");
  std::printf("%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
