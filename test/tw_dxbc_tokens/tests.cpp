// twattila/dxbc.hpp's opcodes, declarations and bounds (R-2338d S8, R-2339 N8), no device:
// 1. Every OP_ constant is Microsoft's (D3D12TokenizedProgramFormat.hpp, D3D10_SB_OPCODE_TYPE), and so are the ranges the
//    patches take for declarations (143 to 162, 206).
// 2. ConstantBufferDeclaration is what fxc writes for a constant buffer read at literal indices.
// 3. A shader of fxc's: read, every instruction's length adds up to the program, written back byte for byte.
// 4. Malformed containers (an offset or any chunk's size too large, too many chunks or signature elements, a program cut
//    inside an instruction, custom data whose length is missing or too long): refused, nothing read past the end (the bytes
//    lie against a page that faults).
// 5. ReadReflection gives what fxc's own D3DReflect gives for shaders of Shader Model 4.0, 4.1 and 5.0: each binding's name,
//    kind, dimension, slot and count, each constant buffer's name and size, each constant's name, buffer, offset, size and
//    whether it is used. Control: one constant's offset changed in the bytes must differ.
// 6. ReadReflection on containers cut at every length (also with their size put right, so the chunks have to catch it) and
//    with every word of the resource definitions replaced by each of eight wild values: never a read past the end, never a
//    throw; a shader without the chunk gives none.
// 7. The soldiers' number patches (R-2397: TrimOutputs, AddDrawNumbers, AddDrawNumbersToPixel, FastGeometryShader) on small shaders of
//    fxc's: what Microsoft's disassembler reads in them, and every shader they must refuse.
// 8. IsFastGeometryShader: the generator's one-vertex form taken; three or two vertices, a changed, missing or doubled part, a shared
//    register 13: refused. Bytes only, nothing is drawn (such a shader behind NVIDIA's function stops the card).
// 9. Those functions on malformed shaders: every 4 bytes of a good one replaced in turn, against the same page.
// 10. MotionProgram (a thing's place now and in the last frame in one vertex shader): on small shaders of fxc's and on every
//    vertex shader of the folders given as arguments (but the Xbox's) that places its vertices with PerView's global_ViewProjection: made; the input
//    signature the game's in bytes; the first half of the program reads each constant buffer at its own slot alone, the second
//    half at the free one alone, as often; every buffer declared twice with the same size; SV_Position, TEXCOORD0 and TEXCOORD1 the
//    only outputs; Microsoft's disassembler reads it. Refused: a clip distance, a second ret, eight buffers.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <deps/d3d12/include/directx/D3D12TokenizedProgramFormat.hpp>

#include "src/games/twattila/dxbc.hpp"

namespace dxbc = twattila::dxbc;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

#define SAME_10(name) static_assert(dxbc::OP_##name == D3D10_SB_OPCODE_##name)
#define SAME_11(name) static_assert(dxbc::OP_##name == D3D11_SB_OPCODE_##name)
SAME_10(ADD);
SAME_10(AND);
SAME_10(BREAK);
SAME_10(BREAKC);
SAME_10(CALL);
SAME_10(CALLC);
SAME_10(CASE);
SAME_10(CONTINUE);
SAME_10(CONTINUEC);
SAME_10(DISCARD);
SAME_10(DIV);
SAME_10(DP2);
SAME_10(DP3);
SAME_10(DP4);
SAME_10(ELSE);
SAME_10(ENDIF);
SAME_10(ENDLOOP);
SAME_10(ENDSWITCH);
SAME_10(EQ);
SAME_10(FRC);
SAME_10(FTOU);
SAME_10(IADD);
SAME_10(IF);
SAME_10(IMAD);
SAME_10(IMUL);
SAME_10(ITOF);
SAME_10(LABEL);
SAME_10(LD);
SAME_10(LD_MS);
SAME_10(LOOP);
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
SAME_10(SWITCH);
SAME_10(SINCOS);
SAME_10(UDIV);
SAME_10(UMUL);
SAME_10(UTOF);
SAME_10(DCL_RESOURCE);
SAME_10(DCL_CONSTANT_BUFFER);
SAME_10(DCL_SAMPLER);
SAME_10(DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY);
SAME_10(DCL_GS_INPUT_PRIMITIVE);
SAME_10(DCL_MAX_OUTPUT_VERTEX_COUNT);
SAME_10(DCL_INPUT);
SAME_10(DCL_INPUT_SGV);
SAME_10(DCL_INPUT_SIV);
SAME_10(DCL_INPUT_PS);
SAME_10(DCL_INPUT_PS_SGV);
SAME_10(DCL_INPUT_PS_SIV);
SAME_10(DCL_OUTPUT);
SAME_10(DCL_OUTPUT_SIV);
SAME_10(DCL_TEMPS);
SAME_10(DCL_INDEXABLE_TEMP);
SAME_10(DCL_GLOBAL_FLAGS);
static_assert(dxbc::OP_GATHER4 == D3D10_1_SB_OPCODE_GATHER4);
SAME_11(EMIT_STREAM);
SAME_11(GATHER4_C);
SAME_11(GATHER4_PO);
SAME_11(GATHER4_PO_C);
SAME_11(UADDC);
SAME_11(USUBB);
SAME_11(SWAPC);
SAME_11(DCL_STREAM);
SAME_11(DCL_FUNCTION_BODY);
SAME_11(LD_RAW);
static_assert(D3D11_SB_OPCODE_DCL_STREAM == 143 && D3D11_SB_OPCODE_DCL_RESOURCE_STRUCTURED == 162 && D3D11_SB_OPCODE_DCL_GS_INSTANCE_COUNT == 206);
static_assert(dxbc::internal::PIXEL_PROGRAM == D3D10_SB_PIXEL_SHADER && dxbc::internal::VERTEX_PROGRAM == D3D10_SB_VERTEX_SHADER
              && dxbc::internal::GEOMETRY_PROGRAM == D3D10_SB_GEOMETRY_SHADER);
static_assert(dxbc::internal::OPERAND_TEMP == D3D10_SB_OPERAND_TYPE_TEMP && dxbc::internal::OPERAND_INPUT == D3D10_SB_OPERAND_TYPE_INPUT
              && dxbc::internal::OPERAND_OUTPUT == D3D10_SB_OPERAND_TYPE_OUTPUT && dxbc::internal::OPERAND_STREAM == D3D11_SB_OPERAND_TYPE_STREAM
              && dxbc::internal::OPERAND_PRIMITIVE_ID == D3D10_SB_OPERAND_TYPE_INPUT_PRIMITIVEID);
