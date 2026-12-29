// A "draws" frame of the pass dump (pass_dump.hpp), every game draw and dispatch made again in its order: included by
// replay.cpp right before its main, so its statics (device, context, Frame, BindHost, Make, Read) are in scope.
//   replay.exe --draws <frame>              the frame against the dump's own copies of what it drew; each difference named
//   replay.exe --draws-self-test <folder>   small frames of its own (two in a row, 21 draws each), replayed against the
//                                           pictures read right at the frame's end, with planted faults that must differ;
//                                           then what the dump does when a copy, a file, the disk or the memory fails
// One replay resource a native resource for the whole frame, its bytes set at each of its copies where the frame made it.
// A copy named "drawn" or "again" is compared with the replay's own bytes first. An own pass's event is not run: its
// copies stand in for it. A draw whose recorded statistics are all 0 did not reach the GPU in the game: left out.
namespace draws {

struct Live {
  ComPtr<ID3D11Resource> resource;
  bool filled = false;
};

struct Outcome {
  size_t drawn = 0;
  size_t not_drawn = 0;       // the game's own call never ran (statistics all 0)
  size_t refused = 0;         // could not be bound again
  size_t compared = 0;        // copies compared with the replay's bytes
  size_t different = 0;       //   of them with other bytes
  size_t counted = 0;         // draws with statistics
  size_t count_apart = 0;     //   of them with other vertex, primitive, pixel or compute counts
  std::map<int, std::array<uint64_t, 11>> counts;  // a counted event's statistics
  std::vector<std::string> notes;
  std::vector<std::string> apart;                  // every copy with other bytes: the first 40 notes are soon full of counts
  std::map<std::string, Live> live;  // by native id

