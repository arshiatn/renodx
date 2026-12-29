// Which body is which, for the ray-traced scene's kept paths (R-2735: object_motion.hpp TakeBodyRecord and WriteBodies, body_answers.cs;
// the layout: dlaa_helper/rt_body_map.h BODY_ANSWERS_*). Included by tests.cpp; no NVIDIA room: the table alone is looked at, no picture.
//   T-BODIES (part "bodies") a hand-made row of frames: three meshes' things, standing or moving 2 cm a frame, drawn in another order in each
//          frame, some gone, some new, one drawn behind the request. Bars, written down before the first run: every draw's first record as counted
//          by hand, with its frame's label, told once and only to a draw of the same instances; every texel of the answers' as listed by hand
//          (a last record's thing by its number in this frame, 0xFFFFFFFF for one that is gone and past the last one, 0 in the soldiers' rows);
//          [changed after the first run, 12-29: that list forgot T-RIG's own rule, a thing first seen moving is known from its fourth frame in a
//          row; the six texels it called wrong were those and no other. Now 0xFFFFFFFF is asked for in its second and third];
//          the counts; nothing for a second ask in a frame; every compute slot the game's; and behind it the frame's end the same, to the bit, as
//          without the answers (its flags and the records it keeps).
//          CONTROLS (run.ps1), each must fail: bodies_a_number_on (a record's number + 1), bodies_told_twice (the last draw's number for the next one),
//          bodies_other_side (the early claims turn the sides), bodies_slots_left (the game's compute slots not put back).
//   T-BODIES, soldiers' blocks: the shader over hand-made blocks: a draw that could not be read took a block whose records hold an older frame's
//          answers: 0 there, as past the blocks looked up. CONTROLS: the block's count not looked at; the blocks looked up not looked at.
//   T-BODIES of the soldiers themselves: tests.cpp's T-NUMBERS arms "the rays told who is who", by place and by the plugin's numbers.
//          [changed after the first run, 12-29: the list asked for a moving soldier by place from his second frame on; soldier_past.hlsli's rule,
//          read before the words were looked at, knows him from the third. The arm by numbers asks for the second].
#pragma once

namespace bodies {

namespace map = twattila::dlaa_helper;
constexpr uint32_t NOBODY = UINT32_MAX;
constexpr uint32_t NUMBER = map::BODY_RIGID_ROOM - 1;  // motion_past.cs: a claim's number in its low bits

struct Answers {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// Every texel something the pass must write over.
static Answers MakeAnswers() {
  const std::vector<uint32_t> garbage(size_t{map::BODY_ANSWERS_WIDTH} * map::BODY_ANSWERS_HEIGHT, 0xCDCDCDCDu);
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = map::BODY_ANSWERS_WIDTH, .Height = map::BODY_ANSWERS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT,
                                         .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = garbage.data(), .SysMemPitch = map::BODY_ANSWERS_WIDTH * 4};
  Answers answers;
  Require(SUCCEEDED(device->CreateTexture2D(&DESC, &init, answers.texture.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(answers.texture.Get(), nullptr, answers.uav.GetAddressOf())), "the answers' texture");
  return answers;
}

static std::vector<uint32_t> Read(const Answers& answers) {
  const auto bytes = ReadTexture(answers.texture.Get(), 4);
  std::vector<uint32_t> words(bytes.size() / 4);
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

// Something of the game's in the compute slots the passes use, and in the last ones.
static ComputeSlots GameSlots() {
  ComputeSlots slots;
  const auto code = CompileText("RWBuffer<uint> written : register(u0); [numthreads(1, 1, 1)] void main() { written[0] = 1u; }", "a compute shader of the game's", "cs_5_0");
  Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, slots.shader.GetAddressOf())), "a compute shader");
  constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  for (const size_t slot : {0, 1, 5, 6, 14, 15, 16}) {
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&DESC, nullptr, texture.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, slots.views[slot].GetAddressOf())), "a view of the game's");
  }
  for (size_t slot = 0; slot < 6; ++slot) {
    const auto buffer = MakeBuffer(16, D3D11_BIND_UNORDERED_ACCESS);
    constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 4}};
    Require(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), &VIEW, slots.outputs[slot].GetAddressOf())), "an output of the game's");
  }
  for (size_t slot = 0; slot < 2; ++slot) slots.constants[slot] = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER);
  return slots;
}

