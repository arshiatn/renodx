// R-2385 (d_gi_ambient_1220.md rev 4.1, 6.3 / 7): the arms of J2, K6 and K7 on a real 4K dump, inside test\tw_d3d11_replay: included by
// replay.cpp right before its main (replay_arms.patch), so its statics (device, context, Frame, BindHost, RunDraw, Restore, Make, WaitIdle)
// are in scope. The bars and the way to run it: replay_arms.md; the verdicts: replay_arms.py.
//   replay.exe --arms <n> <frame> --out <file.json> --composite <light_bounce_composite.cso> [--direct <light_bounce_apply_direct.cso>] --settle
// Every arm draws the frame's main-view sun draws with the game's own shaders and state (BindHost) into a light buffer of the arm's own, and
// adds the bounce as the dump had it (its AFTER copy: no trace, no resolve, no denoise). The per-draw arms run the module's own callback
// (light_bounce::OnSunDraw, traced_frame set to this frame: the apply alone).
//   A   R11G11B10F, per draw: today            B   RGBA16F + UAV flag, per draw         C   RGBA16F + UAV flag, the composite
//   D   RGBA16F, per draw (the flag's price)   E   R11G11B10F + UAV flag, per draw      A2  A again, last in every round
//   W   (--direct, set 2) A with W4's `_direct` build of the apply (K2)
//   F   (the module's route) C's draws with no twin given: the module's fallback, arm B's picture
// Set 1: the bounce as recorded (GT-VBGI at Quarter, Denoiser on). Set 2: the same bounce brought to scale 1 (nearest).
// RENODX_ARMS_END_RUN (the module has light_bounce::EndRun and its three hooks): every draw of C and F goes through the module's OnSunDraw with
// the composite on, EndRun ends the run; the arms only say which texture is the twin and hand it material_id. J2 and K6 count for the shipped
// code in that build alone. Without it C is the prepared shader with the arms' own table and binding: a prototype (replay_arms.py says so).
namespace arms {

namespace lb = twattila::light_bounce::internal;

constexpr DXGI_FORMAT R11 = DXGI_FORMAT_R11G11B10_FLOAT;
constexpr DXGI_FORMAT TWIN = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT EXACT = DXGI_FORMAT_R32G32B32A32_FLOAT;
constexpr int ADDITIVE_DRAWS = 32;  // full-screen additive draws after the sun draws: one blend's price = their time / 32
constexpr int READ_DRAWS = 32;      // full-screen draws of one read of the light each: a later reader's price = their time / 32
constexpr UINT SHARE_SLOT = 52;     // the apply's t_bounce_share; the composite's own slot is the next one
constexpr UINT MOST_ENTRIES = 8;

// The module has the composite in this form alone (run.ps1 -TracedGiForm).
#if !defined(RENODX_ARMS_END_RUN) && defined(RENODX_TW_TRACED_GI_FORM)
#define RENODX_ARMS_END_RUN 1
#endif
#if defined(RENODX_ARMS_END_RUN)
constexpr bool MODULE = true;
#else
constexpr bool MODULE = false;
#endif

enum class Form { PER_DRAW, COMPOSITE, FALLBACK, SUN_ONLY };
struct Arm {
  const char* name;
  DXGI_FORMAT format;
  bool uav;
  Form form;
  bool direct = false;  // W4's build of the apply
  bool black = false;   // onto a cleared buffer, the game's own light masked out: the added light alone
};

struct Light {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11ShaderResourceView> srv;
};

// light_bounce_composite.cs_5_0.hlsl's b13.
struct ClassEntry {
  UINT read_mask = 0;
  UINT function = 0;
  UINT reference = 0;
  UINT takes_share = 0;
};
struct RunTable {
  std::array<ClassEntry, MOST_ENTRIES> entries = {};
  UINT count = 0;
  std::array<UINT, 2> view = {};
  float padding = 0.f;
};
static_assert(sizeof(RunTable) == 144);

struct Span {
  std::string segment;
  size_t begin = 0;
  size_t end = 0;
};

// The device's objects of the arms, made once.
struct Objects {
  ComPtr<ID3D11VertexShader> triangle;
  ComPtr<ID3D11PixelShader> copy;     // t0's texel, alpha 1 (the design's light_twin_copy as a draw)
  ComPtr<ID3D11PixelShader> magnify;  // t0 at 1 / scale, nearest
  ComPtr<ID3D11PixelShader> colour;   // a small light, other in each texel
  ComPtr<ID3D11PixelShader> direct;
  ComPtr<ID3D11PixelShader> game_ao;  // the add-on's ssao00 (its rt_ambient_alone early-out)
  ComPtr<ID3D11PixelShader> traced_ao;
  ComPtr<ID3D11ComputeShader> material;
  ComPtr<ID3D11ComputeShader> composite;
  ComPtr<ID3D11BlendState> replace;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11BlendState> no_write;
  ComPtr<ID3D11BlendState> red_only;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11SamplerState> linear_clamp;
  ComPtr<ID3D11Buffer> table;
  ComPtr<ID3D11Buffer> values;    // 16 bytes
  ComPtr<ID3D11Buffer> injected;  // ShaderInjectData, rt_ambient_alone alone set
  ComPtr<ID3D11Texture2D> material_id;
  ComPtr<ID3D11UnorderedAccessView> material_uav;
  ComPtr<ID3D11ShaderResourceView> material_srv;
  ComPtr<ID3D11RenderTargetView> read_rtv;  // where the later readers' stand-ins write (R11G11B10F, the light's size)
  std::vector<ComPtr<ID3D11Query>> stamps;
  size_t stamps_used = 0;
  std::vector<Span> spans;
};
static Objects objects;
static std::map<std::pair<int, int>, lb::DeviceObjects> module_objects;  // the module's own, per (light format, scale)

static bool MakeObjects(UINT width, UINT height, const fs::path& composite, const fs::path& direct, std::string* why) {
  const auto pixel = [](const std::string& source, ComPtr<ID3D11PixelShader>* made) {
    const auto code = Compile(source, "ps_5_0");
    return !code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, made->ReleaseAndGetAddressOf()));
  };
  const bool shaders =
      SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.triangle.GetAddressOf()))
      && pixel("Texture2D<float4> t : register(t0); float4 main(float4 p : SV_Position) : SV_Target { return float4(t.Load(int3(p.xy, 0)).rgb, 1.f); }",
               &objects.copy)
      && pixel("Texture2D<float4> t : register(t0); cbuffer c : register(b0) { uint scale; }"
               " float4 main(float4 p : SV_Position) : SV_Target { return t.Load(int3((int2)p.xy / (int)scale, 0)); }",
               &objects.magnify)
      && pixel("float4 main(float4 p : SV_Position) : SV_Target { return float4(float3(1.f, 2.f, 4.f) * ldexp(1.f + ((uint)p.x & 7u), -12), 0.f); }",
               &objects.colour)
      && SUCCEEDED(device->CreatePixelShader(__0xBD389EF1.data(), __0xBD389EF1.size(), nullptr, objects.game_ao.GetAddressOf()))
      && SUCCEEDED(device->CreatePixelShader(__rt_ambient_apply.data(), __rt_ambient_apply.size(), nullptr, objects.traced_ao.GetAddressOf()));
  const auto material = Compile(
      "Texture2D<uint2> stencil : register(t0); RWTexture2D<uint> id : register(u0);"
      " [numthreads(8, 8, 1)] void main(uint3 p : SV_DispatchThreadID) { id[p.xy] = stencil.Load(int3(p.xy, 0)).g; }",
      "cs_5_0");
  const auto composite_code = ReadFile(composite);
  if (!shaders || material.empty() || composite_code.empty()
      || FAILED(device->CreateComputeShader(material.data(), material.size(), nullptr, objects.material.GetAddressOf()))
      || FAILED(device->CreateComputeShader(composite_code.data(), composite_code.size(), nullptr, objects.composite.GetAddressOf()))) {
    *why = "a shader was refused (--composite: its cso?)";
    return false;
  }
  if (!direct.empty()) {
    const auto code = ReadFile(direct);
    if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, objects.direct.GetAddressOf()))) {
      *why = "--direct: refused";
      return false;
    }
  }
  const auto blend = [](UINT8 mask, bool add, ComPtr<ID3D11BlendState>* made) {
    D3D11_BLEND_DESC desc = {};
    desc.RenderTarget[0] = {.BlendEnable = add, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = (add ? D3D11_BLEND_ONE : D3D11_BLEND_ZERO),
                            .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = (add ? D3D11_BLEND_ZERO : D3D11_BLEND_ONE),
                            .DestBlendAlpha = (add ? D3D11_BLEND_ONE : D3D11_BLEND_ZERO), .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                            .RenderTargetWriteMask = mask};
    return SUCCEEDED(device->CreateBlendState(&desc, made->GetAddressOf()));
  };
  const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  const D3D11_DEPTH_STENCIL_DESC no_depth = {};
  D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  const auto buffer = [](size_t bytes, const void* data, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((bytes + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    std::vector<uint8_t> padded(desc.ByteWidth);
    if (data != nullptr) {
      std::memcpy(padded.data(), data, bytes);
    }
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    return SUCCEEDED(device->CreateBuffer(&desc, &initial, made->GetAddressOf()));
  };
  ShaderInjectData injected = {};
  injected.rt_ambient_alone = 1.f;
  const D3D11_TEXTURE2D_DESC material_id = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UINT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_TEXTURE2D_DESC read_target = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = R11, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> read_texture;
  constexpr UINT8 RGB = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
  if (!blend(D3D11_COLOR_WRITE_ENABLE_ALL, false, &objects.replace) || !blend(RGB, true, &objects.add) || !blend(0, false, &objects.no_write)
      || !blend(D3D11_COLOR_WRITE_ENABLE_RED, false, &objects.red_only)
      || FAILED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.GetAddressOf()))
      || FAILED(device->CreateDepthStencilState(&no_depth, objects.no_depth.GetAddressOf()))
      || FAILED(device->CreateSamplerState(&sampler, objects.linear_clamp.GetAddressOf()))
      || !buffer(sizeof(RunTable), nullptr, &objects.table) || !buffer(16, nullptr, &objects.values)
      || !buffer(sizeof(injected), &injected, &objects.injected)
      || FAILED(device->CreateTexture2D(&material_id, nullptr, objects.material_id.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(objects.material_id.Get(), nullptr, objects.material_uav.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(objects.material_id.Get(), nullptr, objects.material_srv.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&read_target, nullptr, read_texture.GetAddressOf()))
      || FAILED(device->CreateRenderTargetView(read_texture.Get(), nullptr, objects.read_rtv.GetAddressOf()))) {
    *why = "a state, buffer, material_id or the read target was refused";
    return false;
  }
  for (const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_TIMESTAMP}; objects.stamps.size() < 32;) {
    if (FAILED(device->CreateQuery(&desc, objects.stamps.emplace_back().GetAddressOf()))) {
      *why = "no timestamp query";
      return false;
    }
  }
  return true;
}