static_assert(dxbc::internal::VALUE_POSITION == D3D10_SB_NAME_POSITION && dxbc::internal::VALUE_VERTEX_ID == D3D10_SB_NAME_VERTEX_ID
              && dxbc::internal::VALUE_PRIMITIVE_ID == D3D10_SB_NAME_PRIMITIVE_ID && dxbc::internal::VALUE_INSTANCE_ID == D3D10_SB_NAME_INSTANCE_ID);
static_assert(D3D10_SB_PRIMITIVE_TRIANGLE == 3 && D3D10_SB_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP == 5 && D3D10_SB_INTERPOLATION_CONSTANT == 1
              && D3D10_SB_INTERPOLATION_LINEAR_NOPERSPECTIVE == 4);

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
// The number patches, every one, on one shader's bytes, whatever it is.
static Outcome PatchNumbers(const std::span<uint8_t>* code) {
  try {
    const auto parts = dxbc::ReadParts(*code);
    size_t made = (parts ? 1 : 0);
    made += dxbc::TrimOutputs(*code, {}).size();
    made += dxbc::AddDrawNumbers(*code, false).size() + dxbc::AddDrawNumbers(*code, true).size();
    made += dxbc::AddDrawNumbersToPixel(*code, dxbc::NumberSource::REGISTER).size() + dxbc::AddDrawNumbersToPixel(*code, dxbc::NumberSource::PRIMITIVE_ID).size();
    made += dxbc::FastGeometryShader(*code, dxbc::FastGeometryForm::ONE_VERTEX).size() + (dxbc::IsFastGeometryShader(*code) ? 1 : 0);
    return (made == 0 ? Outcome::REFUSED : Outcome::TAKEN);
  } catch (const std::exception&) {
    return Outcome::THREW;
  }
}
// ReadReflection's: every name it gives is read too (they point into the code).
static Outcome ReadDefinitions(const std::span<uint8_t>* code) {
  try {
    const auto reflection = dxbc::ReadReflection(*code);
    if (!reflection) return Outcome::REFUSED;
    size_t letters = 0;
    for (const auto& binding : reflection->bindings) letters += std::string(binding.name).size();
    for (const auto& buffer : reflection->buffers) letters += std::string(buffer.name).size();
    for (const auto& variable : reflection->variables) letters += std::string(variable.name).size();
    return (letters != 0 ? Outcome::TAKEN : Outcome::REFUSED);
  } catch (const std::exception&) {
    return Outcome::THREW;
  }
}
static Outcome RunGuarded(std::span<const uint8_t> source, Outcome (*run)(const std::span<uint8_t>*)) {
  const GuardedBytes guarded(source);
  const std::span<uint8_t>* code = &guarded.bytes;
  Outcome outcome = Outcome::REFUSED;
  [&outcome, code, run] {
    __try {
      outcome = run(code);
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

static std::vector<uint8_t> Compile(std::string_view source, const char* target) {
  Microsoft::WRL::ComPtr<ID3DBlob> blob;
  Microsoft::WRL::ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, 0, 0, blob.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    return {};
  }
  const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
  return {bytes, bytes + blob->GetBufferSize()};
}
static std::string Disassemble(const std::vector<uint8_t>& code) {
  Microsoft::WRL::ComPtr<ID3DBlob> blob;
  if (code.empty() || FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, blob.GetAddressOf()))) return {};
  return static_cast<const char*>(blob->GetBufferPointer());
}