  void Note(std::string text) {
    if (notes.size() < 40) {
      notes.push_back(std::move(text));
    }
  }
};

// Another test's part in a frame made again (test\tw_surface_targets, test\tw_frame_pictures): before each draw and dispatch, all
// of it bound, and after it; the frame's own resource of a copy by `live`. `left_out`: a copy of the recording that is neither
// compared nor laid over the frame, asked in the copies' order.
struct Around {
  std::function<void(const json& event, Outcome* outcome)> before;
  std::function<void(const json& event, Outcome* outcome)> after;
  std::function<bool(const Copy& copy)> left_out;
};

static Outcome Replay(Frame* frame, const Around& around = {}) {
  Outcome outcome;
  const auto& manifest = frame->manifest;
  std::map<int, std::vector<uint64_t>> statistics;
  for (const auto& row : manifest["stats"]) {
    auto& counts = statistics[row[0].get<int>()];
    for (size_t index = 1; index < row.size(); ++index) counts.push_back(row[index].is_null() ? UINT64_MAX : row[index].get<uint64_t>());
  }
  // One copy taken where the frame made it.
  const auto apply = [&](size_t index, const std::string& at) {
    Copy& copy = frame->copies[index];
    if (copy.kind == "shader" || copy.kind == "bytes" || copy.multisampled || copy.subresources.empty()) return;
    if (around.left_out && around.left_out(copy)) return;
    for (auto& subresource : copy.subresources) {
      if (subresource.data.empty() && !ReadBlob(frame->folder, &subresource)) {
        outcome.Note(std::format("{}: a copy of {} is not readable", at, copy.id));
        return;
      }
    }
    Live& live = outcome.live[copy.id];
    if (!live.resource) {
      live.resource = Make(copy, true);
    }
    if (live.resource) {
      if (live.filled && (copy.reason == "drawn" || copy.reason == "again") && (copy.kind == "buffer" || copy.kind == "texture2d")) {
        const auto own = Read(live.resource.Get(), copy);
        size_t bytes = 0;
        for (size_t sub = 0; sub < own.size(); ++sub) {
          for (size_t byte = 0; byte < own[sub].size(); ++byte) bytes += own[sub][byte] != copy.subresources[sub].data[byte];
        }
        ++outcome.compared;
        if (bytes != 0) {
          ++outcome.different;
          outcome.apart.push_back(std::format("{}: {} ({}, {}) differs in {} bytes", at, copy.id, copy.kind, copy.reason, bytes));
          outcome.Note(outcome.apart.back());
        }
      }
      if (copy.desc["BindFlags"].get<UINT>() & D3D11_BIND_DEPTH_STENCIL) {
        // D3D11 fills a depth-stencil only by a copy of the whole resource (Make).
        const auto filled = Make(copy);
        if (filled == nullptr) {
          ++outcome.refused;
          outcome.Note(std::format("{}: the depth {} could not be filled", at, copy.id));
          return;
        }
        context->CopyResource(live.resource.Get(), filled.Get());
      } else {
        Upload(live.resource.Get(), copy);
      }
      live.filled = true;
    }
    for (auto& subresource : copy.subresources) std::vector<uint8_t>().swap(subresource.data);
  };
  const auto of_frame = [&](const Copy& copy) -> ID3D11Resource* {
    const auto found = outcome.live.find(copy.id);
    return (found == outcome.live.end()) ? nullptr : found->second.resource.Get();
  };
  constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  ComPtr<ID3D11Query> query;
  device->CreateQuery(&STATISTICS, query.GetAddressOf());
  size_t taken = 0;
  for (const auto& event : manifest["events"]) {
    const int index = event["index"];
    const std::string name = event["name"];
    const std::string at = std::format("event {} {}", index, name);
    const size_t copies = event["copies"];
    for (; taken < copies; ++taken) apply(taken, at);
    if (name != "draw" && name != "dispatch") continue;
    const auto found = statistics.find(index);
    const bool known = found != statistics.end() && found->second.size() == 11 && found->second[0] != UINT64_MAX;
    if (known && std::ranges::all_of(found->second, [](uint64_t count) { return count == 0; })) {
      ++outcome.not_drawn;
      continue;
    }
    HostResources unused;
    if (const auto why = BindHost(*frame, event, &unused, of_frame); !why.empty()) {
      ++outcome.refused;
      outcome.Note(std::format("{}: {}", at, why));
      continue;
    }
    const json& draw = event["host"]["draw"];
    const std::string kind = draw["kind"];
    ID3D11Buffer* arguments = nullptr;
    if (event["before"].contains("arguments")) {
      arguments = static_cast<ID3D11Buffer*>(of_frame(frame->copies[event["before"]["arguments"].get<size_t>()]));
    }
    if (around.before) {
      around.before(event, &outcome);
    }
    context->Begin(query.Get());
    if (kind == "draw") {
      context->DrawInstanced(draw["vertex_count"], draw["instance_count"], draw["first_vertex"], draw["first_instance"]);
    } else if (kind == "indexed") {
      context->DrawIndexedInstanced(draw["index_count"], draw["instance_count"], draw["first_index"], draw["vertex_offset"], draw["first_instance"]);
    } else if (kind == "dispatch") {
      context->Dispatch(draw["x"], draw["y"], draw["z"]);
    } else {
      for (UINT call = 0; call < draw["count"].get<UINT>(); ++call) {
        const UINT offset = draw["offset"].get<UINT>() + (call * draw["stride"].get<UINT>());
        switch (static_cast<reshade::api::indirect_command>(draw["type"].get<int>())) {
          case reshade::api::indirect_command::draw:
            context->DrawInstancedIndirect(arguments, offset);
            break;
          case reshade::api::indirect_command::draw_indexed:
            context->DrawIndexedInstancedIndirect(arguments, offset);
            break;
          case reshade::api::indirect_command::dispatch:
            context->DispatchIndirect(arguments, offset);
            break;
          default:
            outcome.Note(at + ": an indirect call D3D11 does not have");
            break;
        }
      }
    }
    context->End(query.Get());
    if (around.after) {
      around.after(event, &outcome);
    }
    ++outcome.drawn;
    if (!known) continue;
    std::array<uint64_t, 11> counts = {};
    while (context->GetData(query.Get(), counts.data(), sizeof(counts), 0) == S_FALSE) std::this_thread::yield();
    ++outcome.counted;
    outcome.counts[index] = counts;
    // What the inputs alone decide: vertices and primitives in, vertex, pixel and compute shader runs.
    for (const size_t count : {size_t{0}, size_t{1}, size_t{2}, size_t{7}, size_t{10}}) {
      if (counts[count] == found->second[count]) continue;
      ++outcome.count_apart;
      outcome.Note(std::format("{}: statistic {} is {}, {} in the game", at, count, counts[count], found->second[count]));
      break;
    }
  }
  for (; taken < frame->copies.size(); ++taken) apply(taken, "the frame's end");
  context->ClearState();
  return outcome;
}

static bool Judge(Frame& frame) {
  if (!frame.manifest.value("draws", false)) {
    std::printf("not a \"draws\" frame\n");
    return false;
  }
  const Outcome outcome = Replay(&frame);
  for (const auto& note : outcome.notes) std::printf("  %s\n", note.c_str());
  std::printf("%zu draws made again, %zu the game left out, %zu not bound; %zu copies compared, %zu different; %zu draws counted, %zu with other counts\n",
              outcome.drawn, outcome.not_drawn, outcome.refused, outcome.compared, outcome.different, outcome.counted, outcome.count_apart);
  return outcome.drawn != 0 && outcome.refused == 0 && outcome.compared != 0 && outcome.different == 0 && outcome.count_apart == 0;
}

// The self test's frame: 21 draws and dispatches into two pictures and a depth, with what a game does between them (new
// constants, a texture written in between, a clear, a picture read after it was drawn) and an own pass on the native
// context; about half the draws have one state that is not D3D11's default (SelfTest's `states`: each put back to its
// default must change the pictures). Reports each write as ReShade's events would, except the one `silent` leaves out.
struct Scene {
  static constexpr UINT SIZE = 256;
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11PixelShader> pixel_two;
  ComPtr<ID3D11ComputeShader> compute;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11VertexShader> vertex_pulled;  // no inputs: the corners from a buffer, as the game's smoke
  ComPtr<ID3D11InputLayout> no_layout;
  ComPtr<ID3D11ShaderResourceView> corners_view;
  ComPtr<ID3D11Buffer> shifts;
  ComPtr<ID3D11Buffer> wide_constants;
  ComPtr<ID3D11DepthStencilState> stencil_write;
  ComPtr<ID3D11DepthStencilState> stencil_test;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11RasterizerState> cull_front;
  ComPtr<ID3D11RasterizerState> scissored;
  ComPtr<ID3D11BlendState> blend_by_factor;
  ComPtr<ID3D11Buffer> corners;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11Texture2D> pattern;
  ComPtr<ID3D11ShaderResourceView> pattern_view;
  std::array<ComPtr<ID3D11Texture2D>, 2> pictures;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> picture_views;
  ComPtr<ID3D11UnorderedAccessView> picture_uav;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11BlendState> blend;
};

static Scene MakeScene() {
  Scene s;
  const auto vs = Compile("cbuffer C : register(b0) { float4 place; float4 colour; };"
                          "struct Out { float4 position : SV_Position; float2 uv : UV; };"
                          "Out main(float2 corner : POSITION, float2 shift : SHIFT) { Out o; o.uv = corner * 0.5f + 0.5f;"
                          " o.position = float4(corner * place.z + place.xy + shift, place.w, 1.f); return o; }", "vs_5_0");
  const auto vs_pulled = Compile("cbuffer C : register(b0) { float4 place; float4 colour; }; Buffer<float2> corners : register(t102);"
                                 "struct Out { float4 position : SV_Position; float2 uv : UV; };"
                                 "Out main(uint vertex : SV_VertexID) { Out o; const float2 corner = corners[vertex]; o.uv = corner * 0.5f + 0.5f;"
                                 " o.position = float4(corner * place.z + place.xy, place.w, 1.f); return o; }", "vs_5_0");
  const auto ps = Compile("cbuffer C : register(b0) { float4 place; float4 colour; }; Texture2D pattern : register(t0); Texture2D drawn : register(t1);"
                          "SamplerState s : register(s0);"
                          "struct In { float4 position : SV_Position; float2 uv : UV; };"
                          "float4 main(In i) : SV_Target { float4 v = pattern.Sample(s, i.uv) * colour + 0.25f * drawn.Sample(s, i.uv.yx);"
                          " if (v.x + v.y < 0.1f) discard; return v; }", "ps_5_0");
  const auto ps_two = Compile("cbuffer C : register(b0) { float4 place; float4 colour; }; Texture2D pattern : register(t0); SamplerState s : register(s0);"
                              "struct In { float4 position : SV_Position; float2 uv : UV; };"
                              "void main(In i, out float4 a : SV_Target0, out float4 b : SV_Target1) { a = pattern.Sample(s, i.uv) * colour; b = a.wzyx + 0.125f; }",
                              "ps_5_0");
  const auto cs = Compile("cbuffer C : register(b0) { float4 place; float4 colour; }; Texture2D pattern : register(t0); RWTexture2D<float4> picture : register(u0);"
                          "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {"
                          " picture[id.xy + uint2(16, 16)] = pattern[id.xy % 64] + colour; }", "cs_5_0");
  device->CreateVertexShader(vs.data(), vs.size(), nullptr, s.vertex.GetAddressOf());
  device->CreateVertexShader(vs_pulled.data(), vs_pulled.size(), nullptr, s.vertex_pulled.GetAddressOf());
  device->CreatePixelShader(ps.data(), ps.size(), nullptr, s.pixel.GetAddressOf());
  device->CreatePixelShader(ps_two.data(), ps_two.size(), nullptr, s.pixel_two.GetAddressOf());
  device->CreateComputeShader(cs.data(), cs.size(), nullptr, s.compute.GetAddressOf());
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> ELEMENTS = {{
      {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32_FLOAT, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA},
      {.SemanticName = "SHIFT", .Format = DXGI_FORMAT_R32G32_FLOAT, .InputSlot = 1, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
  }};
  device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), vs.data(), vs.size(), s.layout.GetAddressOf());
  device->CreateInputLayout(ELEMENTS.data(), 0, vs_pulled.data(), vs_pulled.size(), s.no_layout.GetAddressOf());
  CHECK(s.no_layout);
  {
    auto& dump_state = dump::internal::state;
    const std::unique_lock lock(dump_state.mutex);
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.vertex.Get())] = vs;
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.vertex_pulled.Get())] = vs_pulled;
    dump_state.layouts[reinterpret_cast<uintptr_t>(s.no_layout.Get())] = "[]";
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.pixel.Get())] = ps;
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.pixel_two.Get())] = ps_two;
    dump_state.shaders[reinterpret_cast<uintptr_t>(s.compute.Get())] = cs;
    dump_state.layouts[reinterpret_cast<uintptr_t>(s.layout.Get())] =
        std::format(R"([{{"semantic":"POSITION","index":0,"format":{0},"slot":0,"offset":0,"stride":8,"step_rate":0}},)"
                    R"({{"semantic":"SHIFT","index":0,"format":{0},"slot":1,"offset":0,"stride":8,"step_rate":1}}])",
                    static_cast<int>(DXGI_FORMAT_R32G32_FLOAT));
  }
  const auto buffer = [](const void* data, UINT bytes, UINT bind, D3D11_USAGE usage, UINT misc, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC) ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u, .MiscFlags = misc};
    const D3D11_SUBRESOURCE_DATA initial = {data, 0, 0};
    device->CreateBuffer(&desc, &initial, made->GetAddressOf());
  };
  // The second four: a smaller quad off the middle. The second six: its first triangle twice.
  constexpr std::array<float, 16> CORNERS = {-1.f, -1.f, -1.f, 1.f, 1.f, -1.f, 1.f, 1.f, -0.5f, -0.8f, -0.4f, 0.6f, 0.7f, -0.6f, 0.9f, 0.5f};
  constexpr std::array<uint16_t, 12> INDICES = {0, 1, 2, 2, 1, 3, 0, 1, 2, 0, 1, 2};
  constexpr std::array<float, 8> SHIFTS = {0.f, 0.f, 0.3f, 0.1f, -0.2f, 0.25f, 0.f, 0.f};
  std::array<float, 128> wide = {};  // two ranges of 16 constants: draw 18 reads the second
  for (size_t at = 0; at < wide.size(); ++at) wide[at] = (at < 64 ? 0.1f : 0.4f);
  constexpr std::array<uint32_t, 5> ARGUMENTS = {6, 1, 0, 0, 0};
  constexpr std::array<float, 8> NO_CONSTANTS = {};
  buffer(CORNERS.data(), sizeof(CORNERS), D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE, 0, &s.corners);
  const D3D11_SHADER_RESOURCE_VIEW_DESC corners_desc = {.Format = DXGI_FORMAT_R32G32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                        .Buffer = {.FirstElement = 0, .NumElements = static_cast<UINT>(CORNERS.size() / 2)}};
  device->CreateShaderResourceView(s.corners.Get(), &corners_desc, s.corners_view.GetAddressOf());
  buffer(INDICES.data(), sizeof(INDICES), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_DEFAULT, 0, &s.indices);
  buffer(NO_CONSTANTS.data(), sizeof(NO_CONSTANTS), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, 0, &s.constants);
  buffer(SHIFTS.data(), sizeof(SHIFTS), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE, 0, &s.shifts);
  buffer(wide.data(), sizeof(wide), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DEFAULT, 0, &s.wide_constants);
  buffer(ARGUMENTS.data(), sizeof(ARGUMENTS), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT,
         D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, &s.arguments);
  D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                               .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  device->CreateTexture2D(&desc, nullptr, s.pattern.GetAddressOf());
  device->CreateShaderResourceView(s.pattern.Get(), nullptr, s.pattern_view.GetAddressOf());
  for (size_t index = 0; index < 2; ++index) {
    desc = {.Width = Scene::SIZE, .Height = Scene::SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS};
    device->CreateTexture2D(&desc, nullptr, s.pictures[index].GetAddressOf());
    device->CreateRenderTargetView(s.pictures[index].Get(), nullptr, s.targets[index].GetAddressOf());
    device->CreateShaderResourceView(s.pictures[index].Get(), nullptr, s.picture_views[index].GetAddressOf());
  }
  device->CreateUnorderedAccessView(s.pictures[1].Get(), nullptr, s.picture_uav.GetAddressOf());
  desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
  desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  device->CreateTexture2D(&desc, nullptr, s.depth.GetAddressOf());
  device->CreateDepthStencilView(s.depth.Get(), nullptr, s.depth_view.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, s.sampler.GetAddressOf());
  D3D11_BLEND_DESC blend_desc = {};
  blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                                .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  device->CreateBlendState(&blend_desc, s.blend.GetAddressOf());
  blend_desc.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
  blend_desc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_BLEND_FACTOR;
  device->CreateBlendState(&blend_desc, s.blend_by_factor.GetAddressOf());
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL,
                                         .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
  depth_desc.FrontFace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_REPLACE,
                          .StencilFunc = D3D11_COMPARISON_ALWAYS};
  depth_desc.BackFace = depth_desc.FrontFace;
  device->CreateDepthStencilState(&depth_desc, s.stencil_write.GetAddressOf());
  depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
  depth_desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
  depth_desc.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
  depth_desc.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
  depth_desc.BackFace = depth_desc.FrontFace;
  device->CreateDepthStencilState(&depth_desc, s.stencil_test.GetAddressOf());
  depth_desc.DepthEnable = FALSE;
  depth_desc.StencilEnable = FALSE;
  device->CreateDepthStencilState(&depth_desc, s.no_depth.GetAddressOf());
  D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_FRONT, .DepthClipEnable = TRUE};
  device->CreateRasterizerState(&raster_desc, s.cull_front.GetAddressOf());
  raster_desc.CullMode = D3D11_CULL_NONE;
  raster_desc.ScissorEnable = TRUE;
  device->CreateRasterizerState(&raster_desc, s.scissored.GetAddressOf());
  return s;
}