// The time from here to Stop() under `segment` (--settle: the GPU idle first, so no upload or restore before it is in it).
static void Start(const std::string& segment) {
  if (settle) {
    WaitIdle("the settle before a segment");
  }
  objects.spans.push_back({.segment = segment, .begin = objects.stamps_used});
  context->End(objects.stamps[objects.stamps_used++].Get());
}
static void Stop() {
  objects.spans.back().end = objects.stamps_used;
  context->End(objects.stamps[objects.stamps_used++].Get());
}

// A full-screen triangle with `shader` over the bound target's `width` x `height`.
static void FullScreen(ID3D11PixelShader* shader, ID3D11BlendState* blend, UINT width, UINT height, int draws = 1) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<FLOAT>(width), .Height = static_cast<FLOAT>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(objects.rasterizer.Get());
  context->OMSetDepthStencilState(objects.no_depth.Get(), 0);
  context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(objects.triangle.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  for (int index = 0; index < draws; ++index) context->Draw(3, 0);
}

static void DrawGame(const json& draw) {
  if (draw["kind"] == "indexed") {
    context->DrawIndexedInstanced(draw["index_count"], draw["instance_count"], draw["first_index"], draw["vertex_offset"], draw["first_instance"]);
  } else {
    context->DrawInstanced(draw["vertex_count"], draw["instance_count"], draw["first_vertex"], draw["first_instance"]);
  }
}

static ComPtr<ID3D11ShaderResourceView> ViewOf(const Frame& frame, const Copy* copy) {
  auto& initial = frame.resident[static_cast<size_t>(copy - frame.copies.data())].initial;
  if (!initial) {
    initial = Make(*copy);
  }
  ComPtr<ID3D11ShaderResourceView> view;
  if (initial) {
    device->CreateShaderResourceView(initial.Get(), nullptr, view.GetAddressOf());
  }
  return view;
}

static bool MakeLight(const Arm& arm, UINT width, UINT height, Light* light) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = arm.format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = static_cast<UINT>(D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE
                                                                    | (arm.uav ? D3D11_BIND_UNORDERED_ACCESS : 0))};
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, light->texture.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateRenderTargetView(light->texture.Get(), nullptr, light->rtv.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(light->texture.Get(), nullptr, light->srv.ReleaseAndGetAddressOf()))
         && (!arm.uav || SUCCEEDED(device->CreateUnorderedAccessView(light->texture.Get(), nullptr, light->uav.ReleaseAndGetAddressOf())));
}