// 7 to 9. Returns the failures.
static int CheckNumbers() {
  int failures = 0;
  const auto row = [&failures](int part, const char* name, bool good) {
    std::printf("%d. %s: %s\n", part, name, good ? "ok" : "FAIL");
    failures += (good ? 0 : 1);
  };
  // A vertex shader with a sine and cosine into two outputs, an integer division's two results, an output of two parts, a clip distance.
  const std::string vertex_head = "cbuffer constants : register(b0) { row_major float4x4 projection; float4 turn; };\n";
  const std::string vertex_body = R"(
struct Out { float4 position : SV_Position; float s : SINE; float4 b : B; float c : COSINE; nointerpolation uint q : QUOTIENT; float2 d : D; nointerpolation uint r : REST; };
Out main(float3 place : POSITION, uint4 number : NUMBER, uint instance : SV_InstanceID) {
  Out o; o.position = mul(projection, float4(place, 1)); sincos(place.x + instance, o.s, o.c); o.b = place.xyzx * turn; o.d = place.xy;
  o.q = number.x / number.y; o.r = number.x % number.y; return o;
}
)";
  // fxc writes one result an instruction into an output; both of sincos' and udiv's as the game's compiler may: by hand, in one each.
  const std::vector<uint8_t> compiled = Compile(vertex_head + vertex_body, "vs_4_0");
  dxbc::Program two_results = dxbc::Read(compiled);
  constexpr uint32_t SINCOS = dxbc::OP_SINCOS | (7u << 24);
  constexpr uint32_t UDIV = dxbc::OP_UDIV | (8u << 24);
  const auto sincos_at = std::ranges::find(two_results.tokens, SINCOS);
  if (sincos_at == two_results.tokens.end() || std::ranges::count(two_results.tokens, UDIV) != 2) return 1;
  const std::array<uint32_t, 7> sincos = {SINCOS, 0x00102012u, 1, 0x00102022u, 1, 0x0010000Au, 0};  // o1.x, o1.y, r0.x; two mov go
  two_results.tokens.erase(std::ranges::copy(sincos, sincos_at).out, sincos_at + 17);
  const auto udiv_at = std::ranges::find(two_results.tokens, UDIV);
  const std::array<uint32_t, 9> udiv = {dxbc::OP_UDIV | (9u << 24), 0x00102012u, 3, 0x00102022u, 3, 0x0010100Au, 1, 0x0010101Au, 1};  // o3.x, o3.y, v1.x, v1.y
  two_results.tokens.erase(std::ranges::copy(udiv, udiv_at).out, udiv_at + 16);
  two_results.tokens[1] = static_cast<uint32_t>(two_results.tokens.size());
  const std::vector<uint8_t> vertex = dxbc::Write(compiled, two_results);
  const std::vector<uint8_t> pixel = Compile(R"(
float4 main(float4 position : SV_Position, float s : SINE, float4 b : B) : SV_Target { clip(b.x); return float4(b.xz, s, 1); }
)", "ps_4_0");
  const std::string game = Disassemble(vertex);
  const auto has = [](const std::string& text, std::string_view line) { return text.find(line) != std::string::npos; };
  const auto parts = dxbc::ReadParts(pixel);
  row(7, "the fixtures: sincos and udiv with two outputs each", has(game, "sincos o1.x, o1.y, r0.x\nmov o1.zw") && has(game, "udiv o3.x, o3.y, v1.x, v1.y\nret") && parts.has_value());
  if (failures != 0) return failures;
  const std::vector<uint8_t> trimmed_code = dxbc::TrimOutputs(vertex, *parts);
  const std::string trimmed = Disassemble(trimmed_code);
  const auto elements = [](const std::vector<uint8_t>& code, const char (&tag)[5]) {
    const dxbc::Program program = dxbc::Read(code);
    std::vector<dxbc::internal::Element> read;
    dxbc::internal::ReadElements(code, program, dxbc::internal::FindChunk(code, program, tag), &read);
    return read;
  };
  bool masks = true;
  bool unread = false;
  for (const auto& output : elements(trimmed_code, "OSGN")) {
    const uint32_t read = (output.system_value == 1 ? 0xFu : (*parts)[output.reg]);
    const uint32_t written = output.mask & ~output.rw_mask & 0xFu;
    masks = masks && written == (output.mask & read);
    unread = unread || written == 0;
  }
  row(7, "TrimOutputs: the signature writes what is read, the rest never", masks && unread);
  row(7, "TrimOutputs: the unread cosine and quotient into temporaries, the sine kept",
      has(trimmed, "sincos o1.x, r2.y, r0.x") && has(trimmed, "udiv r3.x, r3.y, v1.x, v1.y") && has(trimmed, "dcl_temps 4"));
  dxbc::PartMasks everything;
  everything.fill(0xF);
  row(7, "TrimOutputs: every part read = the shader byte for byte", dxbc::TrimOutputs(vertex, everything) == vertex);

  const std::vector<uint8_t> record_code = dxbc::AddDrawNumbers(trimmed_code, false);
  const std::string record = Disassemble(record_code);
  row(7, "AddDrawNumbers: o12.x = b10[0].x + the instance", has(record, "dcl_constantbuffer CB10[1]") && has(record, "iadd o12.x, cb10[0].xxxx, v2.x") && !has(record, "o13"));
  const std::string both = Disassemble(dxbc::AddDrawNumbers(vertex, true));
  row(7, "AddDrawNumbers: o13.x = SV_VertexID in the next input register", has(both, "dcl_input_sgv v3.x, vertex_id") && has(both, "mov o13.x, v3.x") && has(both, "vs_4_0"));
  std::string wide_inputs;
  for (int input = 0; input < 14; ++input) wide_inputs += "float4 i" + std::to_string(input) + " : I" + std::to_string(input) + ", ";
  const std::string wide = Disassemble(dxbc::AddDrawNumbers(Compile("float4 main(" + wide_inputs + "float4 last : LAST, uint n : SV_InstanceID) : SV_Position { return last + i0 + i13 + n; }", "vs_4_0"), true));
  row(7, "AddDrawNumbers: 16 inputs taken, the 17th needs vs_4_1", has(wide, "vs_4_1") && has(wide, "dcl_input_sgv v16.x, vertex_id"));

  const std::string by_register = Disassemble(dxbc::AddDrawNumbersToPixel(pixel, dxbc::NumberSource::REGISTER));
  row(7, "AddDrawNumbersToPixel: o6.xy from v12.x and v13.x, o7.x = 2 + depth, before the clip",
      has(by_register, "dcl_input_ps constant v13.x") && has(by_register, "utof o6.x, v12.x\n") && has(by_register, "utof o6.y, v13.x\n")
          && has(by_register, "add o7.x, v0.z, l(2.000000)") && by_register.find("add o7.x") < by_register.find("discard"));
  const std::string by_primitive = Disassemble(dxbc::AddDrawNumbersToPixel(pixel, dxbc::NumberSource::PRIMITIVE_ID));
  row(7, "AddDrawNumbersToPixel: v13.x = SV_PrimitiveID", has(by_primitive, "dcl_input_ps_sgv constant v13.x, primitive_id"));

  // With the surface: the word of a draw without motion, the view depth, the normal's target; none without the position; target 5 the shader's own: refused.
  const std::string surface_numbers = Disassemble(dxbc::AddDrawNumbersToPixel(pixel, dxbc::NumberSource::REGISTER, true));
  const auto writes_normal = [&](const std::string& text) {
    return has(text, "CB11[3], immediateIndexed") && has(text, "deriv_rtx r") && has(text, "deriv_rty r") && has(text, "l(65534.000000") && has(text, "or o5.x, r") && !has(text, "mov o5.x");
  };
  row(7, "AddDrawNumbersToPixel, the surface too: o7.y = the position's w, the normal, before the clip",
      has(surface_numbers, "dcl_output o7.xy") && has(surface_numbers, "dcl_output o5.x") && has(surface_numbers, "add o7.x, v0.z, l(2.000000)") && has(surface_numbers, "mov o7.y, v0.w")
          && writes_normal(surface_numbers) && surface_numbers.find("or o5.x") < surface_numbers.find("discard"));
  constexpr uint32_t MOTION_REGISTER = 14;
  const std::string surface_motion = Disassemble(dxbc::AddMotionTargets(pixel, MOTION_REGISTER, true));
  row(7, "AddMotionTargets, the surface too: the word, the position's w, the normal, before the clip",
      has(surface_motion, "dcl_output o7.xy") && has(surface_motion, "or r") && has(surface_motion, "movc o7.x") && has(surface_motion, "mov o7.y, v0.wwww")
          && writes_normal(surface_motion) && surface_motion.find("movc o7.x") < surface_motion.find("discard"));
  const std::vector<uint8_t> no_position = Compile("float4 main(float4 a : A) : SV_Target { return a; }", "ps_4_0");
  const std::string no_position_text = Disassemble(dxbc::AddMotionTargets(no_position, MOTION_REGISTER, true));
  row(7, "AddMotionTargets, the surface without a position: the motion's depth as before, the rest 0",
      has(no_position_text, "div o7.x, v14.zzzz, v14.wwww") && has(no_position_text, "mov o7.y, l(0") && has(no_position_text, "mov o5.x, l(0"));
  const std::vector<uint8_t> five_targets = Compile("void main(float4 p : SV_Position, out float4 a : SV_Target0, out float4 b : SV_Target5) { a = p; b = p; }", "ps_4_0");
  row(7, "refused with the surface alone: target 5 taken",
      dxbc::AddMotionTargets(five_targets, MOTION_REGISTER, true).empty() && !dxbc::AddMotionTargets(five_targets, MOTION_REGISTER).empty()
          && dxbc::AddDrawNumbersToPixel(five_targets, dxbc::NumberSource::REGISTER, true).empty() && !dxbc::AddDrawNumbersToPixel(five_targets, dxbc::NumberSource::REGISTER).empty());

  // A plant's: the view depth below 0, nothing else changes.
  const std::string plant_numbers = Disassemble(dxbc::AddDrawNumbersToPixel(pixel, dxbc::NumberSource::REGISTER, true, true));
  const std::string plant_motion = Disassemble(dxbc::AddMotionTargets(pixel, MOTION_REGISTER, true, true));
  const auto unmarked = [](std::string text, std::string_view marked, std::string_view plain) {
    const size_t at = text.find(marked);
    return (at == std::string::npos ? std::string() : text.replace(at, marked.size(), plain));
  };
  row(7, "a plant's view depth goes out below 0, the rest as it was",
      unmarked(plant_numbers, "mov o7.y, -v0.w", "mov o7.y, v0.w") == surface_numbers && unmarked(plant_motion, "mov o7.y, -v0.wwww", "mov o7.y, v0.wwww") == surface_motion);
  // What stands: its word, its view depth, no motion.
  const std::string standing = Disassemble(dxbc::AddSurfaceTargets(pixel, false));
  row(7, "AddSurfaceTargets: the word of the position's z, the view depth its w, the normal, no o6, before the clip",
      has(standing, "dcl_output o5.x") && has(standing, "dcl_output o7.xy") && has(standing, "and o7.x") && writes_normal(standing) && has(standing, "mov o7.y, r") && !has(standing, "o6")
          && has(standing, "l(1.000000)") && standing.find("mov o7.y") < standing.find("discard"));
  row(7, "the normal in shader model 5: the coarse pair, as fxc makes ddx and ddy",
      [&] {
        const std::string text = Disassemble(dxbc::AddSurfaceTargets(Compile("float4 main(float4 p : SV_Position, float a : A) : SV_Target { clip(a - 0.1f); return p.x * a; }", "ps_5_0"), false));
        return has(text, "deriv_rtx_coarse r") && has(text, "deriv_rty_coarse r") && has(text, "or o5.x, r");
      }());
  row(7, "a card's mark in place of the normal, no rows read",
      [&] {
        const std::string text = Disassemble(dxbc::AddSurfaceTargets(pixel, false, dxbc::FACE_FAR_TREE));
        const std::string moving = Disassemble(dxbc::AddMotionTargets(pixel, MOTION_REGISTER, true, false, dxbc::FACE_FLAT_SOLDIER));
        return has(text, "mov o5.x, l(-1)") && !has(text, "CB11") && !has(text, "deriv_rt") && has(moving, "mov o5.x, l(-2)");
      }());
  row(7, "a program with a buffer of its own at the rows' slot: no normal, the rest as ever",
      [&] {
        const std::string text = Disassemble(dxbc::AddSurfaceTargets(Compile("cbuffer own : register(b11) { float4 value; } float4 main(float4 p : SV_Position) : SV_Target { return p * value; }", "ps_4_0"), false));
        return has(text, "mov o5.x, l(0)") && has(text, "mov o7.y, r") && has(text, "CB11[1]");
      }());
  row(7, "AddSurfaceTargets: a plant's below 0", has(Disassemble(dxbc::AddSurfaceTargets(pixel, true)), "mov o7.y, -r"));
  const auto with_depth = [](std::string_view depth) {
    return Compile("float4 main(float4 p : SV_Position, float2 zw : ZW, out float d : SV_Depth) : SV_Target { " + std::string(depth) + " clip(zw.x - 0.1f); return zw.xyxy * p.x; }", "ps_4_0");
  };
  const std::string own_depth = Disassemble(dxbc::AddSurfaceTargets(with_depth("d = zw.x / zw.y;"), false));
  row(7, "AddSurfaceTargets, a depth of its own: the word of it, the view depth what it is divided by",
      has(own_depth, "div r") && has(own_depth, ", v1.x, v1.y") && has(own_depth, "mov oDepth, r") && has(own_depth, ".z, v1.y") && has(own_depth, "and o7.x") && has(own_depth, "mov o7.y, r")
          && !has(own_depth, "div oDepth"));
  row(7, "AddSurfaceTargets refused: a depth that is no division, one inside a block, target 5 taken, no position, no target",
      dxbc::AddSurfaceTargets(with_depth("d = zw.x;"), false).empty() && dxbc::AddSurfaceTargets(with_depth("[branch] if (zw.x > 0.5f) d = zw.x / zw.y; else d = zw.y / zw.x;"), false).empty()
          && dxbc::AddSurfaceTargets(five_targets, false).empty() && dxbc::AddSurfaceTargets(no_position, false).empty()
          && dxbc::AddSurfaceTargets(Compile("void main(float4 p : SV_Position) { clip(p.x - 1.f); }", "ps_4_0"), false).empty());
  row(7, "AddSurfaceTargets: a moving draw's patch refuses what it made", dxbc::AddMotionTargets(dxbc::AddSurfaceTargets(pixel, false), MOTION_REGISTER, true).empty());

  // Refused.
  const auto vertex_refused = [&](const char* name, const std::string& source) {
    const std::vector<uint8_t> code = Compile(source, "vs_4_0");
    row(7, name, !code.empty() && dxbc::AddDrawNumbers(code, true).empty());
  };
  vertex_refused("refused: a vertex shader with b10 of its own", "cbuffer own : register(b10) { float4 value; }; float4 main(uint n : SV_InstanceID) : SV_Position { return value * n; }");
  vertex_refused("refused: no SV_InstanceID", "float4 main(float4 p : POSITION) : SV_Position { return p; }");
  vertex_refused("refused: an SV_VertexID of its own", "float4 main(uint n : SV_InstanceID, uint v : SV_VertexID) : SV_Position { return n + v; }");
  vertex_refused("refused: an output at register 12", "struct O { float4 p : SV_Position; float4 a[12] : A; }; O main(float4 p : POSITION, uint n : SV_InstanceID) { O o; o.p = p; for (int i = 0; i < 12; ++i) o.a[i] = p * n; return o; }");
  vertex_refused("refused: two rets", "float4 main(float4 p : POSITION, uint n : SV_InstanceID) : SV_Position { [branch] if (n > 3) return p; return p * n; }");
  row(7, "refused: a pixel shader as a vertex shader, a vertex shader as a pixel shader",
      dxbc::AddDrawNumbers(pixel, false).empty() && dxbc::TrimOutputs(pixel, everything).empty() && dxbc::FastGeometryShader(pixel, dxbc::FastGeometryForm::ONE_VERTEX).empty()
          && dxbc::AddDrawNumbersToPixel(vertex, dxbc::NumberSource::REGISTER).empty() && !dxbc::ReadParts(vertex));
  const auto pixel_refused = [&](const char* name, const std::string& source) {
    const std::vector<uint8_t> code = Compile(source, "ps_4_0");
    row(7, name, !code.empty() && dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::REGISTER).empty() && dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::PRIMITIVE_ID).empty());
  };
  pixel_refused("refused: target 6 taken", "void main(float4 p : SV_Position, out float4 a : SV_Target0, out float4 b : SV_Target6) { a = p; b = p; }");
  pixel_refused("refused: a depth of its own", "void main(float4 p : SV_Position, out float4 a : SV_Target0, out float d : SV_Depth) { a = p; d = p.x; }");
  pixel_refused("refused: no SV_Position", "float4 main(float4 a : A) : SV_Target { return a; }");
  pixel_refused("refused: register 12 taken", "float4 main(float4 p : SV_Position, float4 a[12] : A) : SV_Target { return a[11] + p; }");
  const std::vector<uint8_t> own_number = Compile("float4 main(float4 p : SV_Position, uint n : SV_PrimitiveID) : SV_Target { return p * n; }", "ps_4_0");
  row(7, "refused: an SV_PrimitiveID of its own, for PRIMITIVE_ID alone",
      dxbc::AddDrawNumbersToPixel(own_number, dxbc::NumberSource::PRIMITIVE_ID).empty() && !dxbc::AddDrawNumbersToPixel(own_number, dxbc::NumberSource::REGISTER).empty());
  const std::vector<uint8_t> clipped = Compile("struct O { float4 p : SV_Position; float a : A; float d : SV_ClipDistance0; }; O main(float4 p : POSITION, uint n : SV_InstanceID) { O o; o.p = p; o.a = n; o.d = dot(p, p) * p.y; return o; }", "vs_4_0");
  const std::string clipped_text = Disassemble(dxbc::TrimOutputs(clipped, {}));
  row(7, "TrimOutputs: a clip distance nobody reads stays", has(clipped_text, "clip_distance") && has(clipped_text, "mul o2.x, "));
  row(7, "refused: a fast geometry shader behind a clip distance", dxbc::FastGeometryShader(clipped, dxbc::FastGeometryForm::ONE_VERTEX).empty());
  row(7, "refused: a fast geometry shader behind a vertex shader with register 13 in use", dxbc::FastGeometryShader(dxbc::AddDrawNumbers(vertex, true), dxbc::FastGeometryForm::ONE_VERTEX).empty());

  // 8. The good form, then each broken in one place.
  const std::vector<uint8_t> fast = dxbc::FastGeometryShader(record_code, dxbc::FastGeometryForm::ONE_VERTEX);
  const std::vector<uint8_t> three = dxbc::FastGeometryShader(record_code, dxbc::FastGeometryForm::THREE_VERTICES);
  const std::string fast_text = Disassemble(fast);
  row(8, "the one-vertex form, read by the disassembler", has(fast_text, "dcl_maxout 1\n") && has(fast_text, "mov o12.x, v[0][12].x\n") && has(fast_text, "mov o0.xyzw, v[0][0].xyzw\n") && has(fast_text, "mov o2.xz, v[0][2].xxzx\n") && has(fast_text, "mov o13.x, vPrim") && has(fast_text, "emit_stream m0"));
  row(8, "the one-vertex form taken", dxbc::IsFastGeometryShader(fast));
  row(8, "refused: three vertices kept", !three.empty() && !dxbc::IsFastGeometryShader(three));
  const dxbc::Program program = dxbc::Read(fast);
  constexpr uint32_t VERTEX_PART = 0x00201E46u;
  const auto changed = [&](const auto& change) {
    dxbc::Program copy = program;
    change(&copy.tokens);
    copy.tokens[1] = static_cast<uint32_t>(copy.tokens.size());
    const std::vector<uint8_t> code = dxbc::Write(fast, copy);
    return !Disassemble(code).empty() && !dxbc::IsFastGeometryShader(code);
  };
  row(8, "the same bytes written again taken (the control of the next rows)", dxbc::IsFastGeometryShader(dxbc::Write(fast, program)));
  const auto find = [](std::vector<uint32_t>* tokens, uint32_t token) { return std::ranges::find(*tokens, token); };
  constexpr uint32_t COUNT = dxbc::OP_DCL_MAX_OUTPUT_VERTEX_COUNT | (2u << 24);
  constexpr uint32_t COPY = dxbc::OP_MOV | (6u << 24);
  constexpr uint32_t EMIT = dxbc::OP_EMIT_STREAM | (3u << 24);
  row(8, "refused: two vertices declared", changed([&](std::vector<uint32_t>* tokens) { *(find(tokens, COUNT) + 1) = 2; }));
  row(8, "refused: two vertices kept", changed([&](std::vector<uint32_t>* tokens) {
        *(find(tokens, COUNT) + 1) = 2;
        std::vector<uint32_t> second(find(tokens, COPY), tokens->end() - 1);
        for (uint32_t& token : second) token = (&token > second.data() && *(&token - 1) == VERTEX_PART ? 1u : token);
        tokens->insert(tokens->end() - 1, second.begin(), second.end());
      }));
  row(8, "refused: two emits", changed([&](std::vector<uint32_t>* tokens) { tokens->insert(tokens->end() - 1, {EMIT, 0x00110000u, 0u}); }));
  row(8, "refused: a part from vertex 1", changed([&](std::vector<uint32_t>* tokens) { *(find(tokens, VERTEX_PART) + 1) = 1; }));
  row(8, "refused: a part's components swapped", changed([&](std::vector<uint32_t>* tokens) { *find(tokens, VERTEX_PART) = 0x00201B46u; }));
  row(8, "refused: a part negated", changed([&](std::vector<uint32_t>* tokens) {
        const auto part = find(tokens, VERTEX_PART);
        *part |= 0x80000000u;
        *(part - 3) += 1u << 24;
        tokens->insert(part + 1, 0x41u);
      }));
  row(8, "refused: a part saturated", changed([&](std::vector<uint32_t>* tokens) { *find(tokens, COPY) |= 1u << 13; }));
  row(8, "refused: a part from another register", changed([&](std::vector<uint32_t>* tokens) { *(find(tokens, VERTEX_PART) + 2) = 12; }));
  row(8, "refused: a part left out", changed([&](std::vector<uint32_t>* tokens) { const auto copy = find(tokens, COPY); tokens->erase(copy, copy + 6); }));
  row(8, "refused: a part copied twice", changed([&](std::vector<uint32_t>* tokens) { const std::vector<uint32_t> copy(find(tokens, COPY), find(tokens, COPY) + 6); tokens->insert(find(tokens, COPY), copy.begin(), copy.end()); }));
  row(8, "refused: another instruction between", changed([&](std::vector<uint32_t>* tokens) { tokens->insert(find(tokens, COPY), dxbc::OP_RET | (1u << 24)); }));
  row(8, "refused: a line list out", changed([&](std::vector<uint32_t>* tokens) { *find(tokens, dxbc::OP_DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY | (1u << 24) | (5u << 11)) = dxbc::OP_DCL_GS_OUTPUT_PRIMITIVE_TOPOLOGY | (1u << 24) | (3u << 11); }));
  row(8, "refused: the number at register 12, shared", changed([&](std::vector<uint32_t>* tokens) {
        // Both the declaration's and the write's o13.x become o12.y.
        for (size_t at = 0; at + 1 < tokens->size(); ++at) {
          if ((*tokens)[at] == 0x00102012u && (*tokens)[at + 1] == 13) {
            (*tokens)[at] = 0x00102022u;
            (*tokens)[at + 1] = 12;
          }
        }
      }));
  row(8, "refused: a part beside the number at register 13", changed([&](std::vector<uint32_t>* tokens) {
        for (size_t at = 0; at + 1 < tokens->size(); ++at) {
          if ((*tokens)[at] == 0x00102012u && (*tokens)[at + 1] == 12) {
            (*tokens)[at] = 0x00102022u;
            (*tokens)[at + 1] = 13;
          }
        }
      }));

  // Its output signature (28 bytes an element, its stream first): the program is the good one.
  const size_t outputs_at = program.offsets[dxbc::internal::FindChunk(fast, program, "OSG5")] + 8;
  const uint32_t output_count = Get(fast, outputs_at);
  const auto renamed = [&](uint32_t element, size_t field, uint32_t value) {
    std::vector<uint8_t> code = fast;
    Put(&code, outputs_at + 8 + (28 * size_t{element}) + field, value);
    return code != fast && !dxbc::IsFastGeometryShader(code);
  };
  row(8, "refused: a signature that gives a part another index", renamed(1, 8, 9));
  row(8, "refused: a signature that gives a part another register", renamed(1, 20, 11));
  row(8, "refused: a signature that gives the number register 12", renamed(output_count - 1, 20, 12));
  row(8, "refused: a signature that calls a written part unwritten", renamed(1, 24, 0x0000FFFFu & Get(fast, outputs_at + 8 + 28 + 24) | 0xFF00u));
  row(8, "a part never written is named in the output signature all the same", output_count == elements(record_code, "OSGN").size() + 1);

  // 9. Every 4 bytes of each kind of shader replaced by values that end, wrap or run on.
  size_t runs = 0;
  size_t taken = 0;
  size_t past = 0;
  size_t threw = 0;
  constexpr std::array<uint32_t, 9> VALUES = {0u, 1u, 0x7Fu, 0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, 0x7F000036u, 0x01000036u, 0x00000035u};
  for (const std::vector<uint8_t>* good : {&vertex, &pixel, &record_code, &fast}) {
    row(9, "the shader itself taken (the control)", RunGuarded(*good, PatchNumbers) == Outcome::TAKEN);
    for (size_t at = 0; at + 4 <= good->size(); at += 4) {
      for (const uint32_t value : VALUES) {
        std::vector<uint8_t> code = *good;
        Put(&code, at, value);
        const Outcome outcome = RunGuarded(code, PatchNumbers);
        ++runs;
        taken += (outcome == Outcome::TAKEN ? 1 : 0);
        past += (outcome == Outcome::READ_PAST ? 1 : 0);
        threw += (outcome == Outcome::THREW ? 1 : 0);
      }
    }
  }
  std::printf("9. %zu malformed shaders: %zu still patched, %zu read past the end, %zu threw\n", runs, taken, past, threw);
  row(9, "no read past the end, nothing thrown", past == 0 && threw == 0 && runs > 8000);
  return failures;
}