// `silent`: the pattern's rewrite before draw 14 raises no event (the fault a later "again" copy must show).
static void DrawScene(const Scene& s, int frame, bool silent) {
  namespace dumped = dump::internal;
  const auto written = [](ID3D11Resource* resource) { dumped::NoteWritten({reinterpret_cast<uintptr_t>(resource)}); };
  const auto pattern = [&](int seed, bool told) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(s.pattern.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    for (uint32_t row = 0; row < 64; ++row) {
      auto* texels = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch));
      for (uint32_t column = 0; column < 64; ++column) texels[column] = (row * 0x01030507u + column * 0x02060A0Eu) * static_cast<uint32_t>(seed + 3);
    }
    context->Unmap(s.pattern.Get(), 0);
    if (told) {
      written(s.pattern.Get());
    }
  };
  const auto event = [&](const char* name, std::string arguments, ID3D11Resource* buffer = nullptr) {
    if (!dumped::tracking.load()) return;
    {
      const std::unique_lock lock(dumped::state.mutex);
      dumped::state.draw = std::move(arguments);
    }
    dumped::DrawEvent(context.Get(), name, buffer);
  };
  pattern(frame, true);
  constexpr std::array<float, 4> CLEAR = {0.1f, 0.2f, 0.3f, 0.f};
  for (size_t index = 0; index < 2; ++index) {
    context->ClearRenderTargetView(s.targets[index].Get(), CLEAR.data());
    written(s.pictures[index].Get());
  }
  context->ClearDepthStencilView(s.depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  written(s.depth.Get());
  const D3D11_VIEWPORT viewport = {.Width = Scene::SIZE, .Height = Scene::SIZE, .MaxDepth = 1.f};
  constexpr UINT STRIDE = 8;
  constexpr UINT OFFSET = 0;
  for (int draw = 0; draw < 21; ++draw) {
    if (draw == 7) {
      pattern(frame + 40, true);
    }
    if (draw == 9) {
      context->ClearDepthStencilView(s.depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      written(s.depth.Get());
    }
    if (draw == 14) {
      pattern(frame + 80, !silent);
    }
    // Constants without an event, as the add-on's own writes.
    const std::array<float, 8> constants = {-0.7f + (0.07f * draw), 0.6f - (0.05f * draw), 0.3f + (0.01f * frame), 0.9f - (0.04f * draw),
                                            0.2f + (0.04f * draw), 0.9f - (0.03f * draw), 0.5f, 0.5f};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(s.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    std::memcpy(mapped.pData, constants.data(), sizeof(constants));
    context->Unmap(s.constants.Get(), 0);
    context->ClearState();
    context->VSSetConstantBuffers(0, 1, s.constants.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, s.constants.GetAddressOf());
    context->CSSetConstantBuffers(0, 1, s.constants.GetAddressOf());
    if (draw == 11) {
      context->CSSetShader(s.compute.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 1, s.pattern_view.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, s.picture_uav.GetAddressOf(), nullptr);
      event("dispatch", R"({"kind":"dispatch","x":12,"y":9,"z":1})");
      context->Dispatch(12, 9, 1);
      continue;
    }
    const size_t into = (draw % 5 == 3) ? 1u : 0u;
    context->OMSetRenderTargets(1, s.targets[into].GetAddressOf(), s.depth_view.Get());
    context->OMSetBlendState((draw % 3 == 0) ? s.blend.Get() : nullptr, nullptr, UINT_MAX);
    context->RSSetViewports(1, &viewport);
    context->IASetInputLayout(s.layout.Get());
    context->IASetVertexBuffers(0, 1, s.corners.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetVertexBuffers(1, 1, s.shifts.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(s.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader(s.vertex.Get(), nullptr, 0);
    context->PSSetShader(s.pixel.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, s.pattern_view.GetAddressOf());
    context->PSSetShaderResources(1, 1, s.picture_views[1 - into].GetAddressOf());
    context->PSSetSamplers(0, 1, s.sampler.GetAddressOf());
    // One state each that is not the default.
    switch (draw) {
      case 1:
        context->RSSetState(s.cull_front.Get());
        break;
      case 2:
        context->OMSetDepthStencilState(s.stencil_write.Get(), 3);
        break;
      case 3: {
        constexpr std::array<float, 4> FACTOR = {0.5f, 0.25f, 0.5f, 0.75f};
        context->OMSetBlendState(s.blend_by_factor.Get(), FACTOR.data(), UINT_MAX);
        break;
      }
      case 4:
        context->OMSetDepthStencilState(s.stencil_test.Get(), 3);
        break;
      case 8: {
        constexpr D3D11_RECT PART = {.left = 90, .top = 40, .right = 130, .bottom = 90};
        context->RSSetState(s.scissored.Get());
        context->RSSetScissorRects(1, &PART);
        break;
      }
      case 16: {
        constexpr UINT SECOND = 4 * STRIDE;
        context->IASetVertexBuffers(0, 1, s.corners.GetAddressOf(), &STRIDE, &SECOND);
        context->IASetIndexBuffer(s.indices.Get(), DXGI_FORMAT_R16_UINT, 12);
        break;
      }
      case 17:
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFEu);
        break;
      case 18: {
        constexpr UINT FIRST = 16;
        constexpr UINT COUNT = 16;
        ComPtr<ID3D11DeviceContext1> context1;
        context.As(&context1);
        context1->VSSetConstantBuffers1(0, 1, s.wide_constants.GetAddressOf(), &FIRST, &COUNT);
        context1->PSSetConstantBuffers1(0, 1, s.wide_constants.GetAddressOf(), &FIRST, &COUNT);
        context->OMSetDepthStencilState(s.no_depth.Get(), 0);
        break;
      }
      case 19: {
        ID3D11ShaderResourceView* const none = nullptr;
        context->PSSetShaderResources(1, 1, &none);
        const std::array<ID3D11RenderTargetView*, 2> both = {s.targets[0].Get(), s.targets[1].Get()};
        context->OMSetRenderTargets(static_cast<UINT>(both.size()), both.data(), s.depth_view.Get());
        context->PSSetShader(s.pixel_two.Get(), nullptr, 0);
        break;
      }
      case 20: {
        const std::array<ID3D11Buffer*, 2> no_buffers = {};
        const std::array<UINT, 2> zeros = {};
        context->IASetVertexBuffers(0, static_cast<UINT>(no_buffers.size()), no_buffers.data(), zeros.data(), zeros.data());
        context->IASetInputLayout(s.no_layout.Get());
        context->VSSetShader(s.vertex_pulled.Get(), nullptr, 0);
        context->VSSetShaderResources(102, 1, s.corners_view.GetAddressOf());
        break;
      }
      default:
        break;
    }
    if (draw % 4 == 1) {
      const UINT first = (draw == 13) ? 4 : 0;
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      event("draw", std::format(R"({{"kind":"draw","vertex_count":4,"instance_count":1,"first_vertex":{},"first_instance":0}})", first));
      context->DrawInstanced(4, 1, first, 0);
    } else if (draw == 6) {
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      event("draw", std::format(R"({{"kind":"indirect","type":{},"offset":0,"count":1,"stride":20}})", static_cast<int>(reshade::api::indirect_command::draw_indexed)),
            s.arguments.Get());
      context->DrawIndexedInstancedIndirect(s.arguments.Get(), 0);
    } else {
      const UINT instances = (draw == 7) ? 2 : 1;
      const UINT first_instance = (draw == 7) ? 1 : 0;
      const UINT first_index = (draw == 10) ? 6 : 0;
      const INT vertex_offset = (draw == 10) ? 4 : 0;
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      event("draw", std::format(R"({{"kind":"indexed","index_count":6,"instance_count":{},"first_index":{},"vertex_offset":{},"first_instance":{}}})", instances,
                                first_index, vertex_offset, first_instance));
      if (draw != 15) {  // 15: the add-on skips the game's draw
        context->DrawIndexedInstanced(6, instances, first_index, vertex_offset, first_instance);
      }
    }
    if (draw == 12) {
      // An own pass on the native context: no event tells of its write but its site.
      const dump::Pass pass(context.Get(), "self.own");
      dump::Resource(context.Get(), "self.picture", s.pictures[0].Get());
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = 40, .bottom = 40, .back = 1};
      context->CopySubresourceRegion(s.pictures[0].Get(), 0, 90, 70, 0, s.pictures[1].Get(), 0, &box);
    }
  }
  context->ClearState();
}

// What a "draws" dump does when something fails (each its own worker): a copy that can not be made, a file that can not be
// written, the disk at its floor, copies faster than the disk.
static void* real_create_texture = nullptr;
static HRESULT STDMETHODCALLTYPE FailingCreateTexture(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data,
                                                      ID3D11Texture2D** made) {
  if (desc->Usage == D3D11_USAGE_STAGING && desc->Width == 64) return E_OUTOFMEMORY;
  return reinterpret_cast<decltype(&FailingCreateTexture)>(real_create_texture)(self, desc, data, made);
}

static void FailureTests(const fs::path& folder, const Scene& scene) {
  namespace dumped = dump::internal;
  const auto real_free_bytes = dumped::free_disk_bytes;
  // `frames` frames after arming `text`: how many of them were recorded.
  const auto run = [&](const char* text, int frames) {
    dumped::Start(folder);
    {
      const std::unique_lock lock(dumped::state.mutex);
      dumped::state.free_staging.clear();
      dumped::state.free_staging_bytes = 0;
      dumped::state.most_queued_bytes = 0;
      dumped::Arm(text);
    }
    size_t recorded = 0;
    for (int frame = 0; frame < frames; ++frame) {
      dumped::Present(context.Get());
      recorded += dumped::tracking.load() ? 1 : 0;
      DrawScene(scene, 0, false);
    }
    for (int present = 0; present < 3; ++present) dumped::Present(context.Get());
    CHECK(dumped::Stop(60000));
    CHECK(dumped::state.armed == 0 && dumped::state.queued_bytes == 0 && dumped::state.in_flight_bytes == 0);
    return recorded;
  };
  // A label's frame folders, those with done.txt.
  const auto done = [&](const char* label) {
    std::error_code ignored;
    std::pair<size_t, size_t> count;
    for (const auto& entry : fs::directory_iterator(folder / label, ignored)) {
      ++count.first;
      count.second += fs::exists(entry.path() / "done.txt") ? 1 : 0;
    }
    return count;
  };
  // The pattern's staging fails (slot 5 of the device's table), as at the memory's limit: one try, nothing left of it.
  void** const table = *reinterpret_cast<void***>(device.Get());
  DWORD old = 0;
  CHECK(VirtualProtect(table + 5, sizeof(void*), PAGE_READWRITE, &old) != 0);
  real_create_texture = std::exchange(table[5], reinterpret_cast<void*>(&FailingCreateTexture));
  const size_t tries = run("2 void draws", 6);
  table[5] = real_create_texture;
  VirtualProtect(table + 5, sizeof(void*), old, &old);
  CHECK(tries == 1 && done("void").first == 0);
  // The first frame's file of the corners held open by another: no done.txt there, and the second frame's own file whole.
  {
    const Copy like = {.kind = "buffer", .desc = {{"ByteWidth", 64}}, .subresources = {{.row_bytes = 64, .rows = 1}}};
    const auto read = Read(scene.corners.Get(), like)[0];
    CHECK(read.size() == 64);
    const std::string blob = std::format("{:016x}_{}.bin", dumped::Hash(read), read.size());
    const uint64_t first = dumped::state.presents + 1;
    const fs::path held_path = folder / "cut" / std::format("frame_{}", first) / "blobs" / blob;
    fs::create_directories(held_path.parent_path());
    std::ofstream(held_path, std::ios::binary) << "cut";
    const HANDLE held = CreateFileW(held_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    run("2 cut draws", 2);
    CloseHandle(held);
    const fs::path second = folder / "cut" / std::format("frame_{}", first + 1);
    CHECK(!fs::exists(folder / "cut" / std::format("frame_{}", first) / "done.txt"));
    CHECK(fs::exists(second / "done.txt") && fs::exists(second / "blobs" / blob) && fs::file_size(second / "blobs" / blob) == read.size());
  }
  // Room to start, none to write: void, and nothing left on the disk.
  dumped::free_disk_bytes = [](const fs::path&) { return dumped::FREE_DISK_BYTES + (uint64_t{1} << 20); };
  run("1 floor draws", 1);
  CHECK(done("floor").first == 0);
  // A disk slower than the copies: what waits for it stays under the limit and one copy; without the limit it does not.
  dumped::free_disk_bytes = [](const fs::path&) {
    Sleep(1500);
    return UINT64_MAX;
  };
  constexpr size_t LIMIT = size_t{256} << 10;
  constexpr size_t LARGEST = size_t{Scene::SIZE} * Scene::SIZE * 8;
  dumped::state.backlog_limit = LIMIT;
  run("1 memory draws", 1);
  const size_t limited = dumped::state.most_queued_bytes;
  dumped::state.backlog_limit = SIZE_MAX;
  run("1 nolimit draws", 1);
  const size_t unlimited = dumped::state.most_queued_bytes;
  dumped::state.backlog_limit = dumped::BACKLOG_BYTES;
  dumped::free_disk_bytes = real_free_bytes;
  std::printf("copies waiting for a slow disk: %zu bytes at most with the limit, CONTROL %zu without\n", limited, unlimited);
  CHECK(limited <= LIMIT + LARGEST && unlimited > LIMIT + LARGEST);
  CHECK(done("memory") == std::pair(size_t{1}, size_t{1}));
}

static bool SelfTest(const fs::path& folder) {
  namespace dumped = dump::internal;
  fs::create_directories(folder);
  std::error_code ignored;
  for (const char* label : {"pair", "silent", "plain", "at", "void", "cut", "floor", "memory", "nolimit"}) fs::remove_all(folder / label, ignored);
  dumped::Start(folder);
  const Scene scene = MakeScene();
  std::vector<std::array<std::vector<uint8_t>, 3>> truths;
  // What a frame drew, read by the test itself (both pictures, the depth).
  const auto read_truth = [&] {
    auto& truth = truths.emplace_back();
    const std::array<ID3D11Texture2D*, 3> drawn = {scene.pictures[0].Get(), scene.pictures[1].Get(), scene.depth.Get()};
    for (size_t index = 0; index < drawn.size(); ++index) {
      const UINT row_bytes = Scene::SIZE * ((index == 2) ? 4 : 8);
      const Copy like = {.desc = {{"Format", static_cast<int>((index == 2) ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_R16G16B16A16_FLOAT)}},
                         .subresources = {{.row_bytes = row_bytes, .rows = Scene::SIZE}}};
      truth[index] = Read(drawn[index], like)[0];
    }
  };
  const auto arm = [](const char* text) {
    const std::unique_lock lock(dumped::state.mutex);
    dumped::Arm(text);
  };
  dumped::Present(context.Get());
  arm("2 pair draws");
  dumped::Present(context.Get());
  for (int frame = 0; frame < 2; ++frame) {
    DrawScene(scene, frame, false);
    read_truth();
    dumped::Present(context.Get());
  }
  arm("1 silent draws");
  dumped::Present(context.Get());
  DrawScene(scene, 2, true);
  read_truth();
  dumped::Present(context.Get());
  // Without the word: the own pass's event alone, as before.
  arm("1 plain");
  dumped::Present(context.Get());
  CHECK(!dumped::tracking.load());
  DrawScene(scene, 3, false);
  for (int present = 0; present < 3; ++present) dumped::Present(context.Get());
  // "@<frame>": the dump waits for the ray tracing's frame of that number.
  arm("2 at draws @107");
  for (uint64_t frame = 103; frame < 112; ++frame) {
    dumped::Present(context.Get());
    dump::TraceFrame(frame);
    CHECK(dumped::tracking.load() == (frame == 107 || frame == 108));
    DrawScene(scene, 4, false);
  }
  for (int present = 0; present < 3; ++present) dumped::Present(context.Get());
  CHECK(dumped::Stop(60000));
  FailureTests(folder, scene);
  {
    std::vector<uint64_t> traces;
    for (const auto& entry : fs::directory_iterator(folder / "at", ignored)) {
      Frame frame;
      CHECK(fs::exists(entry.path() / "done.txt") && LoadFrame(entry.path(), &frame));
      traces.push_back(frame.manifest.value("trace_frame", uint64_t{0}));
    }
    std::ranges::sort(traces);
    CHECK((traces == std::vector<uint64_t>{107, 108}));
  }
  std::map<std::string, std::vector<fs::path>> frames;
  for (const char* label : {"pair", "silent", "plain"}) {
    for (const auto& entry : fs::directory_iterator(folder / label, ignored)) {
      if (fs::exists(entry.path() / "done.txt")) frames[label].push_back(entry.path());
    }
    std::ranges::sort(frames[label]);
  }
  CHECK(frames["pair"].size() == 2 && frames["silent"].size() == 1 && frames["plain"].size() == 1);
  if (failures != 0) return false;
  const auto number = [](const fs::path& path) { return std::stoull(path.filename().string().substr(6)); };
  CHECK(number(frames["pair"][1]) == number(frames["pair"][0]) + 1);
  // The second frame's equal bytes are the first's files.
  size_t linked = 0;
  for (const auto& blob : fs::directory_iterator(frames["pair"][1] / "blobs")) linked += fs::hard_link_count(blob.path()) >= 2;
  CHECK(linked >= 4);
  {
    Frame plain;
    CHECK(LoadFrame(frames["plain"][0], &plain));
    CHECK(!plain.manifest.contains("draws") && !plain.manifest.contains("stats") && plain.manifest["events"].size() == 1);
    CHECK(!plain.manifest["events"][0].contains("copies") && std::ranges::all_of(plain.copies, [](const Copy& copy) { return copy.reason.empty(); }));
  }
  // The replay's pictures against the test's own, by the native ids.
  const auto pictures_equal = [&](const Outcome& outcome, size_t truth) {
    const std::array<ID3D11Texture2D*, 3> drawn = {scene.pictures[0].Get(), scene.pictures[1].Get(), scene.depth.Get()};
    size_t equal = 0;
    for (size_t index = 0; index < drawn.size(); ++index) {
      const auto found = outcome.live.find(std::format("{:#x}", reinterpret_cast<uintptr_t>(drawn[index])));
      if (found == outcome.live.end()) continue;
      const Copy like = {.desc = {{"Format", static_cast<int>((index == 2) ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_R16G16B16A16_FLOAT)}},
                         .subresources = {{.row_bytes = static_cast<UINT>(truths[truth][index].size() / Scene::SIZE), .rows = Scene::SIZE}}};
      equal += Read(found->second.resource.Get(), like)[0] == truths[truth][index];
    }
    return equal;
  };
  const auto print = [](const char* name, const Outcome& outcome) {
    std::printf("%s: %zu made again, %zu left out, %zu not bound, %zu compared, %zu different, %zu counted, %zu apart\n", name, outcome.drawn,
                outcome.not_drawn, outcome.refused, outcome.compared, outcome.different, outcome.counted, outcome.count_apart);
    for (const auto& note : outcome.notes) std::printf("  %s\n", note.c_str());
  };
  for (size_t index = 0; index < 2; ++index) {
    // The finals dropped, so the pictures judged are the replay's own.
    Frame frame;
    CHECK(LoadFrame(frames["pair"][index], &frame, true));
    const size_t copies = frame.manifest["events"].back()["copies"];
    CHECK(frame.manifest["finals"].size() == 3 && frame.copies.size() == copies + 3);
    const Outcome whole = Replay(&frame);
    print("pair", whole);
    CHECK(whole.drawn == 20 && whole.not_drawn == 1 && whole.refused == 0);
    CHECK(whole.compared >= 4 && whole.different == 0 && whole.counted == 20 && whole.count_apart == 0);
    Frame shorter;
    CHECK(LoadFrame(frames["pair"][index], &shorter, true));
    shorter.copies.resize(copies);
    CHECK(pictures_equal(Replay(&shorter), index) == 3);
    // CONTROL: every draw's constants a draw late.
    Frame late;
    CHECK(LoadFrame(frames["pair"][index], &late, true));
    std::vector<size_t> constants;
    const std::string id = std::format("{:#x}", reinterpret_cast<uintptr_t>(scene.constants.Get()));
    for (size_t copy = 0; copy < late.copies.size(); ++copy) {
      if (late.copies[copy].id == id) constants.push_back(copy);
    }
    CHECK(constants.size() == 22);  // each draw's and the own pass's, after draw 12
    late.copies[constants[8]].subresources = late.copies[constants[7]].subresources;
    const Outcome late_outcome = Replay(&late);
    print("CONTROL constants of draw 7 in draw 8", late_outcome);
    CHECK(late_outcome.different != 0);
    // CONTROL: a draw left out.
    Frame without;
    CHECK(LoadFrame(frames["pair"][index], &without, true));
    without.manifest["events"][5]["name"] = "left out";
    const Outcome without_outcome = Replay(&without);
    print("CONTROL a draw left out", without_outcome);
    CHECK(without_outcome.different != 0);
  }
  // CONTROLS: each state put back to its default in the dump, as a dump that lost it would hold it.
  struct Lost {
    const char* what;
    size_t event;  // the own pass comes after draw 12: a later draw's event is one further
    const char* path;
    json value;
  };
  const std::vector<Lost> states = {
      {"the rasterizer state (front culling)", 1, "/host/rs/state", nullptr},
      {"the stencil reference", 2, "/host/om/stencil_ref", 0},
      {"the depth-stencil state (stencil written)", 2, "/host/om/depth_stencil", nullptr},
      {"the blend factor", 3, "/host/om/blend_factor", json::array({1, 1, 1, 1})},
      {"the depth-stencil state (stencil tested)", 4, "/host/om/depth_stencil", nullptr},
      {"the instance count", 7, "/host/draw/instance_count", 1},
      {"the first instance", 7, "/host/draw/first_instance", 0},
      {"the scissor", 8, "/host/rs/scissors", json::array({json::array({0, 0, Scene::SIZE, Scene::SIZE})})},
      {"the rasterizer state (scissor on)", 8, "/host/rs/state", nullptr},
      {"the vertex offset", 10, "/host/draw/vertex_offset", 0},
      {"the first index", 10, "/host/draw/first_index", 0},
      {"the first vertex", 14, "/host/draw/first_vertex", 0},
      {"the vertex buffer's offset", 17, "/host/ia/vb/0/3", 0},
      {"the index buffer's offset", 17, "/host/ia/ib/2", 0},
      {"the sample mask", 18, "/host/om/sample_mask", UINT_MAX},
      {"the vertex constants' range", 19, "/host/vs/cb/0/2", 0},
      {"the pixel constants' range", 19, "/host/ps/cb/0/2", 0},
      {"the second target", 20, "/host/om/rtv/1/0", 5},
      {"the vertex shader's view at t102", 21, "/host/vs/srv", json::array()},
  };
  for (const auto& lost : states) {
    Frame frame;
    CHECK(LoadFrame(frames["pair"][0], &frame, true));
    json& value = frame.manifest["events"][lost.event][json::json_pointer(lost.path)];
    CHECK(value != lost.value);
    value = lost.value;
    const Outcome outcome = Replay(&frame);
    std::printf("CONTROL %s lost: %zu of %zu differ, %zu counts apart\n", lost.what, outcome.different, outcome.compared, outcome.count_apart);
    CHECK(outcome.different != 0);
  }
  // CONTROL: a write no event told of.
  Frame silent;
  CHECK(LoadFrame(frames["silent"][0], &silent, true));
  const Outcome silent_outcome = Replay(&silent);
  print("CONTROL a write without its event", silent_outcome);
  CHECK(silent_outcome.different != 0);
  PrintDebugMessages();
  return failures == 0;
}

}  // namespace draws