// The module's runtime and objects as `event`'s apply had them, at the arm's light format and the set's bounce scale. Empty: ready.
static std::string PrepareModule(const Frame& frame, const json& event, const Arm& arm, int set, const D3D11_TEXTURE2D_DESC& light) {
  const auto recorded = Bytes(frame, event, "bounce.constants");
  // The recordings' struct ends before today's last four floats (80 of 96 bytes): the apply reads none of those, zeros stand for them.
  if (recorded.size() < 80 || recorded.size() > sizeof(LightBounceConstants)) return std::format("bounce.constants: {} bytes", recorded.size());
  auto& runtime = lb::runtime;
  runtime.settings = {};
  std::memcpy(&runtime.settings, recorded.data(), recorded.size());
  const auto recorded_scale = static_cast<UINT>(runtime.settings.scale);
  if (runtime.settings.texel_centre != 0.f || runtime.settings.directional != 0.f || Value(event, "bounce.directional") != 0.0
      || Value(event, "bounce.denoise") == 0.0) {
    return "not the recordings' route (GT-VBGI, Denoiser on, Directional off)";
  }
  if (set == 2) {
    runtime.settings.scale = 1.f;
  }
  runtime.frame = Counter(event, "bounce.frame");
  runtime.display_width = light.Width;
  runtime.display_height = light.Height;
  runtime.apply_per_pixel = false;
  runtime.denoise = true;
  runtime.directional = false;
  const json* compute = FindEvent(frame, "sss.compute");
  twattila::frame_history::render_width.store(static_cast<uint32_t>((compute == nullptr) ? 0.0 : Value(*compute, "frame_history.render_width")));
  twattila::frame_history::render_height.store(static_cast<uint32_t>((compute == nullptr) ? 0.0 : Value(*compute, "frame_history.render_height")));
  twattila::frame_history::effect_share.store(1.f);
  twattila::frame_history::tonemapped.store(false);
  if (!lb::Prepare(context.Get(), device.Get(), light, light.Format, static_cast<UINT>(runtime.settings.scale), false)) return "Prepare failed";
  // The bounce the event's apply read: the denoised one its own frame made (its after).
  const Copy* bounce_copy = Find(frame, event, "after", "bounce.denoised");
  if (bounce_copy == nullptr) return "no bounce.denoised after it";
  const auto view = ViewOf(frame, bounce_copy);
  D3D11_TEXTURE2D_DESC desc = {};
  runtime.objects.denoised.texture->GetDesc(&desc);
  if (!view || static_cast<DXGI_FORMAT>(bounce_copy->desc["Format"].get<int>()) != desc.Format) return "bounce.denoised: another format than this build's";
  const UINT scale = (set == 2) ? recorded_scale : 1u;
  if (set == 1 && (bounce_copy->desc["Width"].get<UINT>() != desc.Width || bounce_copy->desc["Height"].get<UINT>() != desc.Height)) {
    return "bounce.denoised: another size than this build's";
  }
  const std::array<UINT, 4> constants = {scale};
  context->UpdateSubresource(objects.values.Get(), 0, nullptr, constants.data(), 0, 0);
  context->OMSetRenderTargets(1, runtime.objects.denoised.rtv.GetAddressOf(), nullptr);
  context->PSSetShaderResources(0, 1, view.GetAddressOf());
  context->PSSetConstantBuffers(0, 1, objects.values.GetAddressOf());
  FullScreen(objects.magnify.Get(), objects.replace.Get(), desc.Width, desc.Height);
  runtime.objects.traced_frame = runtime.frame;  // the module then only applies
  runtime.objects.held_frame = UINT64_MAX;
  runtime.objects.sh_traced = false;
  runtime.objects.texel_centre = 0.f;
  context->UpdateSubresource(runtime.objects.constants.Get(), 0, nullptr, &runtime.settings, 0, 0);
  runtime.objects.uploaded = runtime.settings;
  return {};
}

// The game's object at a pixel shader slot of `event` (`list`: "srv", "cb"). BindHost makes every event its own objects: where two of the run's
// draws had one object (the G-buffer, the camera), the second draw gets the first one's, as in the game, or the module would see another run.
static const Copy* HostCopy(const Frame& frame, const json& event, const char* list, UINT slot) {
  for (const auto& item : event["host"]["ps"][list]) {
    if (item[0].get<UINT>() == slot) return &frame.copies[item[1].get<size_t>()];
  }
  return nullptr;
}
static bool SameObject(const Copy* first, const Copy* second) {
  return first != nullptr && second != nullptr && first->id == second->id && SameBytes(*first, *second);
}

// The run's material_id from the bound depth-stencil view's stencil plane, the targets put back behind it (W7: the add-on's guide pass).
static bool WriteMaterial(const Light& light, ID3D11DepthStencilView* depth, UINT width, UINT height) {
  ComPtr<ID3D11Resource> texture;
  depth->GetResource(texture.GetAddressOf());
  const D3D11_SHADER_RESOURCE_VIEW_DESC plane = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                 .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> stencil_view;
  if (FAILED(device->CreateShaderResourceView(texture.Get(), &plane, stencil_view.GetAddressOf()))) return false;
  Start("material");
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->CSSetShader(objects.material.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, stencil_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, objects.material_uav.GetAddressOf(), nullptr);
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  ID3D11ShaderResourceView* no_view = nullptr;
  ID3D11UnorderedAccessView* no_uav = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
  context->CSSetShaderResources(0, 1, &no_view);
  context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), depth);
  Stop();
  return true;
}

#if defined(RENODX_ARMS_END_RUN)
// What the module asks the add-on for (the design's W7): the arm's light as the twin (F: no twin), its material_id.
static ID3D11Texture2D* twin_texture = nullptr;
static ID3D11UnorderedAccessView* twin_uav = nullptr;
static ID3D11UnorderedAccessView* TwinOf(ID3D11Texture2D* light) {
  return (light != nullptr && light == twin_texture) ? twin_uav : nullptr;
}
static ID3D11ShaderResourceView* MaterialIdOf() {
  return objects.material_srv.Get();
}
#endif

