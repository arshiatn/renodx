// twattila/dxbc.hpp's opcodes, declarations and bounds (R-2338d S8, R-2339 N8), no device:
// 1. Every OP_ constant is Microsoft's (D3D12TokenizedProgramFormat.hpp, D3D10_SB_OPCODE_TYPE), and so are the ranges the
//    patches take for declarations (143 to 162, 206).
// 2. ConstantBufferDeclaration is what fxc writes for a constant buffer read at literal indices.
// 3. A shader of fxc's: read, every instruction's length adds up to the program, written back byte for byte.
// 4. Malformed containers (an offset or any chunk's size too large, too many chunks or signature elements, a program cut
//    inside an instruction, custom data whose length is missing or too long): refused, nothing read past the end (the bytes
//    lie against a page that faults).
#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <span>
#include <string_view>
#include <vector>

#include <deps/d3d12/include/directx/D3D12TokenizedProgramFormat.hpp>

#include "src/games/twattila/dxbc.hpp"

namespace dxbc = twattila::dxbc;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

#define SAME_10(name) static_assert(dxbc::OP_##name == D3D10_SB_OPCODE_##name)
#define SAME_11(name) static_assert(dxbc::OP_##name == D3D11_SB_OPCODE_##name)
SAME_10(ADD);
SAME_10(AND);
SAME_10(CALL);
SAME_10(CALLC);
SAME_10(DISCARD);
SAME_10(DIV);
SAME_10(DP4);
SAME_10(ELSE);
SAME_10(ENDIF);
SAME_10(EQ);
SAME_10(FRC);
SAME_10(FTOU);
SAME_10(IF);
SAME_10(ITOF);
SAME_10(LABEL);
SAME_10(LD);
SAME_10(LT);
SAME_10(MAD);
SAME_10(MIN);
SAME_10(MAX);
SAME_10(CUSTOMDATA);
SAME_10(MOV);
SAME_10(MOVC);
SAME_10(MUL);
SAME_10(RESINFO);
SAME_10(RET);
SAME_10(RETC);
SAME_10(ROUND_NI);
SAME_10(SAMPLE);
SAME_10(SAMPLE_C);
SAME_10(SAMPLE_C_LZ);
SAME_10(SAMPLE_L);
SAME_10(SAMPLE_D);
SAME_10(SAMPLE_B);
SAME_10(UTOF);
SAME_10(DCL_RESOURCE);
SAME_10(DCL_CONSTANT_BUFFER);
SAME_10(DCL_INPUT);
SAME_10(DCL_INPUT_PS);
SAME_10(DCL_INPUT_PS_SIV);
SAME_10(DCL_OUTPUT);
SAME_10(DCL_TEMPS);
SAME_10(DCL_INDEXABLE_TEMP);
SAME_10(DCL_GLOBAL_FLAGS);
static_assert(dxbc::OP_GATHER4 == D3D10_1_SB_OPCODE_GATHER4);
SAME_11(GATHER4_C);
SAME_11(GATHER4_PO);
SAME_11(GATHER4_PO_C);
SAME_11(DCL_FUNCTION_BODY);
static_assert(D3D11_SB_OPCODE_DCL_STREAM == 143 && D3D11_SB_OPCODE_DCL_RESOURCE_STRUCTURED == 162 && D3D11_SB_OPCODE_DCL_GS_INSTANCE_COUNT == 206);

// Bytes that end against a page no read may touch.
struct GuardedBytes {
  uint8_t* pages = nullptr;
  std::span<uint8_t> bytes;

  explicit GuardedBytes(std::span<const uint8_t> source) {
    const size_t room = (source.size() + 0xFFF) & ~size_t{0xFFF};
    pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, room + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    DWORD protection = 0;
    VirtualProtect(pages + room, 0x1000, PAGE_NOACCESS, &protection);
    bytes = {pages + room - source.size(), source.size()};
    std::ranges::copy(source, bytes.begin());
  }
  GuardedBytes(const GuardedBytes&) = delete;
  GuardedBytes& operator=(const GuardedBytes&) = delete;
  ~GuardedBytes() { VirtualFree(pages, 0, MEM_RELEASE); }
};

// What Read makes of a container: refused, taken, a read past its end, or an exception (a vector as large as its size says).
enum class Outcome : uint8_t { REFUSED, TAKEN, READ_PAST, THREW };
static Outcome ReadTokens(const std::span<uint8_t>* code) {
  try {
    return (dxbc::Read(*code).tokens.empty() ? Outcome::REFUSED : Outcome::TAKEN);
  } catch (const std::exception&) {
    return Outcome::THREW;
  }
}
static Outcome ReadGuarded(std::span<const uint8_t> source) {
  const GuardedBytes guarded(source);
  const std::span<uint8_t>* code = &guarded.bytes;
  Outcome outcome = Outcome::REFUSED;
  [&outcome, code] {
    __try {
      outcome = ReadTokens(code);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
      outcome = Outcome::READ_PAST;
    }
  }();
  return outcome;
}