// The rows in which `code`'s ReadReflection and `truth_code`'s D3DReflect differ; -1: either gives none.
static int CompareReflection(const std::vector<uint8_t>& code, const std::vector<uint8_t>& truth_code, size_t* rows) {
  Microsoft::WRL::ComPtr<ID3D11ShaderReflection> truth;
  const auto reflection = dxbc::ReadReflection(code);
  if (!reflection || FAILED(D3DReflect(truth_code.data(), truth_code.size(), IID_PPV_ARGS(truth.GetAddressOf())))) return -1;
  D3D11_SHADER_DESC desc = {};
  truth->GetDesc(&desc);
  if (reflection->bindings.size() != desc.BoundResources || reflection->buffers.size() != desc.ConstantBuffers) return -1;
  int different = 0;
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC binding = {};
    truth->GetResourceBindingDesc(index, &binding);
    const auto& read = reflection->bindings[index];
    const bool same = read.name == binding.Name && read.kind == static_cast<uint32_t>(binding.Type) && read.slot == binding.BindPoint
                      && read.count == binding.BindCount && read.dimension == static_cast<uint32_t>(binding.Dimension);
    different += (same ? 0 : 1);
    ++*rows;
  }
  size_t next = 0;
  for (UINT index = 0; index < desc.ConstantBuffers; ++index) {
    auto* buffer = truth->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    different += (reflection->buffers[index].name == buffer_desc.Name && reflection->buffers[index].size == buffer_desc.Size ? 0 : 1);
    ++*rows;
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable, ++next) {
      if (next >= reflection->variables.size()) return -1;
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      const auto& read = reflection->variables[next];
      const bool same = read.name == variable_desc.Name && read.buffer == index && read.offset == variable_desc.StartOffset
                        && read.size == variable_desc.Size && read.used == ((variable_desc.uFlags & D3D_SVF_USED) != 0);
      different += (same ? 0 : 1);
      ++*rows;
    }
  }
  return (next == reflection->variables.size() ? different : -1);
}