// One arm's frame. Each event's own work stands in its own segments ("sun": the game's draw and, per draw, its apply; "material";
// "composite"; "additive": the 32 draws after it; "read": 32 draws that read the light).
static std::string RunArm(const Frame& frame, const std::vector<const json*>& suns, const Arm& arm, int set, bool additive, const Light& light) {
  D3D11_TEXTURE2D_DESC desc = {};
  light.texture->GetDesc(&desc);
  auto& kept = module_objects[{static_cast<int>(arm.format), set}];
  std::swap(lb::runtime.objects, kept);
  struct PutBack {
    lb::DeviceObjects* kept;
    ~PutBack() { std::swap(lb::runtime.objects, *kept); }
  } put_back = {&kept};
  objects.stamps_used = 0;
  objects.spans.clear();
  context->ClearState();
  // The light as the frame's first sun draw left it (the texels no sun draw covers keep it), or nothing.
  const Copy* first = Find(frame, *suns[0], "before", "bounce.light");
  if (first == nullptr) return "no bounce.light before the first sun draw";
  if (arm.black) {
    constexpr FLOAT NOTHING[4] = {};
    context->ClearRenderTargetView(light.rtv.Get(), NOTHING);
  } else {
    const auto view = ViewOf(frame, first);
    if (!view) return "bounce.light: no view";
    context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
    context->PSSetShaderResources(0, 1, view.GetAddressOf());
    FullScreen(objects.copy.Get(), objects.replace.Get(), desc.Width, desc.Height);
  }

  RunTable table = {};
  ComPtr<ID3D11Buffer> run_camera;
  std::array<ComPtr<ID3D11ShaderResourceView>, lb::PREPARED_VIEW - lb::GBUFFER_VIEW> run_gbuffer;
  ComPtr<ID3D11ShaderResourceView> run_share;
  const bool joins = arm.form == Form::COMPOSITE || arm.form == Form::FALLBACK;  // the draws of a run the composite ends
#if defined(RENODX_ARMS_END_RUN)
  twin_texture = (arm.form == Form::COMPOSITE) ? light.texture.Get() : nullptr;
  twin_uav = light.uav.Get();
  lb::twin_of.store(&TwinOf);
  lb::material_id_of.store(&MaterialIdOf);
  lb::composite_form.store(joins ? 2 : 0);
#endif
  for (const json* event : suns) {
    context->ClearState();
    if (auto why = PrepareModule(frame, *event, arm, set, desc); !why.empty()) return why;
    if (arm.form == Form::SUN_ONLY) {
      lb::runtime.settings.strength = 0.f;
    }
    HostResources resources;
    if (auto why = BindHost(frame, *event, &resources); !why.empty()) return why;
    // The arm's light in place of the game's.
    ComPtr<ID3D11RenderTargetView> game_light;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, game_light.GetAddressOf(), depth.GetAddressOf());
    if (!game_light || !depth) return "a sun draw without a light buffer or a depth-stencil view";
    context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), depth.Get());
    if (arm.black) {
      context->OMSetBlendState(objects.no_write.Get(), nullptr, 0xFFFFFFFF);
    }
    const auto gbuffer_slot = static_cast<UINT>(Value(*event, "bounce.gbuffer_slot"));
    const auto camera_slot = static_cast<UINT>(Value(*event, "bounce.camera_slot"));
    const bool first_draw = event == suns[0];
    if (joins && first_draw) {
      for (UINT channel = 0; channel < run_gbuffer.size(); ++channel) {
        context->PSGetShaderResources(gbuffer_slot + channel, 1, run_gbuffer[channel].ReleaseAndGetAddressOf());
      }
      context->PSGetConstantBuffers(camera_slot, 1, run_camera.ReleaseAndGetAddressOf());
      if (!WriteMaterial(light, depth.Get(), desc.Width, desc.Height)) return "no view of the stencil plane";
    } else if (joins) {
      const auto first_slot = static_cast<UINT>(Value(*suns[0], "bounce.gbuffer_slot"));
      for (UINT channel = 0; channel < run_gbuffer.size(); ++channel) {
        if (!SameObject(HostCopy(frame, *suns[0], "srv", first_slot + channel), HostCopy(frame, *event, "srv", gbuffer_slot + channel))) {
          return "another G-buffer in the run's second draw";
        }
        context->PSSetShaderResources(gbuffer_slot + channel, 1, run_gbuffer[channel].GetAddressOf());
      }
      if (!SameObject(HostCopy(frame, *suns[0], "cb", static_cast<UINT>(Value(*suns[0], "bounce.camera_slot"))), HostCopy(frame, *event, "cb", camera_slot))) {
        return "another camera in the run's second draw";
      }
      context->PSSetConstantBuffers(camera_slot, 1, run_camera.GetAddressOf());
    }
    if (!joins || MODULE) {
      const bounce::SunDraw sun_draw = {.standard = Value(*event, "bounce.standard") != 0.0, .gbuffer_slot = gbuffer_slot, .camera_slot = camera_slot,
                                        .diffuse_rule = lb::runtime.settings.diffuse_rule};
      const ComPtr<ID3D11PixelShader> apply = lb::runtime.objects.apply;
      if (arm.direct) {
        lb::runtime.objects.apply = objects.direct;
      }
      bool posted = false;
      Start("sun");
      const bool bypass = RunDraw(bounce::OnSunDraw, sun_draw, (*event)["host"]["draw"], &posted);
      Stop();
      lb::runtime.objects.apply = apply;
      if (bypass == (arm.form == Form::SUN_ONLY)) return "the module's callback took another way (it applies: bypass, strength 0: none)";
      continue;
    }

    // The prototype of the composite: every draw its class entry (the run's inputs: kept at its first draw above).
    ComPtr<ID3D11DepthStencilState> state;
    UINT reference = 0;
    context->OMGetDepthStencilState(state.GetAddressOf(), &reference);
    D3D11_DEPTH_STENCIL_DESC stencil = {};
    if (state) {
      state->GetDesc(&stencil);
    }
    if (!stencil.StencilEnable || stencil.DepthEnable || std::memcmp(&stencil.FrontFace, &stencil.BackFace, sizeof(stencil.FrontFace)) != 0
        || table.count == MOST_ENTRIES) {
      return "a sun draw that cannot join (its own run in the design): no such draw is in the 29 dumps";
    }
    ComPtr<ID3D11ShaderResourceView> share;
    context->PSGetShaderResources(SHARE_SLOT, 1, share.GetAddressOf());
    if (share) {
      run_share = share;
    }
    table.entries[table.count++] = {.read_mask = stencil.StencilReadMask, .function = static_cast<UINT>(stencil.FrontFace.StencilFunc),
                                    .reference = reference, .takes_share = (share ? 1u : 0u)};
    Start("sun");
    DrawGame((*event)["host"]["draw"]);
    Stop();
  }

  if (joins) {
#if defined(RENODX_ARMS_END_RUN)
    Start("composite");
    const bool ran = bounce::EndRun(context.Get());
    Stop();
    lb::composite_form.store(0);
    twin_texture = nullptr;
    if (ran != (arm.form == Form::COMPOSITE)) return ran ? "EndRun ran a composite without a twin" : "EndRun ran no composite";
#else
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    context->RSGetViewports(&viewports, &viewport);
    table.view = {static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height)};
    context->UpdateSubresource(objects.table.Get(), 0, nullptr, &table, 0, 0);
    std::array<ID3D11ShaderResourceView*, lb::VIEW_COUNT> inputs = {};
    inputs[lb::LIGHT_VIEW] = objects.material_srv.Get();
    inputs[lb::HISTORY_VIEW] = lb::runtime.objects.denoised.srv.Get();
    for (size_t channel = 0; channel < run_gbuffer.size(); ++channel) inputs[lb::GBUFFER_VIEW + channel] = run_gbuffer[channel].Get();
    const std::array<ID3D11Buffer*, 3> buffers = {run_camera.Get(), lb::runtime.objects.constants.Get(), objects.table.Get()};  // b11-b13
    static_assert(lb::CONSTANTS_SLOT + lb::CAMERA_CONSTANTS == 11);
    Start("composite");
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CSSetShader(objects.composite.Get(), nullptr, 0);
    context->CSSetShaderResources(lb::VIEWS_SLOT, lb::VIEW_COUNT, inputs.data());
    ID3D11ShaderResourceView* const shares[] = {nullptr, run_share.Get()};  // the apply's own slot empty: the class entry says who takes it
    context->CSSetShaderResources(SHARE_SLOT, 2, shares);
    context->CSSetConstantBuffers(11, static_cast<UINT>(buffers.size()), buffers.data());
    context->CSSetUnorderedAccessViews(0, 1, light.uav.GetAddressOf(), nullptr);
    context->Dispatch((table.view[0] + 7) / 8, (table.view[1] + 7) / 8, 1);
    ID3D11UnorderedAccessView* no_uav = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    Stop();