struct Draw {
  UINT mesh = 0;  // MakeCommand's further vertices: a mesh of its own
  std::vector<int> things;
};
struct DrawnFrame {
  std::vector<Draw> draws;
  std::vector<Draw> late;  // behind the request
};

// Four metres apart, every third one on its way.
static Rows PlaceOf(int thing, size_t frame) {
  return At((thing * 4.0) - 60.0 + (thing % 3 == 1 ? 0.02 * static_cast<double>(frame) : 0.0), 0.0, 5.0, 0.1 * thing);
}

struct Seen {
  size_t wrong_records = 0;
  size_t wrong_words = 0;
  size_t wrong_counts = 0;
  size_t wrong_slots = 0;
  size_t known = 0;                      // last records whose thing must be named
  std::string first_wrong;               // the wrong ones, named
  std::vector<std::vector<uint32_t>> ends;  // a frame's end: its flags and the records it keeps
};

static Seen Play(Host* host, const std::vector<uint8_t>& answers_code, const std::vector<DrawnFrame>& frames, bool answered) {
  Start(host, RIGID_SM3);
  om::internal::state.shaders.body_answers_shader = answers_code;
  const auto& objects = om::internal::state.objects;
  std::vector<float> vertex(size_t{host->vertex_stride} / 4 * 16, 0.f);
  for (size_t at = 3; at < vertex.size(); at += 4) vertex[at] = 1.f;
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  const Answers answers = MakeAnswers();
  const ComputeSlots game_slots = GameSlots();
  Seen seen;
  std::vector<std::pair<UINT, int>> last;  // last frame's records: their mesh and thing
  std::map<int, int> in_a_row;             // the frames before this one that drew a thing without a gap
  for (size_t frame = 0; frame < frames.size(); ++frame) {
    BeginFrame(NearCamera(static_cast<int>(frame)), FRAME);
    std::vector<std::pair<UINT, int>> now;
    const auto draw = [&](const Draw& of) {
      std::vector<Rows> rows;
      for (const int thing : of.things) rows.push_back(PlaceOf(thing, frame));
      const auto count = static_cast<UINT>(rows.size());
      const auto instances = MakeBuffer(static_cast<UINT>(count * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(*host, 3, count, 0, of.mesh);
      bool draw_again = false;
      if (!om::internal::DrawObjectMotion(command, &draw_again)) {
        om::internal::RestoreBindings(context.Get());
        if (draw_again) om::internal::DrawObjectMotion(command, nullptr);
      }
      context->DrawInstanced(command.arguments.vertex_count, count, 0, 0);
      const auto first = static_cast<uint32_t>(now.size());
      for (const int thing : of.things) now.emplace_back(of.mesh, thing);
      if (of.things.size() == 2) {  // another draw's instances: not told, and gone
        auto other = command.arguments;
        ++other.instance_count;
        seen.wrong_records += (om::TakeBodyRecord(nullptr, 0, other).first == twattila::dlaa_bridge::RT_NO_BODY ? 0u : 1u);
        return;
      }
      const auto record = om::TakeBodyRecord(nullptr, 0, command.arguments);
      seen.wrong_records += (record.first == first && record.frame == om::internal::BodyFrame(frame_number) ? 0u : 1u);
      seen.wrong_records += (om::TakeBodyRecord(nullptr, 0, command.arguments).first == twattila::dlaa_bridge::RT_NO_BODY ? 0u : 1u);
    };
    for (const Draw& of : frames[frame].draws) draw(of);
    if (answered) {
      BindComputeSlots(game_slots);
      const auto told = om::WriteBodies(context.Get(), frame_number, answers.uav.Get());
      seen.wrong_slots += WrongComputeSlots(game_slots);
      const auto again = om::WriteBodies(context.Get(), frame_number, answers.uav.Get());
      BindComputeSlots({});
      const auto last_count = static_cast<uint32_t>(last.size());
      seen.wrong_counts += (told.frame == om::internal::BodyFrame(frame_number) && told.rigid_now == now.size() && told.rigid_last == (now.empty() ? 0u : last_count) && told.soldiers_now == 0
                                    && told.soldiers_last == 0 && again.frame == 0
                                ? 0u
                                : 1u);
      const auto words = Read(answers);
      for (size_t at = 0; at < words.size(); ++at) {
        if (at < map::BODY_SOLDIER_ROOM) {
          seen.wrong_words += (words[at] == 0 ? 0u : 1u);
          continue;
        }
        const size_t record = at - map::BODY_SOLDIER_ROOM;
        const auto found = (record < last.size() ? std::ranges::find(now, last[record]) : now.end());
        const bool known = found != now.end() && (found->second % 3 != 1 || in_a_row.at(found->second) >= 3);
        const uint32_t right = (known ? static_cast<uint32_t>(found - now.begin()) : NOBODY);
        const uint32_t told_word = (words[at] == NOBODY ? NOBODY : words[at] & NUMBER);
        if (told_word != right) {
          seen.first_wrong += std::format(" [frame {}, last record {} (thing {}): {} for {}]", frame, record, (record < last.size() ? last[record].second : -1),
                                          static_cast<int32_t>(told_word), static_cast<int32_t>(right));
        }
        seen.wrong_words += (told_word == right ? 0u : 1u);
        seen.known += (known ? 1u : 0u);
      }
    }
    for (const Draw& of : frames[frame].late) draw(of);
    EndFrame();
    std::map<int, int> rows_now;
    for (const auto& [mesh, thing] : now) rows_now[thing] = (in_a_row.contains(thing) ? in_a_row[thing] : 0) + 1;
    in_a_row = std::move(rows_now);
    const auto& past = objects.past;
    auto& end = seen.ends.emplace_back(ReadWords(past.flags.srv.Get(), past.flags.count));
    if (now.empty()) {
      last.clear();
      continue;
    }
    ComPtr<ID3D11Resource> kept;
    past.sides[past.index].kept.srv->GetResource(kept.GetAddressOf());
    const auto records = ReadBuffer(kept.Get(), static_cast<UINT>(now.size() * om::internal::PAST_RECORD_TEXELS * 16));
    const size_t flags = end.size();
    end.resize(flags + (records.size() / 4));
    std::memcpy(&end[flags], records.data(), records.size());
    last = std::move(now);
  }
  return seen;
}

// body_answers.cs over hand-made blocks, claims and answers.
static size_t WrongBlocks(std::vector<Change> changes) {
  const auto code = CompileFile("body_answers.cs_5_0", &changes);
  for (const Change& change : changes) Require(change.found != 0, "a control's text not found");
  ComPtr<ID3D11ComputeShader> shader;
  Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "the answers' shader");
  constexpr uint32_t BLOCK = 64;
  // 64 soldiers; a draw that could not be read (no records counted, last frame's words left); 5; one that no look-up has seen.
  constexpr std::array<uint32_t, 4> COUNTS = {BLOCK, 0, 5, 9};
  constexpr uint32_t LOOKED_UP = 3;
  constexpr uint32_t RIGID_LAST = 7;
  std::array<std::array<uint32_t, 4>, COUNTS.size()> blocks = {};
  for (size_t block = 0; block < blocks.size(); ++block) blocks[block] = {1, 2, (COUNTS[block] == 0 ? twattila::soldier_motion::NO_SLOT : 0u), COUNTS[block] | (256u << 8)};
  std::array<uint32_t, COUNTS.size() * BLOCK * 2> pasts = {};
  for (size_t record = 0; record < pasts.size() / 2; ++record) {
    pasts[record * 2] = static_cast<uint32_t>(1000 + record);
    pasts[(record * 2) + 1] = 7;
  }
  std::array<uint32_t, 16> claims = {};
  for (size_t record = 0; record < claims.size(); ++record) claims[record] = static_cast<uint32_t>(500 + record);
  const auto view = [](const void* data, UINT bytes, DXGI_FORMAT format, UINT elements) {
    const auto buffer = MakeBuffer(bytes, D3D11_BIND_SHADER_RESOURCE, data);
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.NumElements = elements}};
    ComPtr<ID3D11ShaderResourceView> made;
    Require(SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), &desc, made.GetAddressOf())), "a view");
    return made;
  };
  const auto block_view = view(blocks.data(), sizeof(blocks), DXGI_FORMAT_R32G32B32A32_UINT, static_cast<UINT>(blocks.size()));
  const auto past_view = view(pasts.data(), sizeof(pasts), DXGI_FORMAT_R32_UINT, static_cast<UINT>(pasts.size()));
  const auto claim_view = view(claims.data(), sizeof(claims), DXGI_FORMAT_R32_UINT, static_cast<UINT>(claims.size()));
  constexpr std::array<uint32_t, 4> CONSTANTS = {LOOKED_UP, RIGID_LAST};
  const auto constants = MakeBuffer(sizeof(CONSTANTS), D3D11_BIND_CONSTANT_BUFFER, CONSTANTS.data());
  const Answers answers = MakeAnswers();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(1, 1, constants.GetAddressOf());
  context->CSSetShaderResources(1, 1, block_view.GetAddressOf());
  context->CSSetShaderResources(5, 1, past_view.GetAddressOf());
  context->CSSetShaderResources(6, 1, claim_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, answers.uav.GetAddressOf(), nullptr);
  context->Dispatch(map::BODY_ANSWERS_WIDTH / 8, map::BODY_ANSWERS_HEIGHT / 8, 1);
  context->ClearState();
  om::internal::ForgetKeptSlots();
  const auto words = Read(answers);
  size_t wrong = 0;
  for (size_t at = 0; at < words.size(); ++at) {
    uint32_t right = 0;
    if (at >= map::BODY_SOLDIER_ROOM) {
      right = (at - map::BODY_SOLDIER_ROOM < RIGID_LAST ? static_cast<uint32_t>(500 + at - map::BODY_SOLDIER_ROOM) : NOBODY);
    } else if (at < BLOCK || (at >= 2 * BLOCK && at < (2 * BLOCK) + 5)) {
      right = static_cast<uint32_t>(1000 + at);
    }
    wrong += (words[at] == right ? 0u : 1u);
  }
  return wrong;
}