// What is wrong with `code`'s MotionProgram (none: nothing).
static std::string CheckMotionProgram(std::span<const uint8_t> code) {
  std::vector<dxbc::PastSlot> slots;
  const std::vector<uint8_t> made = dxbc::MotionProgram(code, &slots);
  if (made.empty()) return "refused";
  dxbc::internal::OpenShader game;
  dxbc::internal::OpenShader motion;
  if (!dxbc::internal::Open(code, 1, &game) || !dxbc::internal::Open(made, 1, &motion)) return "not readable";
  const auto chunk = [](std::span<const uint8_t> container, size_t offset) {
    uint32_t size = 0;
    std::memcpy(&size, container.data() + offset + 4, 4);
    return container.subspan(offset, size_t{8} + size);
  };
  if (!std::ranges::equal(chunk(code, game.program.offsets[game.input_chunk]), chunk(made, motion.program.offsets[motion.input_chunk]))) {
    return "another input signature";
  }
  if (motion.outputs.size() != 3 || motion.outputs[0].system_value != 1 || motion.outputs[1].name != "TEXCOORD" || motion.outputs[2].index != 1) {
    return "other outputs";
  }
  const std::vector<uint32_t>& tokens = motion.program.tokens;
  std::vector<std::array<uint32_t, 2>> declared;
  for (size_t at = 2; at < motion.first_instruction; at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) == dxbc::OP_DCL_CONSTANT_BUFFER) {
      declared.push_back({tokens[at + 2], tokens[at + 3]});
    }
  }
  if (declared.size() != 2 * slots.size()) return "other constant buffers";
  for (const dxbc::PastSlot& slot : slots) {
    for (const uint32_t place : {slot.now, slot.before}) {
      if (std::ranges::count(declared, std::array<uint32_t, 2>{place, slot.registers}) != 1) return "a constant buffer's declaration";
    }
  }
  // The body is the game's twice, then three movs of 5 tokens and the ret.
  const size_t body = tokens.size() - motion.first_instruction - 16;
  if (body != 2 * (game.program.tokens.size() - game.first_instruction - 1)) return "another length";
  std::array<size_t, 2> reads = {};
  std::string wrong;
  for (size_t at = motion.first_instruction; at < motion.first_instruction + body; at += dxbc::Length(tokens, at)) {
    if ((tokens[at] & 0x7FF) == dxbc::OP_CUSTOMDATA) continue;
    const size_t half = (at < motion.first_instruction + (body / 2) ? 0 : 1);
    const size_t end = at + dxbc::Length(tokens, at);
    for (size_t next = dxbc::internal::FirstOperand(tokens, at); next < end;) {
      dxbc::Operand operand;
      if (dxbc::ParseOperand(tokens, next, end, &operand) == 0) return "malformed";
      next += operand.length;
      if (operand.type == 2) return "an output inside the body";
      if (operand.type != 8) continue;
      ++reads[half];
      const bool own = std::ranges::any_of(slots, [&](const dxbc::PastSlot& slot) { return operand.index[0] == (half == 0 ? slot.now : slot.before); });
      if (!own) return "a constant read at the other frame's slot";
    }
  }
  if (reads[0] != reads[1] || reads[0] == 0) return "constants read another number of times";
  Microsoft::WRL::ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(made.data(), made.size(), 0, nullptr, text.GetAddressOf()))) return "the disassembler refuses it";
  return {};
}