#endif
  }
  if (additive) {
    context->OMSetRenderTargets(1, light.rtv.GetAddressOf(), nullptr);
    Start("additive");
    FullScreen(objects.colour.Get(), objects.add.Get(), desc.Width, desc.Height, ADDITIVE_DRAWS);
    Stop();
    // The later readers of the light: one read a pixel, into one and the same target in every arm.
    context->OMSetRenderTargets(1, objects.read_rtv.GetAddressOf(), nullptr);
    context->PSSetShaderResources(0, 1, light.srv.GetAddressOf());
    Start("read");
    FullScreen(objects.copy.Get(), objects.replace.Get(), desc.Width, desc.Height, READ_DRAWS);
    Stop();
    ID3D11ShaderResourceView* no_view = nullptr;
    context->PSSetShaderResources(0, 1, &no_view);
  }
  return {};
}

// ---- Reading back ----

static std::vector<uint8_t> ReadLight(ID3D11Texture2D* texture, UINT texel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (const HRESULT result = device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()); FAILED(result)) {
    GpuStop("arms: the staging copy of a light buffer", result);
  }
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (const HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped); FAILED(result)) {
    GpuStop("arms: Map of a light buffer", result);
  }
  std::vector<uint8_t> out(size_t{desc.Width} * desc.Height * texel_bytes);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(out.data() + (size_t{row} * desc.Width * texel_bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch),
                size_t{desc.Width} * texel_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return out;
}

static std::array<float, 3> Texel(const std::vector<uint8_t>& bytes, DXGI_FORMAT format, size_t texel) {
  namespace packed = DirectX::PackedVector;
  if (format == R11) {
    packed::XMFLOAT3PK value;
    std::memcpy(&value, bytes.data() + (texel * 4), 4);
    DirectX::XMFLOAT3 out;
    DirectX::XMStoreFloat3(&out, packed::XMLoadFloat3PK(&value));
    return {out.x, out.y, out.z};
  }
  if (format == TWIN) {
    std::array<uint16_t, 3> halves;
    std::memcpy(halves.data(), bytes.data() + (texel * 8), 6);
    return {packed::XMConvertHalfToFloat(halves[0]), packed::XMConvertHalfToFloat(halves[1]), packed::XMConvertHalfToFloat(halves[2])};
  }
  std::array<float, 3> out;
  std::memcpy(out.data(), bytes.data() + (texel * 16), 12);
  return out;
}

// A half as its place in the ordered halves (its steps from 0; negative ones below).
static int HalfPlace(const std::vector<uint8_t>& bytes, size_t texel, size_t channel) {
  uint16_t half = 0;
  std::memcpy(&half, bytes.data() + (texel * 8) + (channel * 2), 2);
  return ((half & 0x8000u) != 0) ? -static_cast<int>(half & 0x7FFFu) : static_cast<int>(half);
}