static void Put(std::vector<uint8_t>* code, size_t at, uint32_t value) {
  std::memcpy(code->data() + at, &value, sizeof(value));
}
static uint32_t Get(const std::vector<uint8_t>& code, size_t at) {
  uint32_t value = 0;
  std::memcpy(&value, code.data() + at, sizeof(value));
  return value;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  constexpr std::string_view SOURCE = R"(
cbuffer constants : register(b5) { float4 values[3]; };
static const float4 TABLE[3] = { {1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12} };
float4 main(float4 position : SV_Position, uint index : INDEX) : SV_Target {
  return values[0] * position.x + values[2] + TABLE[index % 3];
}
)";
  Microsoft::WRL::ComPtr<ID3DBlob> blob;
  Microsoft::WRL::ComPtr<ID3DBlob> errors;
  CHECK(SUCCEEDED(D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, blob.GetAddressOf(), errors.GetAddressOf())));
  const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
  const std::vector<uint8_t> shader(bytes, bytes + blob->GetBufferSize());
  const dxbc::Program program = dxbc::Read(shader);
  const std::vector<uint32_t>& tokens = program.tokens;
  CHECK(!tokens.empty());

  // 2 and 3.
  constexpr std::array<uint32_t, 4> DECLARATION = dxbc::ConstantBufferDeclaration(5, 3);
  CHECK(std::ranges::search(tokens, DECLARATION).size() == DECLARATION.size());
  size_t instructions = 0;
  size_t custom_data = 0;
  size_t at = 2;
  while (at < tokens.size()) {
    const size_t length = dxbc::Length(tokens, at);
    CHECK(length != 0);
    custom_data += ((tokens[at] & 0x7FF) == dxbc::OP_CUSTOMDATA ? 1 : 0);
    ++instructions;
    at += length;
  }
  CHECK(at == tokens.size() && custom_data == 1);
  CHECK(dxbc::Write(shader, program) == shader);
  std::printf("2, 3. cb5[3] declared as fxc writes it; %zu instructions (one of custom data), written back byte for byte\n", instructions);

  // 4. Each broken in one place, from the good one (the control).
  CHECK(ReadGuarded(shader) == Outcome::TAKEN);
  const size_t chunk_at = 32 + (4 * program.chunk);
  const size_t program_at = program.offsets[program.chunk];
  const size_t input_chunk = dxbc::internal::FindChunk(shader, program, "ISGN");
  CHECK(input_chunk < program.offsets.size());
  const size_t inputs_at = program.offsets[input_chunk];
  const size_t last_at = std::ranges::max(program.offsets);
  CHECK(last_at != program_at && last_at != inputs_at);
  struct Broken {
    const char* name;
    size_t at;
    uint32_t value;
  };
  const std::array<Broken, 10> broken = {{
      {.name = "a chunk's offset 2^32 - 8", .at = chunk_at, .value = 0xFFFFFFF8u},
      {.name = "a chunk's offset 2^32 - 1", .at = chunk_at, .value = 0xFFFFFFFFu},
      {.name = "a chunk's offset 4 bytes before the end", .at = chunk_at, .value = static_cast<uint32_t>(shader.size() - 4)},
      {.name = "the program's size 2^32 - 4", .at = program_at + 4, .value = 0xFFFFFFFCu},
      {.name = "the program's size 2^32 - its offset - 8", .at = program_at + 4, .value = 0u - static_cast<uint32_t>(program_at) - 8u},
      {.name = "the program's size 4 too many", .at = program_at + 4, .value = static_cast<uint32_t>(shader.size() - program_at - 8 + 4)},
      {.name = "the input signature's size 2^32 - 4", .at = inputs_at + 4, .value = 0xFFFFFFFCu},
      {.name = "the last chunk's size 4 too many", .at = last_at + 4, .value = static_cast<uint32_t>(shader.size() - last_at - 8 + 4)},
      {.name = "2^30 chunks", .at = 28, .value = 0x40000000u},
      {.name = "2^32 - 1 chunks", .at = 28, .value = 0xFFFFFFFFu},
  }};
  int failures = 0;
  for (const Broken& kind : broken) {
    std::vector<uint8_t> code = shader;
    CHECK(kind.at + 4 <= code.size());
    Put(&code, kind.at, kind.value);
    constexpr std::array<const char*, 4> OUTCOMES = {"refused", "FAIL: taken", "FAIL: read past the end", "FAIL: threw"};
    const Outcome outcome = ReadGuarded(code);
    std::printf("4. %s: %s\n", kind.name, OUTCOMES[static_cast<size_t>(outcome)]);
    failures += (outcome == Outcome::REFUSED ? 0 : 1);
  }
  CHECK(Get(shader, 24) == shader.size());

  // A signature's count whose elements' 24 bytes each pass 2^32 (32-bit: 8 left over): refused, none of them read.
  std::vector<dxbc::internal::Element> elements;
  CHECK(dxbc::internal::ReadElements(shader, program, input_chunk, &elements) && elements.size() == 2);
  std::vector<uint8_t> counted = shader;
  Put(&counted, inputs_at + 8, 0x0AAAAAABu);
  elements.clear();
  const bool counted_refused = !dxbc::internal::ReadElements(counted, program, input_chunk, &elements) && elements.empty();
  std::printf("4. a signature of 0x0AAAAAAB elements: %s\n", counted_refused ? "refused" : "FAIL: read");
  failures += (counted_refused ? 0 : 1);

  // Length, on tokens that end inside what they declare. Behind the first one's end lies a 1, a length that would fit.
  std::vector<uint32_t> custom_data_alone = {0, 0, dxbc::OP_CUSTOMDATA, 1};
  custom_data_alone.pop_back();
  const std::vector<uint32_t> custom_data_too_long = {0, 0, dxbc::OP_CUSTOMDATA, 0xFFFFFFFFu};
  const std::vector<uint32_t> mov_cut = {0, 0, dxbc::OP_MOV | (5u << 24), 0, 0};
  CHECK(dxbc::Length(custom_data_alone, 2) == 0);
  CHECK(dxbc::Length(custom_data_too_long, 2) == 0);
  CHECK(dxbc::Length(mov_cut, 2) == 0);
  CHECK(failures == 0);
  std::printf("PASS\n");
  return 0;
}