static int CheckMotionPrograms(std::span<char*> folders) {
  const auto compile = [](std::string_view source, const char* target) {
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    std::vector<uint8_t> code;
    if (SUCCEEDED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, 0, 0, blob.GetAddressOf(), nullptr))) {
      const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
      code.assign(bytes, bytes + blob->GetBufferSize());
    }
    return code;
  };
  constexpr std::string_view SKINNED = R"(
cbuffer PerView : register(b12) { row_major float4x4 global_View, global_Projection, global_ViewProjection; };
cbuffer PerFrame : register(b13) { float4 global_Data; };
cbuffer bones : register(b0) { row_major float3x4 BoneMatrices[128]; };
cbuffer place : register(b1) { row_major float4x4 WorldMatrix; };
Texture2D<float4> noise : register(t0);
SamplerState wrap : register(s0);
static const float2 TABLE[4] = { {0, 1}, {1, 0}, {.5, .2}, {.3, .9} };
void main(float4 position : POSITION, uint4 indices : BLENDINDICES, float4 weights : BLENDWEIGHT, uint instance : SV_InstanceID,
          out float2 uv : TEXCOORD0, out float4 clip : SV_Position) {
  float3 posed = 0;
  for (uint bone = 0; bone < indices.w; ++bone) posed += weights[bone % 4] * mul(BoneMatrices[indices[bone % 4]], position);
  float phase, turn;
  sincos(global_Data.x + instance, phase, turn);
  posed += noise.SampleLevel(wrap, position.xy, 0).xyz * phase + turn;
  uv = TABLE[indices.x & 3] + position.xy;
  clip = mul(global_ViewProjection, mul(WorldMatrix, float4(posed, 1)));
}
)";
  int failures = 0;
  size_t made = 0;
  for (const char* target : {"vs_4_0", "vs_4_1", "vs_5_0"}) {
    const std::string wrong = CheckMotionProgram(compile(SKINNED, target));
    if (!wrong.empty()) {
      std::printf("FAIL 10. %s: %s\n", target, wrong.c_str());
      ++failures;
    }
    ++made;
  }
  std::string eight = "float4 main(float4 p : POSITION) : SV_Position { return p";
  for (int buffer = 7; buffer >= 0; --buffer) {
    eight = std::format("cbuffer c{0} : register(b{0}) {{ float4 v{0}; }};\n", buffer) + eight + std::format(" + v{}", buffer);
  }
  eight += "; }";
  const std::array<std::pair<const char*, std::string>, 3> refused = {{
      {"a clip distance", "cbuffer c : register(b0) { float4 v; }; void main(float4 p : POSITION, out float4 o : SV_Position, out float d : SV_ClipDistance) { o = p + v; d = p.x; }"},
      {"a second ret", "cbuffer c : register(b0) { float4 v; }; float4 main(float4 p : POSITION) : SV_Position { [branch] if (p.x > v.x) { return v; } return p; }"},
      {"eight buffers", eight},
  }};
  for (const auto& [name, source] : refused) {
    const std::vector<uint8_t> code = compile(source, "vs_4_0");
    std::vector<dxbc::PastSlot> slots;
    // fxc may write the second one without another ret.
    const auto opened = dxbc::Read(code);
    size_t temps_at = 0;
    size_t returns = 0;
    for (size_t at = dxbc::internal::FirstInstruction(opened.tokens, &temps_at); at != 0 && at < opened.tokens.size(); at += dxbc::Length(opened.tokens, at)) {
      returns += ((opened.tokens[at] & 0x7FF) == dxbc::OP_RET ? 1 : 0);
    }
    const bool wanted = std::string_view(name) != "a second ret" || returns > 1;
    if (code.empty() || (wanted && !dxbc::MotionProgram(code, &slots).empty())) {
      std::printf("FAIL 10. %s: not refused\n", name);
      ++failures;
    }
  }
  for (const char* folder : folders) {
    size_t programs = 0;
    size_t wrong_ones = 0;
    size_t most_buffers = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
      if (entry.path().extension() != ".cso" || entry.path().string().find(".vs_") == std::string::npos) continue;
      std::ifstream file(entry.path(), std::ios::binary);
      const std::vector<uint8_t> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      // Divinity: Original Sin 2's package holds the Xbox's programs too: its compiler's own chunk names them.
      constexpr std::string_view XBOX_HASH = "XHSH";
      if (!std::ranges::search(code, XBOX_HASH).empty()) continue;
      const auto reflection = dxbc::ReadReflection(code);
      const auto uses = [&](std::string_view name) {
        return reflection && std::ranges::any_of(reflection->variables, [&](const auto& variable) { return variable.used && variable.name == name; });
      };
      // As divinityoriginalsinenhanced/object_motion.hpp takes them.
      if (!uses("global_ViewProjection") || !(uses("WorldMatrix") || uses("BoneMatrices") || uses("global_Data"))) continue;
      ++programs;
      most_buffers = std::max(most_buffers, reflection->buffers.size());
      if (const std::string wrong = CheckMotionProgram(code); !wrong.empty() && ++wrong_ones <= 10) {
        std::printf("FAIL 10. %s: %s\n", entry.path().filename().string().c_str(), wrong.c_str());
      }
    }
    std::printf("10. %s: %zu programs, %zu wrong, at most %zu constant buffers\n", folder, programs, wrong_ones, most_buffers);
    failures += (programs == 0 || wrong_ones != 0 ? 1 : 0);
  }
  std::printf("10. %zu small shaders, 3 refused ones: %d failures\n", made, failures);
  return failures;
}