// J2: the arms' light buffers against each other and the dump's. The camera in `loaded` is moved for V0b and put back.
static bool Judge(Frame* loaded, const std::vector<const json*>& suns, int set, UINT width, UINT height, json* out, std::string* why) {
  const Frame& frame = *loaded;
  const auto light_of = [&](const Arm& arm, std::vector<uint8_t>* bytes) {
    Light light;
    if (!MakeLight(arm, width, height, &light)) {
      *why = std::format("arm {}: its light buffer was refused", arm.name);
      return false;
    }
    if (*why = RunArm(frame, suns, arm, set, false, light); !why->empty()) {
      *why = std::format("arm {}: {}", arm.name, *why);
      return false;
    }
    *bytes = ReadLight(light.texture.Get(), (arm.format == R11) ? 4u : ((arm.format == TWIN) ? 8u : 16u));
    return true;
  };
  UINT support = 0;
  if (FAILED(device->CheckFormatSupport(EXACT, &support)) || (support & D3D11_FORMAT_SUPPORT_BLENDABLE) == 0) {
    *why = "this device does not blend RGBA32F (the added light's exact target)";
    return false;
  }
  std::vector<uint8_t> today, per_draw, composite, sun_11, sun_twin, added_draw, added_composite;
  if (!light_of({.name = "A", .format = R11, .uav = false, .form = Form::PER_DRAW}, &today)
      || !light_of({.name = "B", .format = TWIN, .uav = true, .form = Form::PER_DRAW}, &per_draw)
      || !light_of({.name = "C", .format = TWIN, .uav = true, .form = Form::COMPOSITE}, &composite)
      || !light_of({.name = "sun into R11", .format = R11, .uav = false, .form = Form::SUN_ONLY}, &sun_11)
      || !light_of({.name = "sun into the twin", .format = TWIN, .uav = true, .form = Form::SUN_ONLY}, &sun_twin)
      || !light_of({.name = "added per draw", .format = EXACT, .uav = true, .form = Form::PER_DRAW, .black = true}, &added_draw)
      || !light_of({.name = "added by the composite", .format = EXACT, .uav = true, .form = Form::COMPOSITE, .black = true}, &added_composite)) {
    return false;
  }
  const size_t texels = size_t{width} * height;
  json& result = *out;
  if constexpr (MODULE) {
    // The fallback: the module told of no twin draws arm B's picture.
    std::vector<uint8_t> fallback;
    if (!light_of({.name = "F", .format = TWIN, .uav = true, .form = Form::FALLBACK}, &fallback)) return false;
    size_t different = 0;
    for (size_t texel = 0; texel < texels; ++texel) {
      different += (std::memcmp(fallback.data() + (texel * 8), per_draw.data() + (texel * 8), 8) != 0) ? 1 : 0;
    }
    result["fallback_different_texels"] = different;
  }
  if (set == 1) {
    // V0: today's arm against the dump's own light after its last sun draw, byte for byte; V0b below where it is not.
    const Copy* last = Find(frame, *suns.back(), "after", "bounce.light");
    size_t different = texels;
    if (last != nullptr && last->subresources[0].data.size() == today.size()) {
      different = 0;
      for (size_t texel = 0; texel < texels; ++texel) {
        different += (std::memcmp(today.data() + (texel * 4), last->subresources[0].data.data() + (texel * 4), 4) != 0) ? 1 : 0;
      }
    }
    result["v0_different_texels"] = different;
    // Where V0 breaks (told, no bar): the game's draws alone against the dump's light before its last apply, the differing texels'
    // box, their largest distance in float11 steps, whether they take a bounce, and the first eight.
    if (different != 0 && last != nullptr && last->subresources[0].data.size() == today.size()) {
      const uint8_t* const dumped = last->subresources[0].data.data();
      const Copy* before = Find(frame, *suns.back(), "before", "bounce.light");
      json report = {{"examples", json::array()}};
      std::array<size_t, 4> box = {width, height, 0, 0};
      size_t sun_differs = 0, unlit = 0;
      int furthest = 0;
      const auto packed_texel = [](const uint8_t* bytes, size_t texel) {
        uint32_t value = 0;
        std::memcpy(&value, bytes + (texel * 4), 4);
        return value;
      };
      for (size_t texel = 0; texel < texels; ++texel) {
        if (before != nullptr && suns.size() == 1) {
          sun_differs += packed_texel(sun_11.data(), texel) != packed_texel(before->subresources[0].data.data(), texel) ? 1 : 0;
        }
        const uint32_t ours = packed_texel(today.data(), texel), theirs = packed_texel(dumped, texel);
        if (ours == theirs) continue;
        const size_t x = texel % width, y = texel / width;
        box = {std::min(box[0], x), std::min(box[1], y), std::max(box[2], x), std::max(box[3], y)};
        const auto apart = [&](uint32_t shift, uint32_t mask) { return std::abs(static_cast<int>((ours >> shift) & mask) - static_cast<int>((theirs >> shift) & mask)); };
        furthest = std::max({furthest, apart(0, 0x7FF), apart(11, 0x7FF), apart(22, 0x3FF)});
        const auto light = Texel(added_draw, EXACT, texel);
        unlit += std::ranges::none_of(light, [](float value) { return value > 0.f; }) ? 1 : 0;
        if (report["examples"].size() < 8) {
          report["examples"].push_back({{"x", x}, {"y", y}, {"ours", ours}, {"dump", theirs}, {"sun", packed_texel(sun_11.data(), texel)},
                                        {"dump_before", before != nullptr ? packed_texel(before->subresources[0].data.data(), texel) : 0u}, {"added", light}});
        }
      }
      report["box"] = box;
      report["furthest_steps"] = furthest;
      report["without_bounce"] = unlit;
      report["sun_alone_differs"] = suns.size() == 1 ? json(sun_differs) : json(nullptr);
      result["v0_report"] = report;
      // V0b (12-22, written before its first run): the dump may differ only where one float step in the first sun draw's camera
      // already moves the light, a yes / no edge of the game's own arithmetic. The replay against itself with that camera moved,
      // the CPU's bytes and the card's kept copies of them both. Controls: nothing moved changes nothing, every float 4096 steps up
      // at least a tenth of the picture. The bar: at least 95 % of the differing texels among those any of the 12 patterns moves
      // (by chance a third at most), fewer of them than one pattern moves, none further off than the patterns move one. Must
      // fail: the same with a wrong patch of 96 x 96 texels beside them.
      constexpr int PATTERNS = 12;
      constexpr UINT PATCH = 96;
      const auto camera_slot = static_cast<UINT>(Value(*suns.front(), "bounce.camera_slot"));
      size_t camera = frame.copies.size();
      for (const auto& item : (*suns.front())["host"]["ps"]["cb"]) {
        if (item[0].get<UINT>() == camera_slot) {
          camera = item[1].get<size_t>();
        }
      }
      if (camera == frame.copies.size()) {
        *why = "V0b: the sun draw's camera is not in the dump";
        return false;
      }
      std::vector<std::pair<size_t, std::vector<uint8_t>>> kept;
      for (size_t copy = 0; copy < frame.copies.size(); ++copy) {
        if ((copy == camera || frame.copies[copy].id == frame.copies[camera].id)
            && frame.copies[copy].subresources[0].data.size() == frame.copies[camera].subresources[0].data.size()) {
          kept.emplace_back(copy, frame.copies[copy].subresources[0].data);
        }
      }
      const std::vector<uint8_t> original = frame.copies[camera].subresources[0].data;
      std::mt19937 random(2385);
      std::vector<uint8_t> moved(texels);  // by any pattern
      // Today's arm with every camera float that is no whole number `steps` up (0: as it was; 1: -1, 0 or +1 at random).
      const auto move = [&](int steps, bool mark, size_t* count, int* most) {
        std::vector<uint8_t> data = original;
        for (size_t offset = 0; offset + 4 <= data.size(); offset += 4) {
          float value = 0.f;
          std::memcpy(&value, data.data() + offset, 4);
          if (!std::isfinite(value) || std::fabs(value) < 1e-6f || std::fabs(value) > 1e7f || value == std::floor(value)) continue;
          int32_t bits = std::bit_cast<int32_t>(value) + (steps == 1 ? static_cast<int>(random() % 3) - 1 : steps);
          std::memcpy(data.data() + offset, &bits, 4);
        }
        for (const auto& [copy, bytes] : kept) {
          loaded->copies[copy].subresources[0].data = data;
          frame.resident.erase(copy);
        }
        std::vector<uint8_t> picture;
        const bool drawn = light_of({.name = "V0b", .format = R11, .uav = false, .form = Form::PER_DRAW}, &picture);
        for (const auto& [copy, bytes] : kept) {
          loaded->copies[copy].subresources[0].data = bytes;
          frame.resident.erase(copy);
        }
        if (!drawn) return false;
        *count = 0;
        for (size_t texel = 0; texel < texels; ++texel) {
          const uint32_t now = packed_texel(picture.data(), texel), was = packed_texel(today.data(), texel);
          if (now == was) continue;
          ++*count;
          for (const auto& [shift, mask] : {std::pair{0u, 0x7FFu}, std::pair{11u, 0x7FFu}, std::pair{22u, 0x3FFu}}) {
            *most = std::max(*most, std::abs(static_cast<int>((now >> shift) & mask) - static_cast<int>((was >> shift) & mask)));
          }
          if (mark) {
            moved[texel] = 1;
          }
        }
        return true;
      };
      size_t still = 0, far_off = 0, sum = 0;
      int unused = 0, moved_furthest = 0;
      if (!move(0, false, &still, &unused) || !move(4096, false, &far_off, &unused)) return false;
      for (int pattern = 0; pattern < PATTERNS; ++pattern) {
        size_t count = 0;
        if (!move(1, true, &count, &moved_furthest)) return false;
        sum += count;
      }
      size_t any = 0, among = 0, planted = 0, planted_among = 0;
      const size_t patch_x = (box[0] + box[2]) / 2, patch_y = (box[1] + box[3]) / 2;
      for (size_t texel = 0; texel < texels; ++texel) {
        const bool differs = packed_texel(today.data(), texel) != packed_texel(dumped, texel);
        const size_t x = texel % width, y = texel / width;
        const bool wrong = x >= patch_x && x < patch_x + PATCH && y >= patch_y && y < patch_y + PATCH;  // one step in red
        any += moved[texel];
        among += (differs && moved[texel] != 0) ? 1 : 0;
        planted += (differs || wrong) ? 1 : 0;
        planted_among += ((differs || wrong) && moved[texel] != 0) ? 1 : 0;
      }
      const auto lie_there = [](size_t count, size_t of_them) { return of_them * 100 >= count * 95; };
      const bool controls = still == 0 && far_off * 10 >= texels && !lie_there(planted, planted_among);
      const bool passed = lie_there(different, among) && any * 3 <= texels && static_cast<double>(different) < static_cast<double>(sum) / PATTERNS
                          && furthest <= moved_furthest;
      result["v0b"] = {{"verdict", !controls ? "INVALID" : (passed ? "PASS" : "FAIL")}, {"texels", texels}, {"differing", different}, {"furthest", furthest}, {"nothing_moved", still}, {"far_moved", far_off},
                       {"patterns", PATTERNS}, {"one_pattern", static_cast<double>(sum) / PATTERNS}, {"any_pattern", any}, {"among", among},
                       {"moved_furthest", moved_furthest}, {"planted", planted}, {"planted_among", planted_among}};
    }
  }
  size_t set_differs = 0;
  size_t added_texels = 0;
  size_t outside_differs = 0;
  size_t below_zero_sun = 0;
  size_t below_zero_composite = 0;
  std::array<int, 3> most = {};
  std::array<double, 3> steps = {}, added = {}, kept_c = {}, kept_b = {}, kept_a = {};
  for (size_t texel = 0; texel < texels; ++texel) {
    const auto by_draw = Texel(added_draw, EXACT, texel);
    const auto by_composite = Texel(added_composite, EXACT, texel);
    const bool lit_draw = std::ranges::any_of(by_draw, [](float value) { return value > 0.f; });
    const bool lit_composite = std::ranges::any_of(by_composite, [](float value) { return value > 0.f; });
    set_differs += (lit_draw != lit_composite) ? 1 : 0;
    const auto c = Texel(composite, TWIN, texel);
    const auto b = Texel(per_draw, TWIN, texel);
    const auto sun = Texel(sun_twin, TWIN, texel);
    below_zero_sun += std::ranges::any_of(sun, [](float value) { return value < 0.f; }) ? 1 : 0;
    below_zero_composite += std::ranges::any_of(c, [](float value) { return value < 0.f; }) ? 1 : 0;
    if (!lit_composite) {
      outside_differs += (c != b) ? 1 : 0;
      continue;
    }
    ++added_texels;
    const auto a = Texel(today, R11, texel);
    const auto old_sun = Texel(sun_11, R11, texel);
    for (size_t channel = 0; channel < 3; ++channel) {
      const int apart = HalfPlace(composite, texel, channel) - HalfPlace(per_draw, texel, channel);
      most[channel] = std::max(most[channel], std::abs(apart));
      steps[channel] += apart;
      added[channel] += by_composite[channel];
      kept_c[channel] += double{c[channel]} - sun[channel];
      kept_b[channel] += double{b[channel]} - sun[channel];
      kept_a[channel] += double{a[channel]} - old_sun[channel];
    }
  }
  for (size_t channel = 0; channel < 3; ++channel) {
    steps[channel] /= std::max<double>(1.0, static_cast<double>(added_texels));
    const double total = std::max(added[channel], 1e-30);
    kept_c[channel] /= total;
    kept_b[channel] /= total;
    kept_a[channel] /= total;
  }
  result["added_texels"] = added_texels;
  result["added_set_differs"] = set_differs;
  result["steps_most"] = most;
  result["steps_mean"] = steps;
  result["outside_differs"] = outside_differs;
  result["kept"] = {{"composite", kept_c}, {"per_draw", kept_b}, {"today", kept_a}};
  result["below_zero"] = {{"sun", below_zero_sun}, {"composite", below_zero_composite}};
  return true;
}