static void Test() {
  const std::vector<DrawnFrame> frames = {
      {.draws = {{0, {0, 1, 2, 3}}, {3, {10, 11, 12}}}},
      {.draws = {{0, {0, 1, 2, 3}}, {3, {10, 11, 12}}}},
      {.draws = {{3, {12, 10, 11}}, {0, {3, 1, 0, 20}}}},                             // 2 gone, 20 new
      {.draws = {{6, {30}}, {0, {1, 3, 0, 20}}, {3, {10, 12}}}, .late = {{9, {25}}}},  // a mesh that was not there, one behind the request
      {.draws = {{9, {25}}, {3, {12, 10, 11}}, {0, {20, 0, 1}}, {6, {30}}}},
      {.draws = {}},  // nothing that moves, then all of it new
      {.draws = {{0, {0, 1, 2, 3}}}},
      {.draws = {{0, {2, 3, 0, 1}}}},
  };
  // By hand: the things of each frame that the frame before drew too, without the movers in their second and third frame.
  constexpr size_t KNOWN = (7 - 2) + (6 - 2) + 6 + (7 - 1) + (4 - 1);
  const auto answers_code = CompileFile("body_answers.cs_5_0");
  Host host = MakeHost(RIGID_SM3, true, true);
  const Seen without = Play(&host, answers_code, frames, false);
  const Seen seen = Play(&host, answers_code, frames, true);
  const bool good = seen.wrong_records == 0 && seen.wrong_words == 0 && seen.wrong_counts == 0 && seen.wrong_slots == 0 && seen.known == KNOWN && seen.ends == without.ends;
  Check(control_header.empty() == good, (control_header.empty() ? "T-BODIES rigid things" : "CONTROL T-BODIES rigid things, " + control_header + " must fail"),
        std::format("{} wrong records of draws, {} wrong texels, {} wrong counts, {} compute slots changed, {} things found (of {}), the frames' ends {} as without{}", seen.wrong_records, seen.wrong_words,
                    seen.wrong_counts, seen.wrong_slots, seen.known, KNOWN, (seen.ends == without.ends ? "the same" : "NOT"), seen.first_wrong.substr(0, 900)));
  if (!control_header.empty()) return;
  const size_t wrong = WrongBlocks({});
  Check(wrong == 0, "T-BODIES soldiers' blocks", std::format("{} wrong texels", wrong));
  for (const auto& [from, to, name] : {std::array{"record % SOLDIER_BLOCK < SoldierBlockRecords(soldier_blocks[block])", "true", "a block's count not looked at"},
                                       std::array{"block < body_blocks && ", "", "the blocks looked up not looked at"}}) {
    const size_t control = WrongBlocks({{from, to}});
    Check(control != 0, std::string("CONTROL T-BODIES ") + name + " must fail", std::format("{} wrong texels", control));
  }
}

}  // namespace bodies