int main(int argc, char** argv) {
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
  CHECK(RunGuarded(shader, ReadTokens) == Outcome::TAKEN);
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
    const Outcome outcome = RunGuarded(code, ReadTokens);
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

  // 5.
  constexpr std::string_view PIXEL = R"(
Texture2D s_diffuse_map : register(t0);
Texture2D<float> s_shadow_map : register(t4);
Texture2DArray t_layers : register(t9);
TextureCube s_cube : register(t2);
Buffer<float4> t_rows : register(t7);
SamplerState s_diffuse_sampler : register(s0);
SamplerComparisonState s_shadow_sampler : register(s3);
cbuffer config_PS : register(b1) { float unused_first; float g_snow; float2 g_uv; float4 colours[3]; int4 unused_last; };
cbuffer other_VS_PS : register(b6) { float4x4 view; float3 camera; float time_in_sec; };
float4 main(float4 position : SV_Position, float3 uv : TEXCOORD0) : SV_Target {
  return s_diffuse_map.Sample(s_diffuse_sampler, uv.xy * g_uv) * g_snow * colours[1] + t_layers.Sample(s_diffuse_sampler, uv)
         + s_cube.Sample(s_diffuse_sampler, uv) + t_rows.Load(3) * time_in_sec
         + s_shadow_map.SampleCmpLevelZero(s_shadow_sampler, uv.xy, camera.y);
}
)";
  constexpr std::string_view COMPUTE = R"(