// ---- Timing ----

static bool ReadSpans(ID3D11Query* disjoint, std::map<std::string, double>* ms) {
  D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data = {};
  while (context->GetData(disjoint, &data, sizeof(data), 0) == S_FALSE) std::this_thread::yield();
  std::vector<UINT64> ticks(objects.stamps_used);
  for (size_t index = 0; index < ticks.size(); ++index) {
    while (context->GetData(objects.stamps[index].Get(), &ticks[index], sizeof(UINT64), 0) == S_FALSE) std::this_thread::yield();
  }
  for (const auto& span : objects.spans) {
    if (ticks[span.end] < ticks[span.begin]) return false;
    (*ms)[span.segment] += static_cast<double>(ticks[span.end] - ticks[span.begin]) * 1000.0 / static_cast<double>(data.Frequency);
  }
  return !data.Disjoint;
}

static json Spread(std::vector<double> values) {
  std::ranges::sort(values);
  if (values.empty()) return nullptr;
  return {{"median", values[values.size() / 2]}, {"min", values.front()}, {"max", values.back()}, {"n", values.size()}};
}

static bool Time(const Frame& frame, const std::vector<const json*>& suns, int set, int n, UINT width, UINT height, json* out, std::string* why) {
  std::vector<Arm> arms = {{.name = "A", .format = R11, .uav = false, .form = Form::PER_DRAW}, {.name = "B", .format = TWIN, .uav = true, .form = Form::PER_DRAW},
                           {.name = "C", .format = TWIN, .uav = true, .form = Form::COMPOSITE}, {.name = "D", .format = TWIN, .uav = false, .form = Form::PER_DRAW},
                           {.name = "E", .format = R11, .uav = true, .form = Form::PER_DRAW}};
  if (set == 2 && objects.direct) {
    arms.push_back({.name = "W", .format = R11, .uav = false, .form = Form::PER_DRAW, .direct = true});
  }
  arms.push_back({.name = "A2", .format = R11, .uav = false, .form = Form::PER_DRAW});
  std::vector<Light> lights(arms.size());
  for (size_t index = 0; index < arms.size(); ++index) {
    if (!MakeLight(arms[index], width, height, &lights[index])) {
      *why = std::format("arm {}: its light buffer was refused", arms[index].name);
      return false;
    }
  }
  std::vector<std::map<std::string, std::vector<double>>> samples(arms.size());
  const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  ComPtr<ID3D11Query> disjoint;
  device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf());
  for (int round = 0; round < n + 3; ++round) {
    for (size_t index = 0; index < arms.size(); ++index) {
      context->Begin(disjoint.Get());
      *why = RunArm(frame, suns, arms[index], set, true, lights[index]);
      context->End(disjoint.Get());
      if (!why->empty()) {
        *why = std::format("arm {}: {}", arms[index].name, *why);
        return false;
      }
      std::map<std::string, double> ms;
      if (!ReadSpans(disjoint.Get(), &ms) || round < 3) continue;
      for (const auto& [segment, value] : ms) samples[index][segment].push_back(value);
    }
  }
  for (size_t index = 0; index < arms.size(); ++index) {
    for (const auto& [segment, values] : samples[index]) (*out)["time_ms"][arms[index].name][segment] = Spread(values);
  }
  return true;
}

// K7: the game's AO draw with ours after it (today, the rays' AO on: ssao00 writes white, then the traced one goes over it), and ours alone.
static bool AmbientDraw(const Frame& frame, int n, json* out, std::string* why) {
  const json* event = FindEvent(frame, "ao.draw");
  if (event == nullptr) {
    *why = "no ao.draw";
    return false;
  }
  const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  const D3D11_QUERY_DESC pipeline_desc = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  ComPtr<ID3D11Query> disjoint;
  ComPtr<ID3D11Query> pipeline;
  device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf());
  device->CreateQuery(&pipeline_desc, pipeline.GetAddressOf());
  for (const bool pair : {true, false}) {
    std::vector<double> samples;
    double share = 0.0;
    for (int run = 0; run < n + 3; ++run) {
      objects.stamps_used = 0;
      objects.spans.clear();
      context->Begin(disjoint.Get());
      HostResources resources;
      if (*why = BindHost(frame, *event, &resources); !why->empty()) return false;
      D3D11_VIEWPORT viewport = {};
      UINT viewports = 1;
      context->RSGetViewports(&viewports, &viewport);
      const Copy* target = Find(frame, *event, "before", "ao.target");
      const auto traced = (target == nullptr) ? nullptr : ViewOf(frame, target);
      if (!traced) {
        *why = "ao.target: no copy to stand for the traced AO";
        return false;
      }
      const std::array<float, 4> constants = {1.f, 1.f, 1.f / viewport.Width, 1.f / viewport.Height};
      context->UpdateSubresource(objects.values.Get(), 0, nullptr, constants.data(), 0, 0);
      context->PSSetShader(objects.game_ao.Get(), nullptr, 0);
      context->PSSetConstantBuffers(13, 1, objects.injected.GetAddressOf());
      Start("ao");
      context->Begin(pipeline.Get());
      if (pair) {
        DrawGame((*event)["host"]["draw"]);
      }
      context->PSSetShaderResources(0, 1, traced.GetAddressOf());
      context->PSSetSamplers(0, 1, objects.linear_clamp.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, objects.values.GetAddressOf());
      FullScreen(objects.traced_ao.Get(), objects.red_only.Get(), static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height));
      context->End(pipeline.Get());
      Stop();
      context->End(disjoint.Get());
      D3D11_QUERY_DATA_PIPELINE_STATISTICS counted = {};
      while (context->GetData(pipeline.Get(), &counted, sizeof(counted), 0) == S_FALSE) std::this_thread::yield();
      share = static_cast<double>(counted.PSInvocations) / (double{viewport.Width} * viewport.Height);
      std::map<std::string, double> ms;
      if (ReadSpans(disjoint.Get(), &ms) && run >= 3) {
        samples.push_back(ms["ao"]);
      }
    }
    (*out)["ao"][pair ? "pair" : "alone"] = {{"invocations_a_pixel", share}, {"ms", Spread(samples)}};
  }
  context->ClearState();
  return true;
}

static bool Run(Frame* loaded, int n, const fs::path& out, const fs::path& composite, const fs::path& direct) {
  const Frame& frame = *loaded;
  std::vector<const json*> suns;
  for (const auto& event : frame.manifest["events"]) {
    if (event["name"] == "bounce.sun_draw") {
      suns.push_back(&event);
    }
  }
  json result = {{"frame", frame.folder.string()}, {"sun_draws", suns.size()}, {"n", n}, {"warp", warp_device}, {"settle", settle}, {"additive_draws", ADDITIVE_DRAWS},
                 {"read_draws", READ_DRAWS}, {"module", MODULE}};
  std::string why;
  if (suns.empty() || Value(*suns[0], "bounce.standard") == 0.0) {
    why = "no sun draw, or its first is not the standard one";
  } else {
    const Copy* light = Find(frame, *suns[0], "before", "bounce.light");
    const UINT width = light->desc["Width"];
    const UINT height = light->desc["Height"];
    if (light->desc["Format"].get<int>() != R11) {
      why = "the light buffer is not R11G11B10F";
    } else if (MakeObjects(width, height, composite, direct, &why)) {
      for (const int set : {1, 2}) {
        json& row = result["sets"][std::to_string(set)];
        if (!Judge(loaded, suns, set, width, height, &row, &why) || (n > 0 && !Time(frame, suns, set, n, width, height, &row, &why))) break;
        // The set's objects go before the next one's (set 2's at scale 1: ~2 GB of video memory for the three formats).
        module_objects.clear();
      }
      if (why.empty()) {
        AmbientDraw(frame, std::max(n, 1), &result, &why);
      }
    }
  }
  result["why"] = why;
  std::ofstream(out) << result.dump(1) << "\n";
  std::printf("arms %s: %s\n", frame.folder.filename().string().c_str(), why.empty() ? "done" : why.c_str());
  return why.empty();
}

}  // namespace arms