StructuredBuffer<float4> t_in : register(t1);
RWByteAddressBuffer u_out : register(u2);
RWTexture2D<uint4> u_texture : register(u0);
cbuffer run : register(b0) { uint first; uint count; };
[numthreads(8, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u_out.Store4(id.x * 16, asuint(t_in[id.x + first])); u_texture[id.xy] = first; }
)";
  size_t rows = 0;
  const std::vector<std::vector<uint8_t>> reflected = {Compile(PIXEL, "ps_4_0"), Compile(PIXEL, "ps_4_1"), Compile(PIXEL, "ps_5_0"),
                                                       Compile(COMPUTE, "cs_5_0"), shader};
  for (const auto& code : reflected) {
    CHECK(!code.empty());
    CHECK(CompareReflection(code, code, &rows) == 0);
  }
  const auto pixel = dxbc::ReadReflection(reflected[0]);
  CHECK(pixel);
  const auto* layers = pixel->FindBinding("t_layers", dxbc::Reflection::KIND_TEXTURE);
  CHECK(layers != nullptr && layers->slot == 9 && pixel->FindBinding("t_layers", dxbc::Reflection::KIND_CONSTANT_BUFFER) == nullptr);
  // The control: the first constant's offset, 16 too many, in the bytes alone.
  const auto offsets = dxbc::ReadChunks(reflected[0]);
  const auto definitions = std::ranges::find_if(offsets, [&](uint32_t offset) { return std::memcmp(reflected[0].data() + offset, "RDEF", 4) == 0; });
  CHECK(definitions != offsets.end());
  const size_t data_at = size_t{*definitions} + 8;
  const size_t first_variable = data_at + Get(reflected[0], data_at + Get(reflected[0], data_at + 4) + 8);
  std::vector<uint8_t> moved = reflected[0];
  Put(&moved, first_variable + 4, Get(moved, first_variable + 4) + 16);
  size_t control_rows = 0;
  CHECK(CompareReflection(moved, reflected[0], &control_rows) == 1);
  std::printf("5. %zu shaders, %zu rows as D3DReflect's, 0 different; the control, a constant's offset moved: 1 different\n", reflected.size(), rows);

  // 6.
  size_t cuts = 0;
  size_t wild_words = 0;
  for (const auto& code : reflected) {
    CHECK(RunGuarded(code, ReadDefinitions) == Outcome::TAKEN);
    for (size_t size = 0; size < code.size(); ++size) {
      std::vector<uint8_t> cut(code.begin(), code.begin() + static_cast<std::ptrdiff_t>(size));
      CHECK(RunGuarded(cut, ReadDefinitions) == Outcome::REFUSED);
      if (size >= 32) {
        Put(&cut, 24, static_cast<uint32_t>(size));
        CHECK(RunGuarded(cut, ReadDefinitions) == Outcome::REFUSED);
      }
      ++cuts;
    }
    for (const uint32_t offset : dxbc::ReadChunks(code)) {
      if (std::memcmp(code.data() + offset, "RDEF", 4) != 0) continue;
      const uint32_t size = Get(code, size_t{offset} + 4);
      for (size_t word = 4; word + 4 <= 8 + size_t{size}; word += 4) {
        for (const uint32_t wild : std::array<uint32_t, 8>{0xFFFFFFFFu, 0x7FFFFFFFu, 0x80000000u, size, size - 1, size - 4, 0x0AAAAAABu, 0x08000001u}) {
          std::vector<uint8_t> broken_code = code;
          Put(&broken_code, offset + word, wild);
          const Outcome outcome = RunGuarded(broken_code, ReadDefinitions);
          CHECK(outcome == Outcome::REFUSED || outcome == Outcome::TAKEN);
          ++wild_words;
        }
      }
    }
  }
  Microsoft::WRL::ComPtr<ID3DBlob> stripped;
  CHECK(SUCCEEDED(D3DStripShader(reflected[0].data(), reflected[0].size(), D3DCOMPILER_STRIP_REFLECTION_DATA, stripped.GetAddressOf())));
  const std::span<const uint8_t> stripped_code(static_cast<const uint8_t*>(stripped->GetBufferPointer()), stripped->GetBufferSize());
  CHECK(!dxbc::ReadReflection(stripped_code) && !dxbc::Read(stripped_code).tokens.empty());
  std::printf("6. %zu cuts, none gives definitions; %zu wild words; no read past the end; a stripped shader gives none\n", cuts, wild_words);

  // 7 to 9.
  failures += CheckNumbers();
  failures += CheckMotionPrograms(std::span(argv, static_cast<size_t>(argc)).subspan(1));
  CHECK(failures == 0);
  std::printf("PASS\n");
  return 0;
}
