// Bar 24 (tests.cpp includes this): the drawn Light Bounce's history follows what moves on its own (R-2965).
// The scene is drawn here at the game's place: a man (an upright cylinder .5 x 1.8 m, its normals level, stencil 0x21) on flat ground (0x01, or
// 0x11 as grass) seen 18 degrees from above, with his own motion as object_motion.hpp hands it over; the light comes from a stand-in for the
// trace (noise of spread .5 a texel, mean 1, one seed) through SetRayTracedTrace, so that what the resolve and the prepare make of it is known.
// 3840 x 2160, Quarter, 60 frames a second unless a row says otherwise. Rows (bars written before any number):
//  W1  nothing moves, every number exact (4096 x 2048, a plane on the near plane): light, count and prepared light the bytes of the same filter by the
//      camera's motion alone ("the build before": light_bounce_fast, light_bounce_resolve and the prepare without BOUNCE_OWN_MOTION);
//      Checkerboard with the real trace: its kept texels to the byte, the others within 1e-3. W1b: an ordinary camera: within 1e-3 on 99.9 %.
//  W2  the history is read within .02 render pixel of its place in doubles (the prepare .04) on 99.9 % of his inner texels: the resolve's by twelve
//      texels where all of them were his, else by four; the others' by four.
//  W3  foreign light: on him whole <= 1 %, each third <= 2 %; on the ground behind him each band <= 1 %, its lowest fifth at his feet <= 3 %.
//      W3m no noise: every texel .30 within 1e-3, and his long history alone, where only a part of its four
//      texels is his, on 95 % of him (the short one painted wide, else it would hide a sum that is not made whole); W3t one frame without the clamp: <= .01 on 99.9 %;
//      W3c the build before: whole >= 10 %, the front third >= 15 % (the control: else the scene shows nothing). W3g, W3r, W10: reported.
//  W3n a man no stencil names (an engine, a ship: whatever moves without a mark): his material is the ground's, and at his edge NVIDIA's mean normal is
//      his and the ground's, so that her rule itself takes some of the other's light. One frame's texels, his and those beside him, hold what
//      her rule gives in doubles, within .01, on 99 % of those that hold any of it or should (ForeignByTheRule). 64 frames of it: reported. (12-26: the
//      row asked for W3's shares on him, by a calculation without that mean: her own form fell 2 to 3 % on a third of him, one with his normal alone passed.)
//  W4  counts: his texels' = the frames since he came, the uncovered wall's = the frames since he left, on 99 %. (Seen from 18 degrees above he covers
//      no wall further than 6 m behind him.)
//  W5  ground at facing .04 to .12, the camera 5 m/s forward, tilting by half a texel a frame: count 20 (all it holds) on 99 % after 40 frames. (The history then
//      lies between two rows of texels, and below .08 both lie further than the limit of a surface seen at a right angle. Without the tilt a texel
//      finds its own old one whatever the limit: 0 % off with M93 too, 54 % with the tilt, by two calculations.)
//      W5s after 30 still frames one leap: the camera .4 m higher, .7 m on, turned, its view wider. The ground was seen flatter before, so its count
//      is as much shorter as NVIDIA's rule says, in doubles by the two cameras and the stored normal, within its rounding on 99 %.
//  W6  the kept surfaces: the G-buffer's world normal within 4e-3, the material exactly, also with a history of 0.
//  W7  a depth step of 5 % each second frame: plants, branches keep their history, solids and units do not; another material starts new.
//      W7b a step of .15 of the view's height: grass that moves 2 texels a frame loses its history, still grass keeps it.
//  W8  no views, a motion not known, one of another depth, the frame before not traced (no history in either arm: W14 d): the bytes of no motion at all.
//  W9  t60 to t64, t67 and t68, the targets and the depth buffer are the game's again, also with Directional Light Bounce and the Denoiser; with
//      "debug" the debug layer says nothing.
//  W11 the marks: a unit's, grass' and a branch's draw 0x20, 0x10, 0x30 for the history alone; none with the row off or paths under RR.
//  W17 the history is 25 / 60 of a second long, 5 to 60 frames, at most by 121 a second: 5, 8, 19, 25, 42, 50 frames at 10, 20, 45, 60, 100, 240 a second.
//  W12 a view half as large: its first frame reads the old picture at the same place, and counts on: seen from the last camera at the last view's
//      size nothing of it was flatter; nothing past its edge from the second on.
//  W13 after a resolved bounce one frame without Multi-Bounce. W14 a camera cut keeps nothing; the count goes on after it and after RR; c Checkerboard in the
//      first frame that keeps a history, behind frames without one: what it kept is there; d two frames that traced nothing: as a cut.
//  W19 the short history's textures stay while each frame keeps a history, and 120 drawn frames longer (Ray Reconstruction at Full); then they are gone, the
//      one march's mask's too, the frames go on without them, and the next one that keeps a history makes them again: its own trace alone, a count of 1.
//  W15 the prepare's Multi-Bounce and Checkerboard, both of one frame, in every scene of W2, W5, W7, W7b and W12, and at the border of two
//      materials: a painted history comes back as the four texels that count make it, or not at all, on 99 % of each scene's texels (of the
//      border's by themselves). The shader's faults, one in each of its callers: Callers().
//  W16 (bar 18) NVIDIA's NRD as the denoiser, a plane that moves half a texel, solid and unit columns, NRD's kept light 1 on the units and 0 on
//      the solids: Multi-Bounce gives the units 1 and the solids 0 within .01, also where the four texels lie on both, on 99 % of those.
//  W9n (bar 18) with "debug": NRD's frames leave no texture bound as an input that becomes an output (the debug layer's hazards).
//  W18 the memory: at each Open the textures before it have gone (FreeReleased), under 1.5 GB stay. At most 1.2 GB do: the program and the driver .5,
//      its scene .35, the numbers of one arm of W1 at Full .3. Without it seven to nine Opens' textures stood side by side in W1, up to 1.3 GB each: 8.6 to 10 GB.
//  T13 blades of grass thinner than a texel, the camera still under its jitter, the last bounce 1 everywhere, the sun draw black: Multi-Bounce
//      gives 1 within 1 / 64 on 99.9 % of the blades' texels in each of the jitter's 8 frames (12-24, 21:1x: it was 0 to .8 on a fifth of them).

namespace moving {

constexpr const char* MOVING_SHADERS = R"(
cbuffer now : register(b0) { float4 now[30]; }
cbuffer last : register(b1) { float4 last[30]; }
cbuffer pose : register(b2) {
  float4 what;     // x kind (0 the ground, 1 a plane facing the camera, 2 a ball round it), y the thing drawn, z columns, w how its motion is told
  float4 men[2];   // xy where he stands (x, z), zw the last frame's
  float4 there;    // x how many men, y the wall's z (0: none), z the plane's distance, w the ball's radius
                   // what.x 3: blades of grass (5) .9 cm wide, every 3 cm, half a metre high at z 0 on the ground, all normals upwards
  float4 flow;     // xy the plane's own motion in pixels; w 1: every motion points to the column z
  float4 jitters;  // in clip space: xy this frame's, zw the last one's
}
cbuffer lights : register(b3) {
  float4 light;    // x scale, y seed, z frame, w mode (0 noise, 1 none, 2 a checker of 0 and 1, 3 noise over his own light from back to front)
  float4 bases[2]; // each thing's
}
float3 ViewRay(float2 pixel) {
  const float3 ndc = float3(pixel * now[29].zw * float2(2.f, -2.f) + float2(-1.f, 1.f), 1.f);
  return float3(dot(ndc, now[17].xyw), dot(ndc, now[18].xyw), 1.f);
}
float3 WorldRay(float2 pixel) {
  const float3 ray = ViewRay(pixel);
  return float3(dot(ray, now[13].xyz), dot(ray, now[14].xyz), dot(ray, now[15].xyz));
}
bool Man(float2 centre, float3 ray, out float hit, out float3 normal) {
  const float2 from = now[0].xz - centre;
  const float along = dot(ray.xz, ray.xz);
  const float closest = -dot(from, ray.xz) / along;
  const float2 beside = from + closest * ray.xz;
  const float inside = 0.0625f - dot(beside, beside);
  hit = closest - sqrt(max(inside, 0.f) / along);
  const float2 side = from + hit * ray.xz;
  normal = float3(side.x, 0.f, side.y) * 4.f;
  if (inside < 0.f) return false;
  const float height = now[0].y + hit * ray.y;
  if (height > 1.8f) {
    hit = (1.8f - now[0].y) / ray.y;
    const float2 top = from + hit * ray.xz;
    normal = normalize(float3(-ray.x, 0.f, -ray.z));
    return hit > 0.f && dot(top, top) <= 0.0625f;
  }
  return height >= 0.f;
}
void ThingPs(float4 position : SV_Position, out float4 o0 : SV_Target0, out float2 o1 : SV_Target1, out float o2 : SV_Target2, out float depth : SV_Depth) {
  const float3 ray = WorldRay(position.xy);
  float nearest = 1e9f;
  float thing = 0.f;
  float3 normal = float3(0.f, 1.f, 0.f);
  float2 way = 0.f;
  if (what.x == 0.f || what.x == 3.f) {
    if (ray.y < 0.f) {
      nearest = -now[0].y / ray.y;
      thing = 1.f;
    }
    const float upright = -now[0].z / ray.z;
    const float2 blade = now[0].xy + upright * ray.xy;
    if (what.x == 3.f && blade.y >= 0.f && blade.y < 0.5f && frac(blade.x / 0.03f) < 0.3f) {
      nearest = upright;
      thing = 5.f;
    }
    const float wall = (there.y - now[0].z) / ray.z;
    if (there.y != 0.f && wall > 0.f && wall < nearest) {
      nearest = wall;
      thing = 4.f;
      normal = float3(0.f, 0.f, -1.f);
    }
    [unroll]
    for (uint index = 0u; index < 2u; ++index) {
      float hit;
      float3 side;
      if (float(index) < there.x && Man(men[index].xy, ray, hit, side) && hit < nearest) {
        nearest = hit;
        thing = 2.f + index;
        normal = side;
        way = men[index].xy - men[index].zw;
      }
    }
  } else {
    nearest = (what.x == 1.f) ? there.z : there.w / length(ray);
    normal = (what.x == 1.f) ? -float3(now[13].z, now[14].z, now[15].z) : -normalize(ray);
    thing = 5.f + floor(position.x * now[29].z * what.z);
  }
  if (thing != what.y) discard;
  const float3 world = now[0].xyz + nearest * ray - float3(way.x, 0.f, way.y);
  const float4 before = float4(world, 1.f);
  const float2 ndc = position.xy * now[29].zw * float2(2.f, -2.f) + float2(-1.f, 1.f);
  o0 = float4(normal * 0.5f + 0.5f, thing / 255.f);
  o1 = ((float2(dot(before, last[9]), dot(before, last[10])) / dot(before, last[12]) - jitters.zw) - (ndc - jitters.xy)) * float2(0.5f, -0.5f) * now[29].xy;
  if (what.x != 0.f) o1 = flow.xy;
  if (flow.w != 0.f) o1 = float2(flow.z - position.x, 0.f);
  depth = now[7].z + now[7].w / nearest;
  o2 = (what.w == 2.f) ? depth * 0.5f : depth * what.w;
}
Texture2D<float> t_depth : register(t0);
Texture2D<float4> t_normal : register(t1);
RWTexture2D<float4> u_light : register(u0);
RWTexture2D<float4> u_told : register(u1);  // the thing, how far beside the first man's middle and how high at his depth (metres), the view depth
uint3 Hash(uint3 v) {
  v = v * 1664525u + 1013904223u;
  v += v.yzx * v.zxy;
  v ^= v >> 16u;
  v += v.yzx * v.zxy;
  return v;
}
[numthreads(8, 8, 1)]
void LightCs(uint3 id : SV_DispatchThreadID) {
  const float2 pixel = float2(id.xy * (uint)light.x);
  float4 lit = 0.f;
  float4 told = 0.f;
  const float depth = t_depth.Load(int3(pixel, 0));
  if (all(pixel < now[29].xy) && depth != 1.f) {
    const uint thing = uint(t_normal.Load(int3(pixel, 0)).a * 255.f + 0.5f);
    const float z = now[7].w / (depth - now[7].z);
    const float3 ray = WorldRay(pixel + 0.5f);
    const float plane = (men[0].y - now[0].z) / ray.z;
    told = float4(thing, now[0].x + plane * ray.x - men[0].x, now[0].y + plane * ray.y, z);
    const float2 random = (Hash(uint3(id.xy, uint(light.z) * 64u + uint(light.y))).xy + 0.5f) / 4294967296.f;
    const float noise = exp(sqrt(-2.f * log(max(random.x, 1e-9f))) * cos(6.2831853f * random.y) * 0.4723807f - 0.1115718f);
    float value = bases[min(thing, 7u) >> 2][min(thing, 7u) & 3u];
    if (light.w == 3.f && thing == 2u) value = lerp(0.15f, 0.6f, saturate(told.y * 2.f + 0.5f));
    if (light.w == 0.f || light.w == 3.f) value *= noise;
    if (light.w == 2.f) value = (id.x + id.y) & 1u;
    lit = float4(value.xxx, length(ViewRay(pixel + 0.5f)) * z);
  }
  u_light[id.xy] = lit;
  u_told[id.xy] = told;
}
)";

using Row = std::array<double, 4>;
struct Eye {
  std::array<double, 3> place = {};
  double pitch = 0.;  // down
  double yaw = 0.;
  std::array<double, 2> jitter = {};  // render pixels, x right, y down
  // N\bmfo's model: 2600 pixels a metre at 1 m.
  double across = 2600. / 1920.;
  double up = 2600. / 1080.;
  double near_plane = 0.5;
  UINT width = 3840;
  UINT height = 2160;

  std::array<Row, 30> Constants() const {
    const Row right = {std::cos(yaw), 0., -std::sin(yaw)};
    const Row above = {std::sin(yaw) * std::sin(pitch), std::cos(pitch), std::cos(yaw) * std::sin(pitch)};
    const Row ahead = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const std::array<double, 2> clip = {2. * jitter[0] / width, -2. * jitter[1] / height};
    const double far_plane = near_plane * 16384.;
    const double a = far_plane / (far_plane - near_plane);
    const double b = -near_plane * a;
    std::array<Row, 30> rows = {};
    rows[0] = {place[0], place[1], place[2]};
    const std::array<Row, 3> axes = {right, above, ahead};
    for (size_t row = 0; row < 3; ++row) {
      rows[1 + row] = {axes[row][0], axes[row][1], axes[row][2], -(axes[row][0] * place[0] + axes[row][1] * place[1] + axes[row][2] * place[2])};
      rows[13 + row] = {right[row], above[row], ahead[row], place[row]};
    }
    rows[4][3] = rows[16][3] = 1.;
    rows[5] = {across, 0., clip[0], 0.};
    rows[6] = {0., up, clip[1], 0.};
    rows[7] = {0., 0., a, b};
    rows[8] = {0., 0., 1., 0.};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        for (size_t inner = 0; inner < 4; ++inner) rows[9 + row][column] += rows[5 + row][inner] * rows[1 + inner][column];
      }
    }
    rows[17] = {1. / across, 0., 0., -clip[0] / across};
    rows[18] = {0., 1. / up, 0., -clip[1] / up};
    rows[19] = {0., 0., 0., 1.};
    rows[20] = {0., 0., 1. / b, -a / b};
    rows[29] = {static_cast<double>(width), static_cast<double>(height), 1. / width, 1. / height};
    return rows;
  }
};
std::array<float, 120> Floats(const std::array<Row, 30>& rows) {
  std::array<float, 120> values = {};
  for (size_t index = 0; index < values.size(); ++index) values[index] = static_cast<float>(rows[index / 4][index % 4]);
  return values;
}

enum Light { NOISE, PLAIN, CHECKER, GRADIENT };
constexpr float NO_MOTION = 0.f;  // his motion's word: none, else known (1), not known (-1), of another depth (2)

struct Shot {
  Eye eye;
  int kind = 0;
  std::vector<std::pair<int, uint8_t>> things;  // 1 the ground, 2 and 3 the men, 4 the wall, 5 on the plane's or the ball's columns: their stencil
  std::array<std::array<double, 2>, 2> men = {};
  int men_there = 0;
  double wall = 0.;
  double distance = 0.;
  std::array<float, 4> flow = {};
  float word = 1.f;
  std::array<float, 8> bases = {.3f, .3f, .3f, .3f, .3f, .3f, .3f, .3f};
  Light light = NOISE;
  float seed = 1.f;
  float history = module::HISTORY_SHARE;
  float bounces = 0.f;
  float checkerboard = 0.f;
  bool traced = false;  // the module's own trace, not the stand-in
  float sun = 0.f;      // what the game's sun draw leaves
  bool cut = false;
  bool views = true;    // false: OwnMotion without its views
};

struct Rig {
  Scene scene;
  Texture light;
  Texture sun;
  Texture stand_in;
  Texture told;
  std::array<std::array<Texture, 2>, 2> motions;  // the drawn motion and its depth, one frame's and the next one's
  ComPtr<ID3D11DepthStencilView> writes;
  std::map<uint8_t, ComPtr<ID3D11DepthStencilState>> stencils;
  ComPtr<ID3D11PixelShader> thing;
  ComPtr<ID3D11ComputeShader> lit;
  std::array<std::array<ComPtr<ID3D11PixelShader>, 4>, 2> before;  // the prepare, the resolve, the trace, the short history of the build before; Directional's
  UINT width = 0;
  UINT height = 0;
  bool stencilled = true;
  bool old = false;  // the build before draws
  size_t frame = 0;  // of this Open; the noise's
  Shot last;
  twattila::frame_history::OwnMotion handed;
} rig;

// The one march (bar 25): Share as the add-on asks it every present, TraceBefore at the sun draw's own bindings, as ao_at_sun.hpp calls it.
struct {
  bool on = false;
  float resolution = 3.f;      // the ambient occlusion's row
  bool left_out = false;       // no TraceBefore
  std::optional<float> noise;  // LightBounceConstants::frame
  bool given = false;          // its trace hands on the stand-in's light, every direction open
  float backface = 0.f;        // Back-Face Rejection
  Texture open;
} march;
// The march's trace with `given`, and a planted fault's build in the place of one of the module's own (Callers): what Open puts there.
ComPtr<ID3D11PixelShader> given_trace;
struct {
  ComPtr<ID3D11PixelShader> module::DeviceObjects::* place = nullptr;
  ComPtr<ID3D11PixelShader> shader;
} planted;

ID3D11Texture2D* stand_in = nullptr;
bool StandIn(ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* traced, bool, bool* held, const twattila::torch_pair::SunDraw&) {
  native->CopyResource(traced, stand_in);
  *held = false;
  return true;
}
twattila::frame_history::OwnMotion Handed(ID3D11DeviceContext*, ID3D11Buffer*) { return rig.handed; }

// D3D11 keeps what was let go of until a Flush, the driver until the card has passed its last use; then it gives the memory back on a thread
// of its own: until little more is left than stays (W18), at most 2 s.
void FreeReleased() {
  context->ClearState();  // the last draw's views and targets hold their textures; Show binds all it needs
  const D3D11_QUERY_DESC desc = {D3D11_QUERY_EVENT, 0};
  ComPtr<ID3D11Query> passed;
  Need(SUCCEEDED(device->CreateQuery(&desc, &passed)), "an event query");
  const ULONGLONG end = GetTickCount64() + 2000;
  do {
    context->End(passed.Get());
    context->Flush();
    while (context->GetData(passed.Get(), nullptr, 0, 0) == S_FALSE) SwitchToThread();
  } while (tw_test::PrivateGb(false) > 1.2 && GetTickCount64() < end && (Sleep(1), true));
}
double stays = 0.;  // GB, the most of all Opens
constexpr double MOST_STAYS = 1.5;
void MemoryBar() {
  Bar(24, stays < MOST_STAYS, Text("W18: %.2f GB of memory stay at most when a row's textures go, %.2f GB are the most the rows took", stays, tw_test::PrivateGb(true)));
}

// New histories at this size; the scene's textures stay where they fit.
void Open(UINT width, UINT height, UINT scale, bool directional = false, bool stencilled = true, bool old = false) {
  rig.stand_in = {};
  rig.told = {};
  module::DropRun();
  module::runtime.objects = {};
  FreeReleased();
  stays = std::max(stays, tw_test::PrivateGb(false));
  if (stays >= MOST_STAYS) {
    MemoryBar();
    std::exit(1);  // before it fills the card
  }
  if (!rig.thing) {
    rig.thing = Pixel(MOVING_SHADERS, "ThingPs");
    const auto code = Compile(MOVING_SHADERS, "LightCs", "cs_5_0");
    Need(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &rig.lit)), "LightCs");
  }
  auto& scene = rig.scene;
  if (rig.width != width || rig.height != height || rig.stencilled != stencilled || !rig.light.texture) {
    scene = {.width = width, .height = height};
    scene.gbuffer[0] = Make(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS);
    for (size_t channel = 1; channel < 3; ++channel) {
      scene.gbuffer[channel] = Make(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, ALL_BINDS);
      constexpr Float4 WHITE = {1.f, 1.f, 1.f, 0.f};
      context->ClearRenderTargetView(scene.gbuffer[channel].rtv.Get(), WHITE.data());
    }
    scene.depth = Make(width, height, stencilled ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {stencilled ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_D32_FLOAT, D3D11_DSV_DIMENSION_TEXTURE2D, 0, {{0}}};
    Need(SUCCEEDED(device->CreateDepthStencilView(scene.depth.texture.Get(), &dsv, rig.writes.ReleaseAndGetAddressOf())), "the depth target");
    dsv.Flags = D3D11_DSV_READ_ONLY_DEPTH;
    Need(SUCCEEDED(device->CreateDepthStencilView(scene.depth.texture.Get(), &dsv, &scene.dsv)), "the depth view");
    const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = stencilled ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS : DXGI_FORMAT_R32_FLOAT,
                                                 .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    Need(SUCCEEDED(device->CreateShaderResourceView(scene.depth.texture.Get(), &srv, &scene.depth_view)), "the depth channel");
    constexpr std::array<float, 4> NOTHING = {0.f, 0.f, 0.f, 1.f};
    scene.pattern_black = Make(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, NOTHING.data(), 16);
    rig.sun = Make(width, height, DXGI_FORMAT_R11G11B10_FLOAT, ALL_BINDS);
    scene.pattern = rig.sun;
    rig.light = Make(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
    for (auto& motion : rig.motions) {
      motion = {Make(width, height, DXGI_FORMAT_R16G16_FLOAT, ALL_BINDS), Make(width, height, DXGI_FORMAT_R32_FLOAT, ALL_BINDS)};
    }
  }
  rig.width = width;
  rig.height = height;
  twattila::frame_history::render_width = width;
  twattila::frame_history::render_height = height;
  rig.stencilled = stencilled;
  rig.old = old;
  rig.frame = 0;
  scene.scale = scale;
  scene.directional = directional;
  const UINT texels_x = (width + scale - 1) / scale;
  const UINT texels_y = (height + scale - 1) / scale;
  rig.stand_in = Make(texels_x, texels_y, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  rig.told = Make(texels_x, texels_y, DXGI_FORMAT_R32G32B32A32_FLOAT, ALL_BINDS);
  stand_in = rig.stand_in.texture.Get();
  twattila::material_id::state = {};
  auto& runtime = module::runtime;
  runtime.shares = false;  // the last row's march: Show asks again
  runtime.shares = false;  // the last row's march: Show asks again
  runtime.display_width = width;
  runtime.display_height = height;
  runtime.directional = directional;
  runtime.denoise = false;
  runtime.history_share = module::HISTORY_SHARE;  // not by the test's own frame rate
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, ALL_BINDS, 0, 0};
  Need(module::Prepare(context.Get(), device.Get(), desc, DXGI_FORMAT_R16G16B16A16_FLOAT, scale, directional, {}, (march.on ? module::Form::SHARED : module::Form::BOUNCE)),
       "the module's objects");
  if (march.given) {
    if (!given_trace) {
      given_trace = Pixel("Texture2D<float4> given : register(t20);\nvoid main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float o2 : SV_Target2,"
                          " out float o3 : SV_Target3) {\n  o0 = given.Load(int3(v0.xy, 0));\n  o1 = 0.f;\n  o2 = 0.f;\n  o3 = 1.f;\n}\n", "main");
    }
    runtime.objects.trace_open = given_trace;
  }
  if (planted.place != nullptr) runtime.objects.*planted.place = planted.shader;
  if (!old) return;
  auto& shaders_before = rig.before[directional ? 1 : 0];
  if (!shaders_before[0]) {
    const std::string sh = (directional ? "_sh" : "");
    shaders_before = {Pixel(("#include \"light_bounce_prepare" + (directional ? sh : std::string("_models")) + ".ps_5_0.hlsl\"\n").c_str(), "main"),
                      Pixel(("#define LIGHT_BOUNCE_SHORT_HISTORY\n#include \"light_bounce_resolve" + sh + ".ps_5_0.hlsl\"\n").c_str(), "main"),
                      Pixel(("#define LIGHT_BOUNCE_SCREEN_REACH\n#define BOUNCE_SKY_DEPTH 1.f\n#include \"light_bounce_trace" + sh + ".ps_5_0.hlsl\"\n").c_str(), "main"),
                      Pixel(("#include \"light_bounce_fast" + sh + ".ps_5_0.hlsl\"\n").c_str(), "main")};
  }
  runtime.objects.prepare = shaders_before[0];
  runtime.objects.resolve = shaders_before[1];
  runtime.objects.trace = shaders_before[2];
  runtime.objects.fast = shaders_before[3];
}

// One frame: the scene, the stand-in's light, the game's first standard sun draw with the module behind it.
void Show(const Shot& shot, const std::function<void()>& at_the_draw = {}) {
  auto& runtime = module::runtime;
  auto& scene = rig.scene;
  const Shot& last = (rig.frame == 0 ? shot : rig.last);
  const auto now_values = Floats(shot.eye.Constants());
  const auto last_values = Floats(last.eye.Constants());
  const auto now = Constants(now_values.data(), sizeof(now_values));
  const auto before = Constants(last_values.data(), sizeof(last_values));
  scene.camera = now;
  scene.view_width = shot.eye.width;
  scene.view_height = shot.eye.height;
  twattila::frame_history::render_width = scene.view_width;
  twattila::frame_history::render_height = scene.view_height;
  const std::array<float, 4> jitters = {static_cast<float>(2. * shot.eye.jitter[0] / shot.eye.width), static_cast<float>(-2. * shot.eye.jitter[1] / shot.eye.height),
                                        static_cast<float>(2. * last.eye.jitter[0] / last.eye.width), static_cast<float>(-2. * last.eye.jitter[1] / last.eye.height)};
  auto& motion = rig.motions[rig.frame & 1];

  context->ClearState();
  constexpr Float4 LEVEL = {0.5f, 0.5f, 0.5f, 0.f};
  constexpr Float4 NONE = {};
  context->ClearRenderTargetView(scene.gbuffer[0].rtv.Get(), LEVEL.data());
  context->ClearRenderTargetView(motion[0].rtv.Get(), NONE.data());
  context->ClearRenderTargetView(motion[1].rtv.Get(), NONE.data());
  context->ClearDepthStencilView(rig.writes.Get(), D3D11_CLEAR_DEPTH | (rig.stencilled ? D3D11_CLEAR_STENCIL : 0u), 1.f, 1);
  const Float4 sun = {shot.sun, shot.sun, shot.sun, 1.f};
  context->ClearRenderTargetView(rig.sun.rtv.Get(), sun.data());
  const D3D11_VIEWPORT view = {0.f, 0.f, static_cast<float>(shot.eye.width), static_cast<float>(shot.eye.height), 0.f, 1.f};
  for (const auto& [thing, stencil] : shot.things) {
    // Only what moves on its own has a motion.
    const float word = ((thing == 2 || thing == 3 || shot.flow != std::array<float, 4>{}) ? shot.word : NO_MOTION);
    std::array<Float4, 6> pose = {Float4{static_cast<float>(shot.kind), static_cast<float>(thing), static_cast<float>(shot.things.size()), word}};
    for (size_t man = 0; man < 2; ++man) {
      pose[1 + man] = {static_cast<float>(shot.men[man][0]), static_cast<float>(shot.men[man][1]), static_cast<float>(last.men[man][0]), static_cast<float>(last.men[man][1])};
    }
    pose[3] = {static_cast<float>(shot.men_there), static_cast<float>(shot.wall), static_cast<float>(shot.distance), static_cast<float>(shot.distance)};
    pose[4] = shot.flow;
    pose[5] = jitters;
    const auto posed = Constants(pose.data(), sizeof(pose));
    auto& state = rig.stencils[stencil];
    if (!state) {
      D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS,
                                       .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
      desc.FrontFace = {D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
      desc.BackFace = desc.FrontFace;
      Need(SUCCEEDED(device->CreateDepthStencilState(&desc, &state)), "a thing's stencil");
    }
    const std::array<ID3D11RenderTargetView*, 3> targets = {scene.gbuffer[0].rtv.Get(), motion[0].rtv.Get(), motion[1].rtv.Get()};
    const std::array<ID3D11Buffer*, 3> constants = {now.Get(), before.Get(), posed.Get()};
    context->RSSetViewports(1, &view);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shaders.full_screen.Get(), nullptr, 0);
    context->PSSetShader(rig.thing.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 3, constants.data());
    context->OMSetDepthStencilState(state.Get(), stencil);
    context->OMSetRenderTargets(3, targets.data(), rig.writes.Get());
    context->Draw(3, 0);
    context->ClearState();
    if (thing != shot.things.back().first) continue;

    const std::array<Float4, 3> lights = {Float4{static_cast<float>(scene.scale), shot.seed, static_cast<float>(rig.frame), static_cast<float>(shot.light)},
                                          Float4{shot.bases[0], shot.bases[1], shot.bases[2], shot.bases[3]}, Float4{shot.bases[4], shot.bases[5], shot.bases[6], shot.bases[7]}};
    const auto lit = Constants(lights.data(), sizeof(lights));
    const std::array<ID3D11Buffer*, 4> all = {now.Get(), before.Get(), posed.Get(), lit.Get()};
    const std::array<ID3D11ShaderResourceView*, 2> inputs = {scene.depth_view.Get(), scene.gbuffer[0].srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 2> outputs = {rig.stand_in.uav.Get(), rig.told.uav.Get()};
    context->CSSetConstantBuffers(0, 4, all.data());
    context->CSSetShaderResources(0, 2, inputs.data());
    context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
    context->CSSetShader(rig.lit.Get(), nullptr, 0);
    context->Dispatch((((rig.width + scene.scale - 1) / scene.scale) + 7) / 8, (((rig.height + scene.scale - 1) / scene.scale) + 7) / 8, 1);
    context->ClearState();
  }

  rig.handed = {};
  if (shot.views) rig.handed.views = {nullptr, motion[0].srv, motion[1].srv};
  rig.handed.jitter_change = {jitters[2] - jitters[0], jitters[3] - jitters[1]};
  ++runtime.frame;
  // As Update asks for it every frame.
  runtime.settings = {.strength = 1.f, .radius = 3.f, .thickness = 0.1f, .steps = 4.f, .slices = 1.f, .scale = static_cast<float>(scene.scale), .history = shot.history,
                      .frame = static_cast<float>(rig.frame % 64), .bounces = shot.bounces, .checkerboard = shot.checkerboard, .units_per_metre = 1.f};
  if (march.on) {
    runtime.sliders = {.strength = 1.f, .temporal = (shot.history > 0.f ? 1.f : 0.f)};
    bounce::Share(true, {.resolution = march.resolution, .strength = 1.f});
    if (march.noise) runtime.settings.frame = *march.noise;
    runtime.settings.backface = march.backface;
    if (!march.open.texture || rig.frame == 0) march.open = Make(rig.width, rig.height, DXGI_FORMAT_R16_FLOAT, ALL_BINDS);
  }
  before_sun_draw = [](const bounce::SunDraw& draw) {
    if (!march.on || march.left_out) return;
    ID3D11ShaderResourceView* const given = (march.given ? rig.stand_in.srv.Get() : nullptr);
    if (given != nullptr) context->PSSetShaderResources(20, 1, &given);  // stays for a second march behind the draw (a cut, a first frame)
    bounce::TraceBefore(context.Get(), draw, march.open.rtv.Get());
  };
  twattila::camera_cut::frame_cut.store(shot.cut);
  module::ray_traced_trace.store(shot.traced ? nullptr : &StandIn);
  SetForm(&rig.light, module::FORM_PER_DRAW);
  SetFrame(scene, rig.light);
  Sun draw = ALL;
  draw.standard = true;
  draw.black = !(shot.sun > 0.f);
  if (at_the_draw) at_the_draw();
  DrawSun(scene, rig.light, draw);
  // Without it a row of the one march judges today's two and says nothing about it.
  Need(!march.on || march.left_out || module::one_mask == 0 || module::one_mask == 3 || runtime.objects.before_frame == runtime.frame, "the one march before the sun draw");
  twattila::camera_cut::frame_cut.store(false);
  before_sun_draw = {};
  rig.last = shot;
  ++rig.frame;
}

UINT TexelsAcross() { return (rig.width + rig.scene.scale - 1) / rig.scene.scale; }
std::vector<Float4> Told() { return Read<Float4>(rig.told.texture.Get()); }
std::vector<Half4> History() { return Read<Half4>(module::runtime.objects.history[module::runtime.objects.history_index].texture.Get()); }
std::vector<uint32_t> Surfaces() { return Read<uint32_t>(module::runtime.objects.history_surfaces[module::runtime.objects.history_index].texture.Get()); }
std::vector<uint32_t> PreparedWords() { return Read<uint32_t>(module::runtime.objects.prepared_light.texture.Get()); }
std::vector<uint16_t> CountWords() {
  const auto fast = Read<Half4>(module::runtime.objects.fast_kept.texture.Get());
  std::vector<uint16_t> counts(fast.size());
  std::ranges::transform(fast, counts.begin(), [](const Half4& texel) { return texel[3]; });
  return counts;
}
std::array<float, 3> Colour(uint32_t word) {
  const packed::XMFLOAT3PK stored(word);
  DirectX::XMFLOAT3A colour;
  DirectX::XMStoreFloat3A(&colour, packed::XMLoadFloat3PK(&stored));
  return {colour.x, colour.y, colour.z};
}
// The last history's light written by hand, its distances kept. The short one's from -3 to 3 in all colours, in blocks of 2 x 2 texels: read, where
// nothing is below 0, no value of the long one is cut on his inner texels; where two things meet some are. `grey`: from -grey to grey, the three colours
// alike. With a grey `light` the box's two axes of colour are 0 as the light's own, and only the luminance has to fit.
void Paint(const std::function<std::array<float, 3>(UINT x, UINT y)>& light, float count = 0.f, float grey = 0.f) {
  auto& objects = module::runtime.objects;
  auto texels = History();
  const UINT across = TexelsAcross();
  Need(texels.size() == size_t{across} * ((rig.height + rig.scene.scale - 1) / rig.scene.scale), "a history of the test's size");
  for (size_t index = 0; index < texels.size(); ++index) {
    const auto value = light(static_cast<UINT>(index % across), static_cast<UINT>(index / across));
    for (size_t channel = 0; channel < 3; ++channel) texels[index][channel] = packed::XMConvertFloatToHalf(value[channel]);
  }
  context->UpdateSubresource(objects.history[objects.history_index].texture.Get(), 0, nullptr, texels.data(), across * 8, 0);
  if (!objects.fast_kept.texture) return;  // no frame has kept a history yet
  auto fast = Read<Half4>(objects.fast_kept.texture.Get());
  for (size_t index = 0; index < fast.size(); ++index) {
    const std::array<size_t, 2> block = {(index % across) / 2, (index / across) / 2};
    fast[index][0] = packed::XMConvertFloatToHalf((block[0] & 1) != 0 ? 3.f : -3.f);
    fast[index][1] = packed::XMConvertFloatToHalf((block[1] & 1) != 0 ? 3.f : -3.f);
    fast[index][2] = packed::XMConvertFloatToHalf(((block[0] + block[1]) & 1) != 0 ? 3.f : -3.f);
    if (grey > 0.f) std::fill_n(fast[index].begin(), 3, packed::XMConvertFloatToHalf(((block[0] + block[1]) & 1) != 0 ? grey : -grey));
    if (count > 0.f) fast[index][3] = packed::XMConvertFloatToHalf(count);
  }
  context->UpdateSubresource(objects.fast_kept.texture.Get(), 0, nullptr, fast.data(), across * 8, 0);
}
// What light_bounce_short_history.hlsli's ShortHistoryLight reads at `place`, in texels, of a history of `value`: by Catmull-Rom of the twelve texels
// around it if they are all of that surface (`whole`), else by its four; never below 0.
double Filtered(const std::array<double, 2>& place, bool whole, const std::function<double(int64_t x, int64_t y)>& value) {
  std::array<std::array<double, 4>, 2> shares = {};
  for (size_t axis = 0; axis < 2; ++axis) {
    const double t = place[axis] - std::floor(place[axis]);
    shares[axis] = whole ? std::array<double, 4>{(-t + 2. * t * t - t * t * t) / 2., (2. - 5. * t * t + 3. * t * t * t) / 2., (t + 4. * t * t - 3. * t * t * t) / 2., (t * t * t - t * t) / 2.}
                         : std::array<double, 4>{0., 1. - t, t, 0.};
  }
  double sum = 0.;
  double weights = 0.;
  for (int64_t row = 0; row < 4; ++row) {
    for (int64_t column = 0; column < 4; ++column) {
      if (row % 3 == 0 && column % 3 == 0) continue;
      const double weight = shares[0][column] * shares[1][row];
      sum += weight * value(static_cast<int64_t>(std::floor(place[0])) + column - 1, static_cast<int64_t>(std::floor(place[1])) + row - 1);
      weights += weight;
    }
  }
  return std::max(sum / weights, 0.);
}
// The texels of `thing` whose neighbours up to `reach` away are of it too.
std::vector<uint8_t> Inner(const std::vector<Float4>& told, float thing, int reach) {
  const int across = static_cast<int>(TexelsAcross());
  const int down = static_cast<int>(told.size()) / across;
  std::vector<uint8_t> inner(told.size(), 0);
  for (int y = reach; y < down - reach; ++y) {
    for (int x = reach; x < across - reach; ++x) {
      bool all = true;
      for (int row = -reach; row <= reach && all; ++row) {
        for (int column = -reach; column <= reach && all; ++column) all = told[(size_t(y + row) * across) + x + column][0] == thing;
      }
      inner[(size_t(y) * across) + x] = all ? 1 : 0;
    }
  }
  return inner;
}

double Halton(size_t index, size_t base) {
  double value = 0.;
  for (double share = 1. / base; index > 0; index /= base, share /= base) value += share * (index % base);
  return value;
}
std::array<double, 2> Jitter(size_t frame) { return {Halton((frame % 8) + 1, 2) - 0.5, Halton((frame % 8) + 1, 3) - 0.5}; }

constexpr double DOWN = 18. * 3.14159265358979 / 180.;
// A man in the picture's middle at frame `middle`, `metres` away, walking to the right.
Shot Walk(size_t frame, double metres, double speed, bool jitter, bool grass, size_t middle = 48) {
  Shot shot;
  shot.eye.pitch = DOWN;
  shot.eye.place = {0., 0.9 + metres * std::sin(DOWN), -metres * std::cos(DOWN)};
  if (jitter) shot.eye.jitter = Jitter(frame);
  shot.things = {{1, static_cast<uint8_t>(grass ? 0x11 : 0x01)}, {2, uint8_t{0x21}}};
  shot.men[0] = {speed * (static_cast<double>(frame) - static_cast<double>(middle)) / 60., 0.};
  shot.men_there = 1;
  return shot;
}

// ---- W3 ----
struct Bands {
  std::array<double, 9> light = {};  // him whole, back, middle, front; behind him to .1, .25, .5, 1 m; the lowest fifth of the first
  std::array<double, 9> texels = {};
};
Bands Banded(const std::vector<Shot>& shots) {
  Bands bands;
  for (size_t frame = 0; frame < shots.size(); ++frame) {
    Show(shots[frame]);
    if (frame + 32 < shots.size()) continue;
    const auto told = Told();
    const auto shown = History();
    const auto add = [&](size_t band, float light) {
      bands.light[band] += light;
      bands.texels[band] += 1.;
    };
    for (size_t index = 0; index < told.size(); ++index) {
      const float side = told[index][1];
      const float light = Un(shown[index][0]);
      if (told[index][0] == 2.f) {
        add(0, light);
        add(side < -0.25f / 3.f ? 1 : (side < 0.25f / 3.f ? 2 : 3), light);
      } else if (told[index][0] == 1.f && side <= -0.25f && side >= -1.25f && told[index][2] >= 0.f && told[index][2] <= 1.8f) {
        const float behind = -0.25f - side;
        add(behind < 0.1f ? 4 : (behind < 0.25f ? 5 : (behind < 0.5f ? 6 : 7)), light);
        if (behind < 0.1f && told[index][2] <= 0.36f) add(8, light);
      }
    }
  }
  for (size_t band = 0; band < bands.light.size(); ++band) bands.light[band] /= std::max(bands.texels[band], 1.);
  return bands;
}
std::array<double, 9> ForeignShares(double metres, double speed, bool jitter, bool grass, bool stencilled, bool old) {
  std::array<Bands, 3> runs;
  for (size_t run = 0; run < runs.size(); ++run) {
    Open(3840, 2160, 4, false, stencilled, old);
    std::vector<Shot> shots;
    for (size_t frame = 0; frame < 64; ++frame) {
      shots.push_back(Walk(frame, metres, speed, jitter, grass));
      if (run == 1) shots.back().bases[1] = 0.6f;
      if (run == 2) shots.back().bases[2] = 0.6f;
    }
    runs[run] = Banded(shots);
  }
  std::array<double, 9> shares;
  for (size_t band = 0; band < shares.size(); ++band) shares[band] = (runs[band < 4 ? 1 : 2].light[band] - runs[0].light[band]) / 0.3;
  return shares;
}
constexpr std::array<double, 9> LIMITS = {.01, .02, .02, .02, .01, .01, .01, .01, .03};
// W3's middle cells with the one march's own bindings and passes (bar 25).
void ForeignLightOfTheMarch() {
  module::one_mask = 2;
  march = {.on = true, .given = true};
  size_t over = 0;
  for (const bool grass : {false, true}) {
    const auto shares = ForeignShares(30., 3., true, grass, true, false);
    std::printf("  W3o 3.0 m/s 30 m jitter 1 grass %d: him %.4f (%.4f %.4f %.4f) behind %.4f %.4f %.4f %.4f feet %.4f\n", grass, shares[0], shares[1], shares[2], shares[3], shares[4], shares[5],
                shares[6], shares[7], shares[8]);
    for (size_t band = 0; band < shares.size(); ++band) over += std::abs(shares[band]) <= LIMITS[band] ? 0 : 1;
  }
  Bar(25, over == 0, Text("W3o: the one march: foreign light over W3's limits in %zu bands of 2 cells", over));
  march = {};
  module::one_mask = 0;
}
void ForeignLight(bool quick) {
  struct Arm {
    const char* name;
    bool old;
  };
  for (const Arm& arm : {Arm{"W3", false}, Arm{"W3c", true}}) {
    size_t over = 0;
    size_t cells = 0;
    std::array<double, 9> worst = {};
    std::array<double, 9> least = {9., 9., 9., 9., 9., 9., 9., 9., 9.};
    for (const double speed : {1.5, 3., 8.}) {
      for (const double metres : {12., 30.}) {
        for (const bool jitter : {false, true}) {
          for (const bool grass : {false, true}) {
            if (arm.old && metres != 30.) continue;
            if (quick && (arm.old || metres != 30. || speed != 3. || !jitter)) continue;
            const auto shares = ForeignShares(metres, speed, jitter, grass, true, arm.old);
            std::printf("  %s %.1f m/s %.0f m jitter %d grass %d: him %.4f (%.4f %.4f %.4f) behind %.4f %.4f %.4f %.4f feet %.4f\n", arm.name, speed, metres, jitter, grass,
                        shares[0], shares[1], shares[2], shares[3], shares[4], shares[5], shares[6], shares[7], shares[8]);
            bool good = true;
            for (size_t band = 0; band < shares.size(); ++band) {
              good = good && std::abs(shares[band]) <= LIMITS[band];
              worst[band] = std::max(worst[band], std::abs(shares[band]));
              least[band] = std::min(least[band], shares[band]);
            }
            if (arm.old) good = shares[0] >= .10 && shares[3] >= .15;
            over += good ? 0 : 1;
            ++cells;
          }
        }
      }
    }
    if (cells == 0) continue;
    Bar(24, over == 0, arm.old ? Text("W3c: the build before, %zu of %zu cells under the control's share (least: him %.3f, front third %.3f)", over, cells, least[0], least[3])
                               : Text("%s: foreign light over its limit in %zu of %zu cells (worst: him %.4f, a third %.4f, behind him %.4f, at his feet %.4f)", arm.name, over, cells,
                                      worst[0], std::max({worst[1], worst[2], worst[3]}), std::max({worst[4], worst[5], worst[6], worst[7]}), worst[8]));
  }

  size_t off = 0;
  size_t all = 0;
  for (const double speed : {1.5, 8.}) {
    for (const bool grass : {false, true}) {
      Open(3840, 2160, 4);
      for (size_t frame = 0; frame < 64; ++frame) {
        Shot shot = Walk(frame, 30., speed, true, grass);
        shot.light = PLAIN;
        Show(shot);
      }
      const auto told = Told();
      const auto shown = History();
      for (size_t index = 0; index < told.size(); ++index) {
        if (told[index][0] == 0.f) continue;
        ++all;
        off += std::abs(Un(shown[index][0]) - 0.3f) > 1e-3f ? 1 : 0;
      }
    }
  }
  Bar(24, all > 1000000 && off == 0, Text("W3m: %zu of %zu texels off .30 without noise", off, all));

  Open(3840, 2160, 4);
  for (size_t frame = 0; frame < 9; ++frame) {
    if (frame == 8) Paint([](UINT, UINT) { return std::array<float, 3>{0.3f, 0.3f, 0.3f}; }, 32.f);
    Shot shot = Walk(frame, 30., 8., true, false, 4);
    shot.light = PLAIN;
    Show(shot);
  }
  const auto his = Told();
  const auto by_the_long_one = History();
  size_t his_off = 0;
  size_t his_all = 0;
  for (size_t index = 0; index < his.size(); ++index) {
    if (his[index][0] != 2.f) continue;
    ++his_all;
    his_off += std::abs(Un(by_the_long_one[index][0]) - 0.3f) > 1e-3f ? 1 : 0;
  }
  Bar(24, his_all > 300 && his_off * 20 <= his_all, Text("W3m: %zu of his %zu texels off .30 by the long history alone", his_off, his_all));

  // One frame without the clamp: the history (his, all others', 1).
  std::array<size_t, 2> foreign = {};
  std::array<size_t, 2> judged = {};
  size_t strangers = 0;
  for (const bool checkerboard : {false, true}) {
    for (const bool grass : {false, true}) {
      Open(3840, 2160, 4);
      for (size_t frame = 0; frame < 3; ++frame) Show(Walk(frame, 30., 8., true, grass, 2));
      const auto before = Told();
      const UINT across = TexelsAcross();
      Paint([&](UINT x, UINT y) {
        const bool his = before[(size_t{y} * across) + x][0] == 2.f;
        return std::array<float, 3>{his ? 1.f : 0.f, his ? 0.f : 1.f, 1.f};
      });
      Shot shot = Walk(3, 30., 8., true, grass, 2);
      shot.bounces = checkerboard ? 0.f : 1.f;
      shot.checkerboard = checkerboard ? 1.f : 0.f;
      shot.traced = checkerboard;
      Show(shot);
      const auto told = Told();
      const auto prepared = PreparedWords();
      const auto traced = Read<Half4>(module::runtime.objects.traced.texture.Get());
      for (size_t index = 0; index < told.size(); ++index) {
        if (told[index][0] == 0.f) continue;
        std::array<float, 3> light = {Un(traced[index][0]), Un(traced[index][1]), Un(traced[index][2])};
        if (!checkerboard) light = Colour(prepared[index]);
        if (checkerboard && !(Un(traced[index][3]) < 0.f)) continue;
        const size_t own = (told[index][0] == 2.f ? 0 : 1);
        if (!checkerboard && light[own] == 0.f) {  // none of its four old ones was the same thing: by the distance alone
          strangers += light[own ^ 1] > 0.f ? 1 : 0;
          continue;
        }
        ++judged[checkerboard ? 1 : 0];
        foreign[checkerboard ? 1 : 0] += light[own ^ 1] > 0.01f * light[2] ? 1 : 0;
      }
    }
  }
  for (size_t reader = 0; reader < 2; ++reader) {
    Bar(24, judged[reader] > 100000 && foreign[reader] * 1000 <= judged[reader],
        Text("W3t: %s: %zu of %zu texels hold over .01 of the other's light (%zu read by the distance alone)", reader == 0 ? "the prepare" : "Checkerboard", foreign[reader],
             judged[reader], reader == 0 ? strangers : size_t{0}));
  }
}

// ---- W3n: a man no stencil names ----
double Dot(const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
struct Surface {
  std::array<double, 3> place = {};  // from the camera, along the world's axes
  std::array<double, 3> normal = {};
  double distance = 0.;  // 0: the sky
};
// A shown frame's texels; their surfaces from the depth buffer and the G-buffer, in doubles.
struct Shown {
  Shot shot = rig.last;
  std::array<Row, 30> rows = shot.eye.Constants();
  std::vector<Float4> told = Told();
  std::vector<Half4> kept = History();
  std::vector<Surface> surfaces;

  Shown() : surfaces(told.size()) {
    const auto depths = Read<float>(rig.scene.depth.texture.Get());
    const auto normals = Read<uint32_t>(rig.scene.gbuffer[0].texture.Get());
    const UINT across = TexelsAcross();
    for (size_t index = 0; index < surfaces.size(); ++index) {
      const std::array<size_t, 2> pixel = {(index % across) * rig.scene.scale, (index / across) * rig.scene.scale};
      const size_t at = (pixel[1] * rig.width) + pixel[0];
      if (depths[at] == 1.f) continue;
      const double depth = rows[7][3] / (depths[at] - rows[7][2]);
      const std::array<double, 3> ray = {((static_cast<double>(pixel[0]) + .5) * rows[29][2] * 2. - 1.) * rows[17][0] + rows[17][3],
                                         (1. - (static_cast<double>(pixel[1]) + .5) * rows[29][3] * 2.) * rows[18][1] + rows[18][3], 1.};
      auto& surface = surfaces[index];
      for (size_t axis = 0; axis < 3; ++axis) {
        surface.place[axis] = depth * Dot({rows[13 + axis][0], rows[13 + axis][1], rows[13 + axis][2]}, ray);
        surface.normal[axis] = ((normals[at] >> (8 * axis)) & 255u) / 255. * 2. - 1.;
      }
      surface.distance = std::sqrt(Dot(surface.place, surface.place));
      const double length = std::sqrt(Dot(surface.normal, surface.normal));
      for (double& part : surface.normal) part /= length;
    }
  }
};
// How much of the light that NVIDIA's rule takes there of the last frame is the other thing's; -1: she takes none. The four texels around the place, each
// within the limit of the distance, wider at a flat angle, and within 89 degrees of the mean of the texel's, its left, upper and upper left
// neighbours' normals [NV: NRD 8f54396 REBLUR_TemporalAccumulation.cs.hlsl:92-108, :171-292, Common.hlsli:248, :271, :324, :356]; no material tells the
// two apart. If all four are taken, and by the distance the eight around them, the twelve by Catmull-Rom [NV: NRD 8f54396
// RELAX_TemporalAccumulation.cs.hlsl:88-139, :157-192] (Filtered). The camera stands still. `nudge`, in texels: which four, and so which eight, lie around
// a place just between two texels is a last bit's matter.
double ForeignByTheRule(size_t index, const Shown& now, const Shown& last, double nudge) {
  const auto& surface = now.surfaces[index];
  const size_t across = TexelsAcross();
  const double scale = rig.scene.scale;
  // In the last frame's render pixels, `way` metres further to the left.
  const auto pixel_of = [&](double way) {
    std::array<double, 4> clip = {};
    for (size_t row = 0; row < 4; ++row) {
      const Row& from = last.rows[9 + row];
      clip[row] = from[3] - from[0] * way;
      for (size_t axis = 0; axis < 3; ++axis) clip[row] += from[axis] * (now.rows[0][axis] + surface.place[axis]);
    }
    return std::array<double, 2>{(clip[0] / clip[3] * .5 + .5) * rig.width, (.5 - clip[1] / clip[3] * .5) * rig.height};
  };
  const auto stood = pixel_of(0.);
  const auto place = pixel_of(now.told[index][0] == 2.f ? now.shot.men[0][0] - last.shot.men[0][0] : 0.);
  const double parallax = std::hypot(place[0] - stood[0], place[1] - stood[1]) / scale;
  const double facing = std::lerp(std::abs(Dot(surface.normal, surface.place)) / surface.distance, 1., std::min(parallax / 30., 1.));
  const double jitter_change = std::max(std::abs(now.shot.eye.jitter[0] - last.shot.eye.jitter[0]), std::abs(now.shot.eye.jitter[1] - last.shot.eye.jitter[1])) / scale;
  // The view's height at that distance x the share.
  const double limit = 2. * surface.distance / now.shot.eye.up * std::min((.01 + (1. + jitter_change) * scale / rig.height) / std::max(.05, facing), 1.);
  const double least_cosine = .017452406 - .25 * std::max(1. - parallax / .25, 0.);
  std::array<double, 3> normal = {};
  for (size_t neighbour = 0; neighbour < 4; ++neighbour) {
    const auto& beside = now.surfaces[index - (neighbour & 1) - (neighbour >> 1) * across].normal;
    for (size_t axis = 0; axis < 3; ++axis) normal[axis] += beside[axis] / 4.;
  }

  const std::array<double, 2> texel = {(place[0] - .5) / scale + nudge, (place[1] - .5) / scale + nudge};
  const std::array<double, 2> base = {std::floor(texel[0]), std::floor(texel[1])};
  const auto is_foreign = [&](int64_t column, int64_t row) { return last.told[(static_cast<size_t>(row) * across) + static_cast<size_t>(column)][0] != now.told[index][0] ? 1. : 0.; };
  double taken = 0.;
  double foreign = 0.;
  bool whole = true;
  for (int64_t tap = 0; tap < 16; ++tap) {
    const std::array<int64_t, 2> step = {(tap & 3) - 1, (tap >> 2) - 1};
    const bool ring = step[0] != (step[0] & 1) || step[1] != (step[1] & 1);
    if (step[0] != (step[0] & 1) && step[1] != (step[1] & 1)) continue;  // a corner
    const std::array<int64_t, 2> tapped = {static_cast<int64_t>(base[0]) + step[0], static_cast<int64_t>(base[1]) + step[1]};
    const size_t at = (static_cast<size_t>(tapped[1]) * across) + static_cast<size_t>(tapped[0]);
    const double distance = Un(last.kept[at][3]);
    const bool same = distance != 0. && std::abs(distance - surface.distance) <= limit && (ring || Dot(last.surfaces[at].normal, normal) > least_cosine);
    whole = whole && same;
    if (ring || !same) continue;
    const double weight = (step[0] != 0 ? texel[0] - base[0] : 1. - texel[0] + base[0]) * (step[1] != 0 ? texel[1] - base[1] : 1. - texel[1] + base[1]);
    taken += weight;
    foreign += is_foreign(tapped[0], tapped[1]) * weight;
  }
  // The light is painted 1 and 2 (WithoutStencil), which the curve's waves never take to 0, where Filtered and the shader cut.
  if (whole) return Filtered(texel, true, [&](int64_t column, int64_t row) { return 1. + is_foreign(column, row); }) - 1.;
  return taken > .01 ? foreign / taken : -1.;
}
void WithoutStencil() {
  std::array<size_t, 2> judged = {};  // the ground's, his
  std::array<size_t, 2> off = {};
  for (const double speed : {1.5, 3., 8.}) {
    for (const double metres : {12., 30.}) {
      for (const bool jitter : {false, true}) {
        Open(3840, 2160, 4, false, false);
        for (size_t frame = 0; frame < 3; ++frame) Show(Walk(frame, metres, speed, jitter, false, 2));
        Shown last;
        const UINT across = TexelsAcross();
        for (size_t frame = 3; frame < 11; ++frame) {
          // His light 1, all other light 2, grey: in three colours the clamp cut a fourth of his judged texels, at his front edge.
          Paint([&](UINT x, UINT y) {
            const float light = last.told[(size_t{y} * across) + x][0] == 2.f ? 1.f : 2.f;
            return std::array<float, 3>{light, light, light};
          }, 1000.f, 6.f);  // no texel is young, whatever part of its four it finds
          // Where the checker is 0 the texel holds the history alone, by its share of the average.
          Shot shot = Walk(frame, metres, speed, jitter, false, 2);
          shot.light = CHECKER;
          Show(shot);
          Shown now;
          for (size_t index = 0; index < now.told.size(); ++index) {
            const auto& [thing, beside, high, depth] = now.told[index];
            if (thing == 0.f || ((index % across + index / across) & 1) != 0 || std::abs(beside) > 1.25f || high < -0.25f || high > 2.f) continue;
            const size_t his = (thing == 2.f ? 1 : 0);
            const double light = Un(now.kept[index][0]) / module::HISTORY_SHARE;  // 0: she takes none
            const double got = light > 0. ? (his == 1 ? light - 1. : 2. - light) : -1.;
            const std::array<double, 2> wanted = {ForeignByTheRule(index, now, last, -1e-3), ForeignByTheRule(index, now, last, 1e-3)};
            if (std::abs(got) <= .001 && std::min(std::abs(wanted[0]), std::abs(wanted[1])) <= .001) continue;
            ++judged[his];
            off[his] += std::min(std::abs(got - wanted[0]), std::abs(got - wanted[1])) > .01 ? 1 : 0;
          }
          last = std::move(now);
        }
      }
    }
  }
  Bar(24, judged[1] > 200 && judged[0] > 5000 && off[1] * 100 <= judged[1] && off[0] * 100 <= judged[0],
      Text("W3n: a man without a stencil: %zu of %zu of his texels and %zu of %zu beside him hold another share of the other's light than NVIDIA's rule gives", off[1], judged[1], off[0], judged[0]));
}
// Reported: a man without a stencil (W3n), his own light smeared (W3g), another man behind him (W3r), one who comes at the camera (W10).
void Reports() {
  for (const double speed : {1.5, 3., 8.}) {
    for (const bool jitter : {false, true}) {
      const auto shares = ForeignShares(30., speed, jitter, false, false, false);
      std::printf("REPORT W3n %.1f m/s 30 m jitter %d: him %.4f (%.4f %.4f %.4f) behind %.4f %.4f %.4f %.4f feet %.4f\n", speed, jitter, shares[0], shares[1], shares[2], shares[3], shares[4],
                  shares[5], shares[6], shares[7], shares[8]);
    }
  }
  for (const double speed : {1.5, 3., 4., 8.}) {
    std::array<Bands, 2> runs;
    for (size_t run = 0; run < 2; ++run) {
      Open(3840, 2160, 4);
      std::vector<Shot> shots;
      for (size_t frame = 0; frame < 64; ++frame) {
        shots.push_back(Walk(frame, 30., run == 0 ? speed : 0., true, false));
        shots.back().light = GRADIENT;
      }
      runs[run] = Banded(shots);
    }
    std::printf("REPORT W3g %.1f m/s: back, middle, front third %+.4f %+.4f %+.4f of his own light against the standing man\n", speed, runs[0].light[1] / runs[1].light[1] - 1.,
                runs[0].light[2] / runs[1].light[2] - 1., runs[0].light[3] / runs[1].light[3] - 1.);
  }
  for (const bool old : {false, true}) {
    std::array<Bands, 2> runs;
    for (size_t run = 0; run < 2; ++run) {
      Open(3840, 2160, 4, false, true, old);
      std::vector<Shot> shots;
      for (size_t frame = 0; frame < 64; ++frame) {
        shots.push_back(Walk(frame, 30., 3., true, false));
        shots.back().things.push_back({3, uint8_t{0x21}});
        shots.back().men[1] = {0., 0.9};
        shots.back().men_there = 2;
        if (run == 1) shots.back().bases[3] = 0.6f;
      }
      runs[run] = Banded(shots);
    }
    std::printf("REPORT W3r%s: the rear man's share in the walker %.4f\n", old ? " (the build before)" : "", (runs[1].light[0] - runs[0].light[0]) / 0.3);
  }
  Open(3840, 2160, 4);
  for (size_t frame = 0; frame < 40; ++frame) {
    Shot shot = Walk(frame, 10., 0., true, false);
    shot.men[0] = {0., -10. * (static_cast<double>(frame) - 39.) / -60.};
    Show(shot);
  }
  const auto inner = Inner(Told(), 2.f, 2);
  const auto shown = History();
  const auto counts = CountWords();
  double sum = 0.;
  double squares = 0.;
  double count = 0.;
  double texels = 0.;
  for (size_t index = 0; index < inner.size(); ++index) {
    if (inner[index] == 0) continue;
    const double light = Un(shown[index][0]);
    sum += light;
    squares += light * light;
    count += Un(counts[index]);
    texels += 1.;
  }
  std::printf("REPORT W10: 10 m/s at the camera, 10 m away: spread %.4f of the mean, count %.2f\n", std::sqrt(std::max(squares / texels - (sum / texels) * (sum / texels), 0.)) / (sum / texels),
              count / texels);
}

// ---- W2: the place, in doubles ----
// `kept_light`: bar 25's T4, the one march's light of the last frame, no history asked for and the camera turning 60 degrees a second.
void Places(bool kept_light) {
  struct Reader {
    const char* name;
    double pixels;
  };
  constexpr std::array<Reader, 4> READERS = {Reader{"the resolve", .02}, Reader{"the prepare", .04}, Reader{"Checkerboard", .02}, Reader{"the kept light", .04}};
  for (size_t reader = (kept_light ? 3 : 0); reader < (kept_light ? 4 : 3); ++reader) {
    module::one_mask = (kept_light ? 2 : 0);
    march.on = kept_light;
    size_t dark = 0;
    size_t judged = 0;
    size_t off = 0;
    double furthest = 0.;
    for (const UINT shift : {0u, 1u}) {
      Open(3840, 2160, 4);
      const auto shot_at = [&](size_t frame) {
        Shot shot = Walk(frame, 30., 8., true, false, 6);
        shot.eye.yaw = (static_cast<double>(frame) - 6.) * (kept_light ? 0.01745 : 0.006);
        shot.light = CHECKER;
        if (kept_light) shot.history = 0.f;
        return shot;
      };
      for (size_t frame = 0; frame < 6; ++frame) Show(shot_at(frame));
      Paint([&](UINT x, UINT y) { return std::array<float, 3>{static_cast<float>((x >> shift) & 1u), static_cast<float>((y >> shift) & 1u), 1.f}; }, 32.f);
      if (kept_light) {
        std::vector<Half4> pattern(size_t{960} * 540);
        for (size_t index = 0; index < pattern.size(); ++index) {
          pattern[index] = {packed::XMConvertFloatToHalf(static_cast<float>(((index % 960) >> shift) & 1u)), packed::XMConvertFloatToHalf(static_cast<float>(((index / 960) >> shift) & 1u)),
                            packed::XMConvertFloatToHalf(1.f), 0};
        }
        context->UpdateSubresource(module::runtime.objects.kept_light.texture.Get(), 0, nullptr, pattern.data(), 960 * 8, 0);
      }
      // The clamp is as wide as a checker of 0 and 1 leaves it: none of the pattern's values is cut.
      Shot shot = shot_at(6);
      shot.bounces = (reader == 1 ? 1.f : 0.f);
      shot.checkerboard = (reader == 2 ? 1.f : 0.f);
      shot.traced = (reader == 2);
      const Shot last = rig.last;
      const auto told_before = Told();
      Show(shot);
      const auto inner = Inner(Told(), 2.f, 2);
      const auto shown = History();
      const auto prepared = PreparedWords();
      const auto traced = Read<Half4>(module::runtime.objects.traced.texture.Get());
      const auto now = shot.eye.Constants();
      const auto before = last.eye.Constants();
      const UINT across = TexelsAcross();
      for (size_t index = 0; index < inner.size(); ++index) {
        if (inner[index] == 0) continue;
        if (reader == 2 && !(Un(traced[index][3]) < 0.f)) continue;
        const std::array<double, 2> pixel = {static_cast<double>(index % across) * 4. + .5, static_cast<double>(index / across) * 4. + .5};
        const std::array<double, 2> ndc = {pixel[0] * now[29][2] * 2. - 1., 1. - pixel[1] * now[29][3] * 2.};
        const std::array<double, 3> ray_seen = {ndc[0] * now[17][0] + now[17][3], ndc[1] * now[18][1] + now[18][3], 1.};
        std::array<double, 3> ray = {};
        for (size_t axis = 0; axis < 3; ++axis) {
          for (size_t part = 0; part < 3; ++part) ray[axis] += now[13 + axis][part] * ray_seen[part];
        }
        const std::array<double, 2> from = {now[0][0] - shot.men[0][0], now[0][2] - shot.men[0][1]};
        const double along = ray[0] * ray[0] + ray[2] * ray[2];
        const double closest = -(from[0] * ray[0] + from[1] * ray[2]) / along;
        const std::array<double, 2> beside = {from[0] + closest * ray[0], from[1] + closest * ray[2]};
        const double inside = 0.0625 - beside[0] * beside[0] - beside[1] * beside[1];
        if (inside < 0.) continue;
        double hit = closest - std::sqrt(inside / along);
        if (now[0][1] + hit * ray[1] > 1.8) hit = (1.8 - now[0][1]) / ray[1];
        const std::array<double, 3> place = {now[0][0] + hit * ray[0] - (shot.men[0][0] - last.men[0][0]), now[0][1] + hit * ray[1], now[0][2] + hit * ray[2]};
        std::array<double, 4> clip = {};
        for (size_t row = 0; row < 4; ++row) clip[row] = before[9 + row][0] * place[0] + before[9 + row][1] * place[1] + before[9 + row][2] * place[2] + before[9 + row][3];
        const std::array<double, 2> texel = {((clip[0] / clip[3] * .5 + .5) * 3840. - .5) / 4., ((.5 - clip[1] / clip[3] * .5) * 2160. - .5) / 4.};
        ++judged;
        std::array<double, 3> got = {};
        for (size_t channel = 0; channel < 2; ++channel) {
          got[channel] = (Un(shown[index][channel]) - .05 * static_cast<double>((index % across + index / across) & 1)) / .95;
          if (reader == 1 || reader == 3) got[channel] = Colour(prepared[index])[channel];
          if (reader == 2) got[channel] = Un(traced[index][channel]);
        }
        bool whole = reader == 0;
        for (int64_t tap = 0; tap < 16 && whole; ++tap) {
          const std::array<int64_t, 2> at = {tap % 4, tap / 4};
          if (at[0] % 3 == 0 && at[1] % 3 == 0) continue;
          whole = told_before[static_cast<size_t>(((static_cast<int64_t>(std::floor(texel[1])) + at[1] - 1) * across) + static_cast<int64_t>(std::floor(texel[0])) + at[0] - 1)][0] == 2.f;
        }
        double apart = 0.;
        for (size_t axis = 0; axis < 2; ++axis) {
          apart = std::max(apart, std::abs(got[axis] - Filtered(texel, whole, [&](int64_t column, int64_t row) { return static_cast<double>(((axis == 0 ? column : row) >> shift) & 1); })));
        }
        if (kept_light) dark += std::abs(Colour(prepared[index])[2] - 1.f) > 1.f / 32.f ? 1 : 0;
        furthest = std::max(furthest, apart * 4.);
        off += apart * 4. > READERS[reader].pixels ? 1 : 0;
      }
    }
    Bar(kept_light ? 25 : 24, judged > 200 && off * 1000 <= judged && dark == 0,
        Text("%s: %s: %zu of %zu of his inner texels over %.2f render pixel off their place (furthest %.4f), %zu without light", kept_light ? "T4" : "W2", READERS[reader].name, off, judged,
             READERS[reader].pixels, furthest, dark));
  }
  march.on = false;
  module::one_mask = 0;
}

// ---- W1: nothing moves ----
struct Kept {
  std::vector<Half4> light;
  std::vector<uint16_t> counts;
  std::vector<uint32_t> prepared;
  std::vector<Half4> traced;
  std::vector<Float4> told;
};
Kept Keep() { return {History(), CountWords(), PreparedWords(), Read<Half4>(module::runtime.objects.traced.texture.Get()), Told()}; }
Shot Exact(size_t) {
  Shot shot;
  shot.eye = {.across = 1., .up = 2., .near_plane = 32., .width = 4096, .height = 2048};
  shot.kind = 1;
  shot.distance = 32.;
  shot.things = {{5, uint8_t{0x01}}, {6, uint8_t{0x11}}, {7, uint8_t{0x21}}, {8, uint8_t{0x31}}};
  return shot;
}
void NothingMoves() {
  size_t cells = 0;
  std::array<size_t, 4> off = {};
  size_t kept_texels = 0;
  for (const UINT scale : {4u, 2u, 1u}) {
    for (const bool directional : {false, true}) {
      for (const float bounces : {0.f, 1.f}) {
        for (const float checkerboard : {0.f, 1.f}) {
          std::array<Kept, 2> arms;
          for (size_t arm = 0; arm < 2; ++arm) {
            Open(4096, 2048, scale, directional, true, arm == 1);
            for (size_t frame = 0; frame < 5; ++frame) {
              Shot shot = Exact(frame);
              shot.bounces = bounces;
              if (frame == 4 && checkerboard > 0.f) {
                shot.traced = true;
                shot.sun = 1.f;
                shot.checkerboard = 1.f;
              }
              Show(shot);
            }
            arms[arm] = Keep();
          }
          ++cells;
          off[2] += arms[0].prepared != arms[1].prepared ? 1 : 0;
          if (checkerboard == 0.f) {
            off[0] += arms[0].light != arms[1].light ? 1 : 0;
            off[1] += arms[0].counts != arms[1].counts ? 1 : 0;
            continue;
          }
          for (size_t index = 0; index < arms[0].traced.size(); ++index) {
            const auto& [first, second] = std::tie(arms[0].traced[index], arms[1].traced[index]);
            bool same = first == second;
            if (Un(first[3]) < 0.f) {
              ++kept_texels;
            } else if (!same) {
              same = true;
              for (size_t channel = 0; channel < 4; ++channel) same = same && std::abs(Un(first[channel]) - Un(second[channel])) <= 1e-3f * std::max(1.f, std::abs(Un(second[channel])));
            }
            off[3] += same ? 0 : 1;
          }
        }
      }
    }
  }
  Bar(24, off == std::array<size_t, 4>{} && kept_texels > 1000000,
      Text("W1: nothing moves: other bytes than the build before in %zu cells' light, %zu counts, %zu prepared lights of %zu cells; %zu texels of its Checkerboard (%zu kept ones)", off[0], off[1], off[2],
           cells, off[3], kept_texels));

  for (const bool jitter : {false, true}) {
    std::array<Kept, 2> arms;
    for (size_t arm = 0; arm < 2; ++arm) {
      Open(3840, 2160, 4, false, true, arm == 1);
      for (size_t frame = 0; frame < 12; ++frame) Show(Walk(frame, 30., 0., jitter, false));
      arms[arm] = Keep();
    }
    const auto ground = Inner(arms[0].told, 1.f, 1);
    const auto man = Inner(arms[0].told, 2.f, 1);
    size_t judged = 0;
    size_t apart = 0;
    for (size_t index = 0; index < ground.size(); ++index) {
      if (ground[index] + man[index] == 0) continue;
      ++judged;
      apart += std::abs(Un(arms[0].light[index][0]) - Un(arms[1].light[index][0])) > 1e-3f ? 1 : 0;
    }
    if (jitter) {
      std::printf("REPORT W1b with jitter: %zu of %zu texels over 1e-3 from the build before\n", apart, judged);
    } else {
      Bar(24, judged > 100000 && apart * 1000 <= judged, Text("W1b: an ordinary camera: %zu of %zu texels off edges over 1e-3 from the build before", apart, judged));
    }
  }
}

// ---- W4, W5: the counts ----
// Flat ground from 3 m above, the camera 5 m/s forward, tilting down by 2 render pixels a frame, half a texel at Quarter.
Shot Grazing(size_t frame) {
  Shot shot;
  shot.eye.pitch = 0.1 + 2. * static_cast<double>(frame) / 2600.;
  shot.eye.place = {0., 3., 5. * static_cast<double>(frame) / 60.};
  shot.things = {{1, uint8_t{0x01}}};
  return shot;
}
struct OnGround {
  double facing = 0.;
  bool seen = false;                 // by `then`, off its very edge
  std::array<double, 2> texel = {};  // where, in its texels at Quarter
  std::array<double, 3> place = {};  // on the ground
};
OnGround OnTheGround(size_t index, const std::array<Row, 30>& now, const std::array<Row, 30>& then) {
  const std::array<double, 2> pixel = {static_cast<double>(index % 960) * 4. + .5, static_cast<double>(index / 960) * 4. + .5};
  const std::array<double, 3> seen = {(pixel[0] / 1920. - 1.) * now[17][0], (1. - pixel[1] / 1080.) * now[18][1], 1.};
  std::array<double, 3> ray = {};
  for (size_t axis = 0; axis < 3; ++axis) ray[axis] = now[13 + axis][0] * seen[0] + now[13 + axis][1] * seen[1] + now[13 + axis][2] * seen[2];
  const double hit = -now[0][1] / ray[1];
  const std::array<double, 4> place = {now[0][0] + hit * ray[0], 0., now[0][2] + hit * ray[2], 1.};
  std::array<double, 4> clip = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t part = 0; part < 4; ++part) clip[row] += then[9 + row][part] * place[part];
  }
  return {.facing = -ray[1] / std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]),
          .seen = std::abs(clip[0]) <= .99 * clip[3] && std::abs(clip[1]) <= .99 * clip[3],
          .texel = {((clip[0] / clip[3] * .5 + .5) * 3840. - .5) / 4., ((.5 - clip[1] / clip[3] * .5) * 2160. - .5) / 4.},
          .place = {place[0], place[1], place[2]}};
}
// `one_march`: the same of its history (bar 25).
void CountsGoOn(bool one_march) {
  const int bar = (one_march ? 25 : 24);
  const char* const name = (one_march ? "o" : "");
  module::one_mask = (one_march ? 2 : 0);
  march = {.on = one_march, .given = one_march};
  for (const double wall : {4., 0.3}) {
    std::array<size_t, 2> judged = {};
    std::array<size_t, 2> off = {};
    Open(3840, 2160, 4);
    std::vector<int> covered;
    for (int frame = 0; frame < 60; ++frame) {
      const int since = frame - 40;
      Shot shot = Walk(static_cast<size_t>(frame), 30., 3., false, false, 50);
      shot.things.push_back({4, uint8_t{0x01}});
      shot.wall = wall;
      if (since < 0) shot.men_there = 0;
      Show(shot);
      if (since < 0) continue;
      const auto told = Told();
      const auto counts = CountWords();
      const auto inner = Inner(told, 2.f, 2);
      covered.resize(told.size(), -1);
      for (size_t index = 0; index < told.size(); ++index) {
        const float count = Un(counts[index]);
        if (told[index][0] == 2.f) {
          covered[index] = since;
          if (inner[index] == 0) continue;
          ++judged[0];
          off[0] += std::abs(count - std::min(static_cast<float>(since + 1), 20.f)) > 0.01f ? 1 : 0;
        } else if (told[index][0] == 4.f && covered[index] >= 0) {
          ++judged[1];
          off[1] += std::abs(count - static_cast<float>(since - covered[index])) > 0.01f ? 1 : 0;
        }
      }
    }
    Bar(bar, judged[0] > 1000 && judged[1] > 300 && off[0] * 100 <= judged[0] && off[1] * 100 <= judged[1],
        Text("W4%s: a wall %.1f m behind him: the count is wrong on %zu of %zu of his inner texels, on %zu of %zu of the wall he uncovers", name, wall, off[0], judged[0], off[1], judged[1]));
  }

  Open(3840, 2160, 4);
  std::vector<Eye> eyes;
  for (size_t frame = 0; frame < 41; ++frame) {
    Show(Grazing(frame));
    eyes.push_back(rig.last.eye);
  }
  const auto told = Told();
  const auto counts = CountWords();
  const auto now = eyes[40].Constants();
  const auto then = eyes[8].Constants();
  size_t judged = 0;
  size_t off = 0;
  for (size_t index = 0; index < told.size(); ++index) {
    if (told[index][0] != 1.f) continue;
    const auto ground = OnTheGround(index, now, then);
    // Off the old view's very edge: a texel there has fewer than four.
    if (ground.facing < .04 || ground.facing > .12 || !ground.seen) continue;
    ++judged;
    off += Un(counts[index]) != 20.f ? 1 : 0;
  }
  Bar(bar, judged > 10000 && off * 100 <= judged, Text("W5%s: ground at facing .04 to .12, 5 m/s forward, tilting: %zu of %zu texels without a count of 20", name, off, judged));

  Open(3840, 2160, 4);
  std::array<std::array<Row, 30>, 2> cameras = {};  // the last frame's, the one before
  for (size_t frame = 0; frame < 31; ++frame) {
    Shot shot = Grazing(0);
    if (frame == 30) {
      shot.eye.place = {0., 3.4, .7};
      shot.eye.pitch += .03;
      shot.eye.yaw = .03;
      shot.eye.across *= .85;
      shot.eye.up *= .85;
    }
    Show(shot);
    cameras = {shot.eye.Constants(), cameras[0]};
  }
  const auto after = Told();
  const auto shorter = CountWords();
  const auto drawn = Read<uint32_t>(rig.scene.gbuffer[0].texture.Get());
  size_t leapt = 0;
  size_t wrong = 0;
  double furthest = 0.;
  double least = 99.;
  for (size_t index = 0; index < after.size(); ++index) {
    if (after[index][0] != 1.f) continue;
    const auto ground = OnTheGround(index, cameras[0], cameras[1]);
    if (ground.facing < .04 || ground.facing > .12 || !ground.seen) continue;
    // The normal as the G-buffer has it: at so flat an angle its last step is some percent of the cosine.
    std::array<double, 3> normal = {};
    for (size_t axis = 0; axis < 3; ++axis) normal[axis] = ((drawn[((index / 960) * 4 * 3840) + ((index % 960) * 4)] >> (8 * axis)) & 255u) / 255. * 2. - 1.;
    std::array<double, 2> facings = {};
    for (size_t camera = 0; camera < 2; ++camera) {
      double along = 0.;
      double way_squared = 0.;
      double normal_squared = 0.;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double way = ground.place[axis] - cameras[camera][0][axis];
        along += way * normal[axis];
        way_squared += way * way;
        normal_squared += normal[axis] * normal[axis];
      }
      facings[camera] = std::abs(along) / std::sqrt(way_squared * normal_squared);
    }
    // [NV: NRD 8f54396 RELAX_TemporalAccumulation.cs.hlsl:566-581]
    const double wanted = std::min(21. * std::sqrt(.1 + .9 * std::min(std::pow((facings[1] + 1e-3) / (facings[0] + 1e-3), 4.), 1.)), 20.);
    const double apart = std::abs(Un(shorter[index]) - wanted);
    ++leapt;
    wrong += apart > .55 ? 1 : 0;
    furthest = std::max(furthest, apart);
    least = std::min(least, wanted);
  }
  Bar(bar, leapt > 10000 && least < 17. && wrong * 100 <= leapt,
      Text("W5s%s: the camera leaps up: %zu of %zu texels whose count is not as much shorter as the ground was flatter (least %.1f of 20; furthest off %.2f)", name, wrong, leapt, least, furthest));
  march = {};
  module::one_mask = 0;
}

// ---- W6 to W8, W12 to W14 ----
void KeptSurfaces() {
  size_t judged = 0;
  size_t normals = 0;
  size_t materials = 0;
  size_t skies = 0;
  double furthest = 0.;
  for (const float history : {module::HISTORY_SHARE, 0.f}) {
    Open(3840, 2160, 4);
    for (size_t frame = 0; frame < 3; ++frame) {
      Shot shot = Walk(frame, 12., 1.5, true, true, 2);
      shot.eye.yaw = 0.3;
      shot.eye.place[0] = -std::sin(0.3) * 12. * std::cos(DOWN);
      shot.eye.place[2] = -std::cos(0.3) * 12. * std::cos(DOWN);
      shot.things.push_back({4, uint8_t{0x31}});
      shot.wall = 40.;
      shot.history = history;
      Show(shot);
    }
    const auto told = Told();
    const auto surfaces = Surfaces();
    const auto drawn = Read<uint32_t>(rig.scene.gbuffer[0].texture.Get());
    for (size_t index = 0; index < told.size(); ++index) {
      const auto thing = static_cast<int>(told[index][0]);
      if (thing == 0) continue;
      ++judged;
      const uint32_t word = surfaces[index];
      materials += (word >> 30) != (thing == 2 ? 3u : (thing == 1 || thing == 4 ? 2u : 0u)) ? 1 : 0;
      std::array<double, 3> kept = {(word & 1023u) / 1023. * 2. - 1., ((word >> 10) & 1023u) / 1023. * 2. - 1., 0.};
      kept[2] = 1. - std::abs(kept[0]) - std::abs(kept[1]);
      const double under = std::max(-kept[2], 0.);
      for (size_t axis = 0; axis < 2; ++axis) kept[axis] += kept[axis] >= 0. ? -under : under;
      const uint32_t pixel = drawn[(index / 960) * 4 * 3840 + (index % 960) * 4];
      std::array<double, 3> wanted = {};
      std::array<double, 2> lengths = {};
      for (size_t axis = 0; axis < 3; ++axis) {
        wanted[axis] = ((pixel >> (8 * axis)) & 255u) / 255. * 2. - 1.;
        lengths[0] += kept[axis] * kept[axis];
        lengths[1] += wanted[axis] * wanted[axis];
      }
      double apart = 0.;
      for (size_t axis = 0; axis < 3; ++axis) apart = std::max(apart, std::abs(kept[axis] / std::sqrt(lengths[0]) - wanted[axis] / std::sqrt(lengths[1])));
      furthest = std::max(furthest, apart);
      normals += apart > 4e-3 ? 1 : 0;
    }
    skies += static_cast<size_t>(std::ranges::count(told, 0.f, [](const Float4& texel) { return texel[0]; }));
  }
  Bar(24, judged > 100000 && normals == 0 && materials == 0, Text("W6: of %zu kept surfaces %zu normals over 4e-3 off (furthest %.4f), %zu materials wrong (%zu texels of sky)", judged, normals, furthest,
                                                                  materials, skies));
}

// The plane of `Exact`'s columns at an ordinary distance; `far_now`: a step further.
Shot Stepped(double distance, std::vector<std::pair<int, uint8_t>> things) {
  Shot shot;
  shot.kind = 1;
  shot.distance = distance;
  shot.things = std::move(things);
  return shot;
}
void Steps() {
  const std::vector<std::pair<int, uint8_t>> columns = {{5, uint8_t{0x11}}, {6, uint8_t{0x31}}, {7, uint8_t{0x01}}, {8, uint8_t{0x21}}};
  Open(3840, 2160, 4);
  std::array<size_t, 2> judged = {};
  std::array<size_t, 2> off = {};
  for (size_t frame = 0; frame < 12; ++frame) {
    Show(Stepped((frame & 2) != 0 ? 21. : 20., columns));
    if (frame == 0) continue;
    const auto told = Told();
    const auto counts = CountWords();
    for (size_t index = 0; index < told.size(); ++index) {
      const size_t solid = told[index][0] >= 7.f ? 1 : 0;
      const float wanted = (solid != 0 ? static_cast<float>((frame & 1) + 1) : static_cast<float>(frame + 1));
      ++judged[solid];
      off[solid] += std::abs(Un(counts[index]) - wanted) > 0.01f ? 1 : 0;
    }
  }
  // No step, but the third column is a unit from now on.
  Open(3840, 2160, 4);
  for (size_t frame = 0; frame < 6; ++frame) {
    auto things = columns;
    if (frame == 5) things[2].second = 0x21;
    Show(Stepped(20., things));
  }
  const auto told = Told();
  const auto counts = CountWords();
  size_t changed = 0;
  size_t kept_on = 0;
  size_t others = 0;
  for (size_t index = 0; index < told.size(); ++index) {
    const bool new_one = told[index][0] == 7.f;
    kept_on += new_one && Un(counts[index]) != 1.f ? 1 : 0;
    changed += new_one ? 1 : 0;
    others += !new_one && Un(counts[index]) != 6.f ? 1 : 0;
  }
  Bar(24, off[0] * 100 <= judged[0] && off[1] * 100 <= judged[1] && kept_on * 100 <= changed && others * 100 <= told.size() && changed > 10000,
      Text("W7: a step of 5 %%: plants and branches lose their history on %zu of %zu texels, solids and units keep it on %zu of %zu; another material keeps it on %zu of %zu", off[0], judged[0], off[1],
           judged[1], kept_on, changed));

  std::array<size_t, 2> right = {};
  std::array<size_t, 2> all = {};
  for (const bool moves : {false, true}) {
    Open(3840, 2160, 4);
    const double step = .15 * 20. * 2. / Eye{}.up;
    for (size_t frame = 0; frame < 12; ++frame) {
      Shot shot = Stepped((frame & 2) != 0 ? 20. + step : 20., {{5, uint8_t{0x11}}});
      if (moves) shot.flow = {8.f, 0.f, 0.f, 0.f};
      Show(shot);
      if (frame < 2 || (frame & 1) != 0) continue;
      const auto now = CountWords();
      for (size_t index = 0; index < now.size(); ++index) {
        if (index % 960 < 8 || index % 960 >= 960 - 8) continue;
        ++all[moves ? 1 : 0];
        right[moves ? 1 : 0] += (Un(now[index]) == 1.f) == moves ? 1 : 0;
      }
    }
  }
  Bar(24, right[0] * 100 >= all[0] * 99 && right[1] * 100 >= all[1] * 99, Text("W7b: a step of .15 of the view's height: still grass keeps its history on %zu of %zu texels, grass that moves loses it on %zu of %zu",
                                                                              right[0], all[0], right[1], all[1]));
}

void WithoutMotion() {
  struct Case {
    const char* name;
    float word;
    bool views;
    bool skips;  // a frame not traced before the last one
  };
  size_t other = 0;
  std::string names;
  for (const Case& one : {Case{"no views", 1.f, false, false}, Case{"not known", -1.f, true, false}, Case{"another depth", 2.f, true, false}, Case{"the frame before not traced", 1.f, true, true}}) {
    std::array<Kept, 2> arms;
    std::array<std::vector<uint32_t>, 2> surfaces;
    for (size_t arm = 0; arm < 2; ++arm) {
      bounce::SetOwnMotion(arm == 0 ? &Handed : nullptr);
      Open(3840, 2160, 4);
      for (size_t frame = 0; frame < 6; ++frame) {
        Shot shot = Walk(frame, 12., 3., false, true, 3);
        shot.eye.yaw = 0.004 * static_cast<double>(frame);
        shot.word = one.word;
        // Before the last frame his motion is told right or not at all: only the last one is asked.
        shot.views = one.views && (!one.skips || frame == 5);
        shot.bounces = 1.f;
        if (one.skips && frame == 5) ++module::runtime.frame;
        Show(shot);
      }
      arms[arm] = Keep();
      surfaces[arm] = Surfaces();
    }
    if (arms[0].light == arms[1].light && arms[0].counts == arms[1].counts && arms[0].prepared == arms[1].prepared && surfaces[0] == surfaces[1]) continue;
    ++other;
    names += std::string(" ") + one.name + ";";
  }
  bounce::SetOwnMotion(&Handed);
  Bar(24, other == 0, "W8: other bytes than without any motion:" + (names.empty() ? std::string(" none") : names));
}

void SlotsAgain(bool debug) {
  ComPtr<ID3D11InfoQueue> told;
  if (debug) Need(SUCCEEDED(device.As(&told)), "the debug layer");
  constexpr std::array<UINT, 7> SLOTS = {60, 61, 62, 63, 64, 67, 68};
  std::array<Texture, SLOTS.size()> game;
  for (Texture& texture : game) texture = Make(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  size_t wrong = 0;
  size_t said = 0;
  size_t smoothed = 0;
  for (size_t frame = 0; frame < 8; ++frame) {
    const bool directional = frame >= 4;
    if (frame % 4 == 0) {
      Open(3840, 2160, 4, directional);
      module::runtime.denoise = directional;
    }
    Shot shot = Walk(frame % 4, 30., 3., true, false, 2);
    shot.traced = frame % 4 >= 2;
    shot.checkerboard = shot.traced ? 1.f : 0.f;
    shot.bounces = 1.f;
    Show(shot, [&] {
      for (size_t slot = 0; slot < SLOTS.size(); ++slot) context->PSSetShaderResources(SLOTS[slot], 1, game[slot].srv.GetAddressOf());
      if (told) told->ClearStoredMessages();
    });
    smoothed += module::runtime.objects.denoised.srv ? 1 : 0;
    for (size_t slot = 0; slot < SLOTS.size(); ++slot) {
      ComPtr<ID3D11ShaderResourceView> view;
      context->PSGetShaderResources(SLOTS[slot], 1, &view);
      wrong += view != game[slot].srv ? 1 : 0;
    }
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, &target, &depth);
    wrong += (target != rig.light.rtv ? 1 : 0) + (depth != rig.scene.dsv ? 1 : 0);
    for (UINT64 index = 0; told && index < told->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      told->GetMessage(index, nullptr, &bytes);
      std::vector<char> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      told->GetMessage(index, message, &bytes);
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      // The apply's overlay sampler where the draw has no overlay (bar 23): nothing samples it.
      if (message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_SAMPLER_NOT_SET && std::strstr(message->pDescription, "Slot 15") != nullptr) continue;
      if (++said <= 5) std::printf("  the debug layer: %s\n", message->pDescription);
    }
  }
  Bar(24, wrong == 0 && said == 0 && smoothed == 4,
      Text("W9: %zu of the game's slots and targets not back after the draw; the Denoiser drew in %zu of 8 frames; the debug layer: %s, %zu warnings", wrong, smoothed, debug ? "asked" : "not asked", said));
}

void Marks() {
  namespace marks = twattila::material_id;
  auto& bridge = twattila::dlaa_bridge::bridge;
  module::seen_light.light = nullptr;  // Update makes no twin of this bar's light
  module::seen_light.device.Reset();
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  static constexpr std::array<marks::MarkedShader, 2> SHADERS_MARKED = {marks::MarkedShader{1, marks::MARK_UNIT}, marks::MarkedShader{2, marks::MARK_STRAND}};
  const auto drawn = [&](std::initializer_list<size_t> which) {
    D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = FALSE, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
    desc.FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
    desc.BackFace = desc.FrontFace;
    ComPtr<ID3D11DepthStencilState> state;
    Need(SUCCEEDED(device->CreateDepthStencilState(&desc, &state)), "a marked draw's stencil");
    context->OMSetDepthStencilState(state.Get(), 1);
    for (const size_t index : which) {
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SHADERS_MARKED[index]};
      marks::OnMarkedDraw.template operator()<marks::MarkedShader>(command);
    }
    ComPtr<ID3D11DepthStencilState> bound;
    UINT reference = 0;
    context->OMGetDepthStencilState(&bound, &reference);
    return reference & (marks::MARK_UNIT | marks::MARK_STRAND);
  };
  const auto three = [&] { return std::array<UINT, 3>{drawn({0}), drawn({1}), drawn({0, 1})}; };
  marks::marks_wanted.store(0);
  bounce::Update(&swapchain, {.strength = 1.f});
  const auto asked = three();
  bounce::Update(&swapchain, {.strength = 0.f});
  const auto off = three();
  bridge.reconstructing = true;
  bounce::Update(&swapchain, {.strength = 1.f, .multi_bounce = 1.f});
  bounce::SetRayTraced(true, 1.f, true, false);
  const auto paths = three();
  bridge.reconstructing = false;
  module::runtime.rays = false;  // as the next present's Update: with rays no row behind this one has the one march
  marks::marks_wanted.store(0);
  Bar(24, asked == std::array<UINT, 3>{0x20, 0x10, 0x30} && off == std::array<UINT, 3>{} && paths == std::array<UINT, 3>{},
      Text("W11: a unit's, grass' and a branch's mark: history kept %02X %02X %02X; the row off %02X %02X %02X; paths under Ray Reconstruction %02X %02X %02X", asked[0], asked[1], asked[2], off[0], off[1],
           off[2], paths[0], paths[1], paths[2]));
}

void HistoryFrames() {
  module::seen_light.light = nullptr;  // as in Marks
  module::seen_light.device.Reset();
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  size_t wrong = 0;
  std::string told;
  for (const auto& [rate, wanted] : {std::pair{10., 5.f}, std::pair{20., 8.f}, std::pair{45., 19.f}, std::pair{60., 25.f}, std::pair{100., 42.f}, std::pair{240., 50.f}}) {
    twattila::NrdFrameClock clock;
    for (uint32_t frame = 0; frame < 4000; ++frame) clock.Tick(1000000000u + frame, frame * 1000. / rate);
    module::runtime.history_clock = clock;
    bounce::Update(&swapchain, {.strength = 1.f});
    const float history = module::runtime.settings.history;
    wrong += std::abs((history / (1.f - history)) - wanted) > 0.01f ? 1 : 0;
    told += Text(" %.0f a second %.2f,", rate, history / (1.f - history));
  }
  Bar(24, wrong == 0, "W17: the history's frames:" + told + Text(" %zu wrong", wrong));
}

void SmallerView() {
  Open(3840, 2160, 4);
  const auto ball = [](bool half_size) {
    Shot shot;
    shot.kind = 2;
    shot.distance = 20.;
    shot.things = {{5, uint8_t{0x01}}};
    shot.light = CHECKER;
    if (half_size) {
      shot.eye.width = 1920;
      shot.eye.height = 1080;
    }
    return shot;
  };
  for (size_t frame = 0; frame < 30; ++frame) Show(ball(false));
  Paint([](UINT x, UINT y) { return std::array<float, 3>{static_cast<float>(x & 1u), static_cast<float>(y & 1u), 1.f}; }, 20.f);  // no more than it holds: a shorter one shows
  Show(ball(true));
  const auto shown = History();
  const auto counts = CountWords();
  const double kept = .95;
  size_t judged = 0;
  size_t off = 0;
  size_t counted = 0;
  double furthest = 0.;
  for (UINT y = 2; y < 268; ++y) {
    for (UINT x = 2; x < 478; ++x) {
      const size_t index = (size_t{y} * 960) + x;
      ++judged;
      const std::array<double, 2> at = {((x * 4. + .5) * 2. - .5) / 4., ((y * 4. + .5) * 2. - .5) / 4.};
      double apart = 0.;
      for (size_t axis = 0; axis < 2; ++axis) {
        const double wanted = Filtered(at, true, [&](int64_t column, int64_t row) { return static_cast<double>((axis == 0 ? column : row) & 1); });
        apart = std::max(apart, std::abs((Un(shown[index][axis]) - (1. - kept) * ((x + y) & 1)) / kept - wanted));
      }
      furthest = std::max(furthest, apart * 4.);
      off += apart * 4. > .04 ? 1 : 0;
      counted += Un(counts[index]) == 20.f ? 0 : 1;
    }
  }
  // Every motion to the column two texels past the small view's right edge.
  size_t past = 0;
  for (size_t frame = 0; frame < 3; ++frame) {
    Shot shot = ball(true);
    shot.flow = {0.f, 0.f, 1920.f + 8.5f, 1.f};
    Show(shot);
    const auto now = CountWords();
    for (UINT y = 2; y < 268; ++y) {
      for (UINT x = 2; x < 478; ++x) past += Un(now[(size_t{y} * 960) + x]) != 1.f ? 1 : 0;
    }
  }
  Bar(24, off * 1000 <= judged && counted * 1000 <= judged && past == 0,
      Text("W12: a view half as large: %zu of %zu texels over .04 pixel off the old picture's place (furthest %.4f), %zu without its count; %zu read past its edge", off, judged, furthest, counted, past));
}

Texture resolved;  // the made-up ray tracing's own
void AfterOthers() {
  // Three frames of a resolved bounce between ordinary ones, the sun draw black: the prepared light is Multi-Bounce's alone.
  resolved = Make(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, ALL_BINDS);
  Open(3840, 2160, 4);
  std::array<size_t, 2> lit = {};
  size_t surfaces = 0;
  for (size_t frame = 0; frame < 7; ++frame) {
    const bool rays_resolve = frame >= 2 && frame < 5;
    if (rays_resolve) {
      bounce::SetRayTracedTrace(&StandIn, [] { return resolved.srv; });
    } else {
      bounce::SetRayTracedTrace(&StandIn);
    }
    if (frame == 5) Paint([](UINT, UINT) { return std::array<float, 3>{5.f, 5.f, 5.f}; });
    Shot shot = Walk(frame, 30., 0., false, false);
    shot.bounces = 1.f;
    Show(shot);
    if (frame < 5) continue;
    const auto told = Told();
    const auto words = PreparedWords();
    surfaces = 0;
    for (size_t index = 0; index < told.size(); ++index) {
      if (told[index][0] == 0.f) continue;
      ++surfaces;
      lit[frame - 5] += words[index] != 0 ? 1 : 0;
    }
  }
  bounce::SetRayTracedTrace(nullptr);
  Bar(24, lit[0] == 0 && lit[1] * 100 >= surfaces * 99, Text("W13: after a resolved bounce %zu of %zu texels hold Multi-Bounce's light, %zu a frame later", lit[0], surfaces, lit[1]));

  // A cut, against the same frame told Multi-Bounce 0.
  std::array<std::vector<uint32_t>, 2> prepared;
  size_t cut_off = 0;
  size_t kept = 0;
  std::array<size_t, 2> after = {};
  for (size_t arm = 0; arm < 2; ++arm) {
    Open(3840, 2160, 4);
    for (size_t frame = 0; frame < 12; ++frame) {
      Shot shot = Walk(frame, 30., 0., false, false);
      shot.traced = true;
      shot.sun = 1.f;
      shot.checkerboard = 1.f;
      shot.cut = (frame == 10);
      shot.bounces = (arm == 1 && frame == 10) ? 0.f : 1.f;
      Show(shot);
      if (frame < 10) continue;
      const Kept now = Keep();
      if (frame == 10) prepared[arm] = now.prepared;
      for (size_t index = 0; index < now.told.size() && arm == 0; ++index) {
        if (now.told[index][0] == 0.f) continue;
        const bool fresh = Un(now.traced[index][3]) > 0.f;
        if (frame == 10) {
          kept += fresh ? 0 : 1;
          cut_off += now.light[index] != now.traced[index] || Un(now.counts[index]) != 1.f ? 1 : 0;
        } else if (fresh) {
          ++after[0];
          after[1] += Un(now.counts[index]) == 2.f ? 1 : 0;
        }
      }
    }
  }
  Bar(24, cut_off == 0 && kept == 0 && prepared[0] == prepared[1] && after[0] > 100000 && after[1] * 100 >= after[0] * 99,
      Text("W14 a: the cut's frame: %zu texels not this frame's trace alone, %zu kept, Multi-Bounce's light %s; the next one: a count of 2 on %zu of %zu", cut_off, kept,
           prepared[0] == prepared[1] ? "none" : "THERE", after[1], after[0]));

  // Two frames between that traced nothing (a loading screen).
  Open(3840, 2160, 4);
  for (size_t frame = 0; frame < 11; ++frame) {
    Shot shot = Walk(frame, 30., 0., false, false);
    shot.traced = true;
    shot.sun = 1.f;
    shot.checkerboard = 1.f;
    shot.bounces = 1.f;
    if (frame == 10) module::runtime.frame += 2;
    Show(shot);
  }
  const Kept behind = Keep();
  size_t there = 0;
  size_t older = 0;
  for (size_t index = 0; index < behind.told.size(); ++index) {
    if (behind.told[index][0] == 0.f) continue;
    ++there;
    older += behind.light[index] != behind.traced[index] || Un(behind.counts[index]) != 1.f ? 1 : 0;
  }
  Bar(24, there > 100000 && older == 0, Text("W14 d: behind two frames without a trace %zu of %zu texels are not this frame's trace alone", older, there));

  // Ray Reconstruction on for three frames: no history, Multi-Bounce on.
  Open(3840, 2160, 4);
  size_t second = 0;
  size_t goes_on = 0;
  size_t all = 0;
  for (size_t frame = 0; frame < 14; ++frame) {
    Shot shot = Walk(frame, 30., 0., false, false);
    shot.bounces = 1.f;
    if (frame >= 10 && frame < 13) shot.history = 0.f;
    Show(shot);
    if (frame != 11 && frame != 13) continue;
    const Kept now = Keep();
    all = 0;
    for (size_t index = 0; index < now.told.size(); ++index) {
      if (now.told[index][0] == 0.f) continue;
      ++all;
      second += frame == 11 && now.prepared[index] != 0 ? 1 : 0;
      goes_on += frame == 13 && Un(now.counts[index]) == 2.f ? 1 : 0;
    }
  }
  Bar(24, second * 100 >= all * 99 && goes_on * 100 >= all * 99,
      Text("W14 b: Ray Reconstruction's second frame holds the first one's bounce on %zu of %zu texels; the first frame after it goes on with a count of 2 on %zu", second, all, goes_on));

  // Ray Reconstruction from the first frame on, then off with Checkerboard: the short history is made only now.
  Open(3840, 2160, 4);
  for (size_t frame = 0; frame < 4; ++frame) {
    Shot shot = Walk(frame, 12., 0., false, false);
    shot.things.push_back({4, uint8_t{0x01}});
    shot.wall = 1.;
    shot.traced = true;
    shot.sun = 1.f;
    shot.history = frame < 3 ? 0.f : module::HISTORY_SHARE;
    shot.checkerboard = frame < 3 ? 0.f : 1.f;
    Show(shot);
  }
  const Kept first = Keep();
  size_t taken = 0;
  size_t bright = 0;
  size_t gone = 0;
  for (size_t index = 0; index < first.told.size(); ++index) {
    if (first.told[index][0] == 0.f || !(Un(first.traced[index][3]) < 0.f)) continue;
    ++taken;
    bright += Un(first.traced[index][0]) > 0.f ? 1 : 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      if (first.light[index][channel] == first.traced[index][channel]) continue;
      ++gone;
      break;
    }
  }
  Bar(24, taken > 100000 && bright > 1000 && gone == 0,
      Text("W14 c: the first frame that keeps a history: %zu of the %zu texels the Checkerboard kept (%zu lit) have not the light it kept", gone, taken, bright));
}

// ---- W19: the short history's memory ----
void ShortHistoryGoes() {
  auto& runtime = module::runtime;
  module::seen_light.light = nullptr;  // Update makes no twin of this bar's light
  module::seen_light.device.Reset();
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  const auto there = [](const module::DeviceObjects& objects) {
    int textures = 0;
    for (const auto* target : {&objects.fast_now, &objects.fast_kept, &objects.fast_now_sh.direction, &objects.fast_now_sh.zonal, &objects.fast_kept_sh.direction, &objects.fast_kept_sh.zonal}) {
      textures += target->texture ? 1 : 0;
    }
    return textures;
  };
  const auto present = [&] {
    bounce::Update(&swapchain, {.strength = 1.f, .directional = 1.f});
    runtime.display_width = 3840;  // not the mock's
    runtime.display_height = 2160;
  };
  Open(3840, 2160, 4, true);
  const int before = there(runtime.objects);
  Show(Walk(0, 30., 0., false, false));
  const auto first = runtime.objects.fast_kept.texture;
  for (size_t frame = 1; frame < 130; ++frame) {
    present();
    --runtime.frame;  // Show counts it
    Show(Walk(frame, 30., 0., false, false));
  }
  const bool stays = first && first == runtime.objects.fast_kept.texture;
  const D3D11_TEXTURE2D_DESC desc = {3840, 2160, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, ALL_BINDS, 0, 0};
  Need(module::Prepare(context.Get(), device.Get(), desc, DXGI_FORMAT_R16G16B16A16_FLOAT, 4, false, {}, module::Form::MASK, &runtime.mask) && module::HasShortHistory(context.Get(), &runtime.mask),
       "the mask's march with a history");
  // As under Ray Reconstruction at Full: frames that draw and keep none, some more behind the one that lets the textures go.
  std::array<int, 2> behind = {};
  for (size_t frame = 130; frame < 255; ++frame) {
    present();
    --runtime.frame;
    Shot shot = Walk(frame, 30., 0., false, false);
    shot.history = 0.f;
    Show(shot);
    if (frame == 249 || frame == 250) behind[frame - 249] = there(runtime.objects) + there(runtime.mask);
  }
  runtime.mask = {};
  Show(Walk(255, 30., 0., false, false));
  const Kept again = Keep();
  size_t surfaces = 0;
  size_t starts = 0;
  for (size_t index = 0; index < again.told.size(); ++index) {
    if (again.told[index][0] == 0.f) continue;
    ++surfaces;
    starts += again.light[index] == again.traced[index] && Un(again.counts[index]) == 1.f ? 1 : 0;
  }
  Bar(24, before == 0 && stays && behind == std::array<int, 2>{8, 0} && there(runtime.objects) == 6 && surfaces > 100000 && starts * 100 >= surfaces * 99,
      Text("W19: the short history's textures: %d before a history is kept; the first ones %s after 130 frames with one; %d there after 120 frames without, %d after 121; %d again with one, its trace alone and a count of 1 on %zu of %zu texels",
           before, stays ? "stay" : "do NOT stay", behind[0], behind[1], there(runtime.objects), starts, surfaces));
}

// ---- W15: every caller of the history's test ----
// The history painted by a pattern that tells the right way from the left: 0, 1/3, 2/3, 1 over four texels across and down, 1.
std::array<double, 3> Pattern(int64_t x, int64_t y) { return {static_cast<double>(x & 3) / 3., static_cast<double>(y & 3) / 3., 1.}; }
void PaintPattern() {
  Paint([](UINT x, UINT y) {
    const auto pattern = Pattern(x, y);
    return std::array<float, 3>{static_cast<float>(pattern[0]), static_cast<float>(pattern[1]), 1.f};
  });
}
// What a texel is to read: at this place of the last frame's texels, of those of its own material alone (`materials`: the last frame's,
// empty: all alike), or nothing.
struct Wanted {
  bool judged = false;
  bool nothing = false;
  std::array<double, 2> place = {};
  uint8_t material = 0;
};
// The frame's prepare (Multi-Bounce over a black sun draw) and its Checkerboard against that. {judged, off} of: the prepare; its border texels;
// Checkerboard; its border texels.
using Tally = std::array<std::array<size_t, 2>, 4>;
void Compare(const std::vector<uint8_t>& materials, const std::function<Wanted(size_t)>& wanted_at, Tally* tally) {
  const auto prepared = PreparedWords();
  const auto traced = Read<Half4>(module::runtime.objects.traced.texture.Get());
  const auto across = static_cast<int64_t>(TexelsAcross());
  const auto down = static_cast<int64_t>(prepared.size()) / across;
  const auto turn = static_cast<int64_t>(module::runtime.settings.frame);
  for (size_t index = 0; index < prepared.size(); ++index) {
    const Wanted wanted = wanted_at(index);
    if (!wanted.judged) continue;
    std::array<double, 3> strict = {};
    std::array<double, 3> all = {};
    double weight = (wanted.nothing ? 0. : 1.);
    if (!wanted.nothing) {
      const std::array<int64_t, 2> base = {static_cast<int64_t>(std::floor(wanted.place[0])), static_cast<int64_t>(std::floor(wanted.place[1]))};
      if (base[0] < 0 || base[1] < 0 || base[0] + 1 >= across || base[1] + 1 >= down) continue;
      weight = 0.;
      for (int64_t tap = 0; tap < 4; ++tap) {
        const std::array<int64_t, 2> texel = {base[0] + (tap & 1), base[1] + (tap >> 1)};
        double share = 1.;
        for (size_t axis = 0; axis < 2; ++axis) {
          const double blend = wanted.place[axis] - static_cast<double>(base[axis]);
          share *= (texel[axis] == base[axis] ? 1. - blend : blend);
        }
        const bool same = materials.empty() || materials[static_cast<size_t>(texel[1] * across + texel[0])] == wanted.material;
        const auto pattern = Pattern(texel[0], texel[1]);
        weight += same ? share : 0.;
        for (size_t channel = 0; channel < 3; ++channel) {
          all[channel] += pattern[channel] * share;
          strict[channel] += same ? pattern[channel] * share : 0.;
        }
      }
      for (double& channel : strict) channel /= std::max(weight, 1e-9);
      // At the limits themselves either is right: the prepare takes others below 1 %, Checkerboard keeps above a half.
      if ((weight > 1e-9 && weight < .02) || std::abs(weight - .5) < .02) continue;
    }
    const size_t border = (!wanted.nothing && weight < 1. - 1e-6 ? 1 : 0);
    const auto is_off = [](const std::array<double, 3>& got, const std::array<double, 3>& right, double limit) {
      double apart = 0.;
      for (size_t channel = 0; channel < 3; ++channel) apart = std::max(apart, std::abs(got[channel] - right[channel]));
      return !(apart <= limit);
    };
    const auto light = Colour(prepared[index]);
    auto& prepare = (*tally)[border];
    ++prepare[0];
    // R11G11B10's step below 1 is 1 / 128, cut off; .02 is a place .24 render pixel off on the pattern's slope.
    prepare[1] += is_off({light[0], light[1], light[2]}, (wanted.nothing ? std::array<double, 3>{} : (weight > 0. ? strict : all)), .02) ? 1 : 0;
    const auto x = static_cast<int64_t>(index) % across;
    const auto y = static_cast<int64_t>(index) / across;
    if (((x / 16 + y / 16 + turn) & 1) == 0) continue;
    auto& kept = (*tally)[2 + border];
    ++kept[0];
    const bool keeps = Un(traced[index][3]) < 0.f;
    const bool right = (wanted.nothing || weight <= .5) ? !keeps
                                                       : (keeps && !is_off({Un(traced[index][0]), Un(traced[index][1]), Un(traced[index][2])}, strict, .01));
    kept[1] += right ? 0 : 1;
  }
}
struct CallersSeen {
  std::array<Tally, 6> scenes = {};  // the place, the flat angle, the step, the step in motion, the last view's size, its edge
  bool one_march = false;  // whose textures are the view's: none of the last two (T17)
  bool Good() const {
    constexpr std::array<size_t, 4> LEAST = {5000, 500, 2000, 200};
    bool good = true;
    for (size_t scene = 0; scene < (one_march ? size_t{4} : scenes.size()); ++scene) {
      for (size_t part = 0; part < 4; ++part) {
        const auto& [judged, off] = scenes[scene][part];
        // Only the first scene has a border.
        good = good && off * 100 <= judged && ((part & 1) != 0 && scene != 0 || judged >= LEAST[part]);
      }
    }
    return good;
  }
  std::string Words() const {
    constexpr std::array<const char*, 6> NAMES = {"place", "flat angle", "step", "step in motion", "size", "edge"};
    std::string words;
    for (size_t scene = 0; scene < scenes.size(); ++scene) {
      const auto& of = scenes[scene];
      words += Text("%s%s: prepare %zu/%zu, Checkerboard %zu/%zu", scene == 0 ? "" : "; ", NAMES[scene], of[0][1], of[0][0], of[2][1], of[2][0]);
      if (scene == 0) words += Text(", at borders %zu/%zu, %zu/%zu", of[1][1], of[1][0], of[3][1], of[3][0]);
    }
    return words;
  }
};
CallersSeen EveryCaller() {
  CallersSeen seen = {.one_march = march.on};
  const std::vector<std::pair<int, uint8_t>> columns = {{5, uint8_t{0x11}}, {6, uint8_t{0x31}}, {7, uint8_t{0x01}}, {8, uint8_t{0x21}}};
  constexpr std::array<uint8_t, 4> MATERIALS = {2, 2, 0, 3};  // W6's
  const auto materials_of = [&](const std::vector<Float4>& told) {
    std::vector<uint8_t> materials(told.size());
    std::ranges::transform(told, materials.begin(), [&](const Float4& texel) { return MATERIALS[std::clamp(static_cast<int>(texel[0]) - 5, 0, 3)]; });
    return materials;
  };
  const auto asks = [](Shot shot) {
    shot.traced = true;
    shot.checkerboard = 1.f;
    shot.bounces = 1.f;
    return shot;
  };
  // The place: a plane that moves by a texel each way, under another jitter than the last frame's. By a whole texel across no more than a fifth of a
  // border's four texels is its own, which Checkerboard does not keep; by .4 of one four fifths are, which it keeps.
  for (const float across : {4.f, 1.6f}) {
    Open(3840, 2160, 4);
    const auto moving_plane = [&](size_t frame) {
      Shot shot = Stepped(20., columns);
      shot.flow = {across, 4.f, 0.f, 0.f};
      shot.eye.jitter = (frame & 1) != 0 ? std::array<double, 2>{-.4, .3} : std::array<double, 2>{.4, -.3};
      return shot;
    };
    for (size_t frame = 0; frame < 2; ++frame) Show(moving_plane(frame));
    PaintPattern();
    const auto last = materials_of(Told());
    Show(asks(moving_plane(2)));
    const auto now = materials_of(Told());
    Compare(last, [&](size_t index) {
      return Wanted{.judged = true, .place = {static_cast<double>(index % 960) + (across - .8) / 4., static_cast<double>(index / 960) + (4. + .6) / 4.}, .material = now[index]};
    }, &seen.scenes[0]);
  }
  {
    Open(3840, 2160, 4);
    for (size_t frame = 0; frame < 3; ++frame) Show(Grazing(frame));
    PaintPattern();
    const auto then = rig.last.eye.Constants();
    Show(asks(Grazing(3)));
    const auto now = rig.last.eye.Constants();
    const auto told = Told();
    Compare({}, [&](size_t index) {
      if (told[index][0] != 1.f) return Wanted{};
      const auto ground = OnTheGround(index, now, then);
      return Wanted{.judged = ground.facing >= .04 && ground.facing <= .12 && ground.seen, .place = ground.texel};
    }, &seen.scenes[1]);
  }
  // A step of 5 %: plants keep their history, solids and units do not. One of .15 of the view's height under grass that moves 2 texels: it
  // loses it.
  for (const bool moves : {false, true}) {
    Open(3840, 2160, 4);
    for (size_t frame = 0; frame < 3; ++frame) {
      Shot shot = Stepped(frame < 2 ? 20. : (moves ? 20. + .15 * 20. * 2. / Eye{}.up : 21.), columns);
      if (moves) {
        shot.things = {{5, uint8_t{0x11}}};
        shot.flow = {8.f, 0.f, 0.f, 0.f};
      }
      if (frame == 2) {
        PaintPattern();
        shot = asks(shot);
      }
      Show(shot);
    }
    const auto told = Told();
    Compare({}, [&](size_t index) {
      return Wanted{.judged = true, .nothing = moves || told[index][0] >= 7.f, .place = {static_cast<double>(index % 960), static_cast<double>(index / 960)}};
    }, &seen.scenes[moves ? 3 : 2]);
  }
  // A view half as large reads the large one's picture at the same place, the next one nothing past its own edge.
  if (!seen.one_march) {
    Open(3840, 2160, 4);
    const auto ball = [](bool half_size) {
      Shot shot;
      shot.kind = 2;
      shot.distance = 20.;
      shot.things = {{5, uint8_t{0x01}}};
      if (half_size) {
        shot.eye.width = 1920;
        shot.eye.height = 1080;
      }
      return shot;
    };
    const auto inside = [](size_t index) { return index % 960 >= 2 && index % 960 < 478 && index / 960 >= 2 && index / 960 < 268; };
    for (size_t frame = 0; frame < 3; ++frame) Show(ball(false));
    PaintPattern();
    Show(asks(ball(true)));
    Compare({}, [&](size_t index) {
      return Wanted{.judged = inside(index), .place = {((static_cast<double>(index % 960) * 4. + .5) * 2. - .5) / 4., ((static_cast<double>(index / 960) * 4. + .5) * 2. - .5) / 4.}};
    }, &seen.scenes[4]);
    PaintPattern();
    Shot past = asks(ball(true));
    past.flow = {0.f, 0.f, 1920.f + 8.5f, 1.f};
    Show(past);
    Compare({}, [&](size_t index) { return Wanted{.judged = inside(index), .nothing = true}; }, &seen.scenes[5]);
  }
  return seen;
}
void Callers(bool one_march) {
  module::one_mask = (one_march ? 2 : 0);
  march = {.on = one_march, .resolution = 3.f};
  const CallersSeen seen = EveryCaller();
  Bar(one_march ? 25 : 24, seen.Good(), Text("W15%s: texels that read another history than theirs: ", one_march ? "o" : "") + seen.Words());
  march = {};
  module::one_mask = 0;
}
// The planted faults of light_bounce_history.hlsli, one in each build of a caller (<folder>\<fault>.<entry>.cso, run.ps1 -Callers), W15 or W15o
// with it alone; "none" is the build without a fault and has to pass. 0: each fault seen.
int FaultyCallers(const std::string& folder) {
  struct Caller {
    const char* entry;
    ComPtr<ID3D11PixelShader> module::DeviceObjects::* place;
    bool one_march;
  };
  constexpr std::array<Caller, 4> CALLERS = {Caller{"light_bounce_prepare_motion", &module::DeviceObjects::prepare, false},
                                             Caller{"light_bounce_trace_screen_reach", &module::DeviceObjects::trace, false},
                                             Caller{"light_bounce_prepare_moved", &module::DeviceObjects::prepare_moved, true},
                                             Caller{"light_bounce_trace_open", &module::DeviceObjects::trace_open, true}};
  bounce::SetOwnMotion(&Handed);
  int missed = 0;
  size_t faults = 0;
  for (const auto& file : std::filesystem::directory_iterator(folder)) {
    if (file.path().extension() != ".cso") continue;
    const std::string name = file.path().stem().string();
    const std::string fault = name.substr(0, name.find('.'));
    const auto caller = std::ranges::find_if(CALLERS, [&](const Caller& one) { return name == fault + "." + one.entry; });
    Need(caller != CALLERS.end(), ("a caller for " + name).c_str());
    // The last view's edge and its size: the one march keeps no history of another size.
    if (caller->one_march && (fault == "M107" || fault == "M108")) continue;
    std::ifstream stream(file.path(), std::ios::binary);
    const std::vector<char> code{std::istreambuf_iterator<char>(stream), {}};
    planted.place = caller->place;
    Need(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, planted.shader.ReleaseAndGetAddressOf())), ("the build " + name).c_str());
    module::one_mask = (caller->one_march ? 2 : 0);
    march = {.on = caller->one_march, .resolution = 3.f};
    const CallersSeen seen = EveryCaller();
    const bool right = seen.Good() == (fault == "none");
    std::printf("%s %s in %s: %s\n", right ? (fault == "none" ? "PASS  " : "CAUGHT") : "MISSED", fault.c_str(), caller->entry, seen.Words().c_str());
    missed += right ? 0 : 1;
    faults += fault == "none" ? 0 : 1;
  }
  planted = {};
  march = {};
  module::one_mask = 0;
  std::printf("CALLERS %s: %zu faults planted, %d wrong\n", missed == 0 && faults != 0 ? "PASS" : "FAIL", faults, missed);
  return missed == 0 && faults != 0 ? 0 : 1;
}

#if defined(RENODX_NRD_D3D11)
// ---- W16, W9n: the history with NRD as the denoiser (no cameras told: NRD itself does not run, its texels' pass does) ----
void NrdBorders(bool debug) {
  auto& runtime = module::runtime;
  runtime.nrd = true;
  runtime.rays = false;
  ComPtr<ID3D11InfoQueue> says;
  if (debug) Need(SUCCEEDED(device.As(&says)), "the debug layer");
  const std::vector<std::pair<int, uint8_t>> columns = {{5, uint8_t{0x01}}, {6, uint8_t{0x21}}, {7, uint8_t{0x01}}, {8, uint8_t{0x21}}};
  Open(3840, 2160, 4);
  // Told by their numbers: the layer's text says "is still bound on input", its word for them is only in its own output's brackets.
  constexpr std::array HAZARDS = {
      D3D11_MESSAGE_ID_DEVICE_PSSETSHADERRESOURCES_HAZARD,
      D3D11_MESSAGE_ID_DEVICE_CSSETSHADERRESOURCES_HAZARD,
      D3D11_MESSAGE_ID_DEVICE_OMSETRENDERTARGETS_HAZARD,
      D3D11_MESSAGE_ID_DEVICE_OMSETRENDERTARGETSANDUNORDEREDACCESSVIEWS_HAZARD,
      D3D11_MESSAGE_ID_DEVICE_CSSETUNORDEREDACCESSVIEWS_HAZARD,
  };
  size_t hazards = 0;
  for (size_t frame = 0; frame < 4; ++frame) {
    Shot shot = Stepped(20., columns);
    shot.flow = {2.f, 0.f, 0.f, 0.f};
    shot.traced = true;
    shot.bounces = 1.f;
    if (frame == 3) {
      Need(runtime.objects.nrd != nullptr, "NRD");
      if (runtime.objects.nrd->Texels() == nullptr) {
        Bar(18, false, Text("%s: NRD's last frame left no light for this one's Multi-Bounce", debug ? "W9n" : "W16"));
        runtime.nrd = false;
        return;
      }
      ComPtr<ID3D11Resource> resource;
      runtime.objects.nrd->Texels()->GetResource(&resource);
      ComPtr<ID3D11Texture2D> texture;
      Need(SUCCEEDED(resource.As(&texture)), "their texture");
      auto texels = Read<Half4>(texture.Get());
      for (size_t index = 0; index < texels.size(); ++index) {
        const uint16_t light = ((index % 960) / 240) % 2 != 0 ? packed::XMConvertFloatToHalf(1.f) : uint16_t{0};
        for (size_t channel = 0; channel < 3; ++channel) texels[index][channel] = light;
      }
      context->UpdateSubresource(texture.Get(), 0, nullptr, texels.data(), 960 * 8, 0);
    }
    Show(shot, [&] {
      if (says) says->ClearStoredMessages();
    });
    for (UINT64 index = 0; says && index < says->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      says->GetMessage(index, nullptr, &bytes);
      std::vector<char> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      says->GetMessage(index, message, &bytes);
      if (std::ranges::find(HAZARDS, message->ID) == HAZARDS.end()) continue;
      if (++hazards <= 5) std::printf("  the debug layer: %s\n", message->pDescription);
    }
  }
  if (debug) {
    Bar(18, hazards == 0, Text("W9n: NRD's frames: %zu inputs unbound because their texture became an output", hazards));
  } else {
    const auto told = Told();
    const auto prepared = PreparedWords();
    std::array<size_t, 2> judged = {};
    std::array<size_t, 2> off = {};
    for (size_t index = 0; index < told.size(); ++index) {
      if (index % 960 >= 958) continue;
      const bool unit = ((index % 960) / 240) % 2 != 0;
      const size_t border = (index % 240 == 239 ? 1 : 0);
      ++judged[border];
      off[border] += std::abs(Colour(prepared[index])[0] - (unit ? 1.f : 0.f)) > .01f ? 1 : 0;
    }
    Bar(18, judged[1] == 3 * 540 && off[0] * 100 <= judged[0] && off[1] * 100 <= judged[1],
        Text("W16: NRD's kept light: %zu of %zu texels inside a column and %zu of %zu at a border are not given their own thing's", off[0], judged[0], off[1], judged[1]));
  }
  runtime.nrd = false;
}
#endif

// ---- T13: thin blades under the jitter ----
Shot Meadow(size_t frame, uint8_t stencil) {
  Shot shot;
  shot.kind = 3;
  shot.eye.pitch = DOWN;
  shot.eye.place = {0., 0.25 + 10. * std::sin(DOWN), -10. * std::cos(DOWN)};
  shot.eye.jitter = Jitter(frame);
  shot.things = {{1, uint8_t{0x01}}, {5, stencil}};
  return shot;
}
// `one_march`: last frame's light, moved (light_bounce_prepare_moved), in the place of Multi-Bounce.
void Blades(bool one_march) {
  module::one_mask = (one_march ? 2 : 0);
  march = {.on = one_march, .resolution = 3.f};
  Open(3840, 2160, 4);
  size_t blades = 0;
  size_t dim = 0;
  double least = 1.;
  for (size_t frame = 0; frame < 11; ++frame) {
    Shot shot = Meadow(frame, 0x51);
    shot.bounces = (one_march ? 0.f : 1.f);
    if (frame >= 3) {
      Paint([](UINT, UINT) { return std::array<float, 3>{1.f, 1.f, 1.f}; });
      constexpr Float4 WHITE = {1.f, 1.f, 1.f, 1.f};
      if (one_march) context->ClearRenderTargetView(module::runtime.objects.kept_light.rtv.Get(), WHITE.data());
    }
    Show(shot);
    if (frame < 3) continue;
    const auto told = Told();
    const auto prepared = PreparedWords();
    for (size_t index = 0; index < told.size(); ++index) {
      if (told[index][0] != 5.f) continue;
      const auto light = Colour(prepared[index]);
      ++blades;
      dim += std::abs(light[0] - 1.f) > 1.f / 64.f || std::abs(light[2] - 1.f) > 1.f / 64.f ? 1 : 0;
      least = std::min(least, static_cast<double>(light[0]));
    }
  }
  Bar(one_march ? 25 : 24, blades > 20000 && dim * 1000 <= blades,
      Text("T13%s: %zu of %zu texels of thin blades are not given %s of 1 (least %.3f)", one_march ? "o" : "", dim, blades, one_march ? "the last frame's light" : "Multi-Bounce's light", least));
  march = {};
  module::one_mask = 0;
}

// ---- Bar 25: the one march for GT-VBAO and this bounce (R-745, RENODX_TW_ONE_MASK), its host ----
// Bars written before any number (N's gtv1.md, section 4):
//  T1o near grass, marked, light 1 on every surface, no history, Back-Face Rejection off: the bounce + the open share of the trace = 1 within
//      1 / 32 (a sector) on 99 % of the blades' texels and of the ground's: what covers a direction sends its light, or it is not asked at all.
//  T4  the kept light at its right place within .04 render pixel on 99.9 % of his inner texels, none of them without light; no history asked for.
//  T5  one mask against its test arm of two marches, still camera: the bounce within .5 % a texel from the third frame on.
//  T5c its test arm of two marches with a history: the second starts from the last frame's as the first did: after six frames, the first without a history, a count of 5.
//  T6  a camera cut: V and the bounce of that frame a first frame's, bit for bit, the bounce there; the next frame: a count of 2 everywhere.
//  T8  the Denoiser NRD, or rays: no shared march. T9 the rays' hook installed, the rays off: shared.
//  T8m (RENODX_TW_ONE_MASK 3) the mask alone runs beside NRD's bounce, by the bounce's reach; beside the rays', with NRD saved and Global
//      Illumination off, and with no bounce at all, by the ambient occlusion's own.
//  T8n (bar 18, the same switch) with NRD's bounce drawn: its light at every pixel and its texels' are the ones without that march, bit for bit,
//      and the march ran.
//  T10 no march before the sun draws: today's passes after two frames, a bounce in every frame, no texture made again after that.
//  T11 Ray Reconstruction at Half: V = V without it for the same noise, bit for bit; at Full: V = the trace's own texel within a step.
//      At Full too: the frame after the first finds its light on 99 % of the surface (the resolve keeps the places also without a history); and
//      without Ray Reconstruction, the Denoiser on: V = the denoised texel within a step.
//  T14 blades of grass: V with Back-Face Rejection on is V with it off, bit for bit, and another one than with the blades as solids.
//  T17 a view of 1920 x 1080 in a light buffer of 3840 x 2160, behind two frames of 3840 x 2160: the march's textures are the view's, V and the
//      bounce those of the same view in a light buffer of its own size without a frame before it, bit for bit.
//  T18 a man stands before the wall for 60 frames and is gone, Checkerboard on, Half: 8 frames later at most a quarter of his shade on the ground
//      and the wall, where that was .2 deep or more, is left in V (the model of 12-25, by the depth of the shade: this form .07 to .24, a window
//      of single slices .31 to .80, none .82).
//  W3o, W4o, W5o, W15o, T13o: bar 24's rows with the march's own bindings and its own builds, by the same limits.
Shot Before(size_t frame, double yaw = 0.) {
  Shot shot = Walk(frame, 12., 0., false, false);
  shot.eye.yaw = yaw;
  shot.things.push_back({4, uint8_t{0x01}});
  shot.wall = 1.;
  shot.sun = 1.f;
  return shot;
}
size_t LitTexels(const std::vector<Half4>& traced) {
  return static_cast<size_t>(std::ranges::count_if(traced, [](const Half4& texel) { return Un(texel[0]) > 0.f; }));
}
void OneMarch(const std::function<bool(std::initializer_list<const char*>)>& asked) {
  auto& runtime = module::runtime;
  auto& bridge = twattila::dlaa_bridge::bridge;
  runtime.rays = false;
  runtime.nrd = false;
  module::one_mask = 2;
  march = {.on = true, .resolution = 3.f};
  if (asked({"T5"})) {
    std::array<std::vector<Half4>, 2> traced;
    for (size_t arm = 0; arm < 2; ++arm) {
      module::one_mask = (arm == 0 ? 2 : 1);
      Open(3840, 2160, 4);
      march.noise = 7.f;
      for (size_t frame = 0; frame < 4; ++frame) {
        Shot shot = Before(frame);
        shot.history = 0.f;
        Show(shot);
      }
      traced[arm] = Read<Half4>(runtime.objects.traced.texture.Get());
    }
    march.noise.reset();
    module::one_mask = 2;
    size_t apart = 0;
    for (size_t index = 0; index < traced[0].size(); ++index) apart += std::abs(Un(traced[0][index][0]) - Un(traced[1][index][0])) > 0.005f * Un(traced[1][index][0]) ? 1 : 0;
    Bar(25, apart == 0 && LitTexels(traced[1]) > 10000, Text("T5: %zu texels of the one march's bounce over .5 %% from two marches' (%zu lit)", apart, LitTexels(traced[1])));
  }
  if (asked({"T5c"})) {
    module::one_mask = 1;
    Open(3840, 2160, 4);
    for (size_t frame = 0; frame < 6; ++frame) Show(Before(frame));
    module::one_mask = 2;
    const auto told = Told();
    const auto counts = CountWords();
    size_t surfaces = 0;
    size_t off = 0;
    for (size_t index = 0; index < told.size(); ++index) {
      if (told[index][0] == 0.f) continue;
      ++surfaces;
      off += Un(counts[index]) != 5.f ? 1 : 0;
    }
    Bar(25, surfaces > 100000 && off * 100 <= surfaces, Text("T5c: two marches a frame: %zu of %zu texels without a count of 5 after six frames", off, surfaces));
  }
  if (asked({"T6"})) {
    std::array<std::vector<uint16_t>, 2> open;
    std::array<std::vector<Half4>, 2> traced;
    size_t uncounted = 0;
    size_t surfaces = 0;
    for (size_t arm = 0; arm < 2; ++arm) {
      Open(3840, 2160, 4);
      if (arm == 0) {
        for (size_t frame = 0; frame < 6; ++frame) Show(Before(frame));
      }
      rig.frame = 6;
      Shot cut = Before(6, 0.15);
      cut.checkerboard = 1.f;
      cut.bounces = 1.f;
      cut.cut = arm == 0;
      if (arm == 1) rig.last = cut;
      Show(cut);
      open[arm] = Read<uint16_t>(march.open.texture.Get());
      traced[arm] = Read<Half4>(runtime.objects.traced.texture.Get());
      if (arm == 1) continue;
      cut.cut = false;
      cut.checkerboard = 0.f;
      Show(cut);
      const auto told = Told();
      const auto counts = CountWords();
      for (size_t index = 0; index < told.size(); ++index) {
        surfaces += told[index][0] != 0.f ? 1 : 0;
        uncounted += told[index][0] != 0.f && Un(counts[index]) != 2.f ? 1 : 0;
      }
    }
    Bar(25, open[0] == open[1] && traced[0] == traced[1] && LitTexels(traced[0]) > 10000 && uncounted * 1000 <= surfaces,
        Text("T6: a camera cut: the open share %s, the bounce %s a first frame's (%zu lit); %zu of %zu texels without a count of 2 after it", open[0] == open[1] ? "is" : "is NOT",
             traced[0] == traced[1] ? "is" : "is NOT", LitTexels(traced[0]), uncounted, surfaces));
  }
  if (asked({"T8", "T9"})) {
    Open(3840, 2160, 4);
    module::ray_traced_trace.store(&StandIn);
    runtime.settings.strength = 1.f;
    const auto shared = [&](bool nrd, bool rays) {
      runtime.nrd = nrd;
      runtime.rays = rays;
      bounce::Share(true, {.resolution = 3.f, .strength = 1.f});
      runtime.nrd = false;
      runtime.rays = false;
      return bounce::SharesMask();
    };
    const bool by_nrd = shared(true, false);
    const bool by_rays = shared(false, true);
    Bar(25, !by_nrd && !by_rays, Text("T8: a shared march with NRD: %d, with rays: %d", by_nrd, by_rays));
    Bar(25, shared(false, false), "T9: the rays' hook installed and the rays off: one march");
  }
  if (asked({"T8m"})) {
    module::one_mask = 3;
    Open(3840, 2160, 4);
    runtime.settings.radius = 20.f;
    // Whether the mask runs alone, `beside` a bounce with the bounce's reach (20), else with its own (12.5).
    const auto alone = [&](bool nrd, bool rays, float strength, bool beside) {
      runtime.settings.strength = strength;
      runtime.nrd = nrd;
      runtime.rays = rays;
      bounce::Share(true, {.resolution = 2.f, .strength = 1.f, .radius = 12.5f});
      runtime.nrd = false;
      runtime.rays = false;
      return runtime.mask_alone && !runtime.shares && !bounce::SharesBounce() && bounce::SharesReach() == beside
             && runtime.mask_settings.radius == (beside ? 20.f : 12.5f * runtime.sliders.units_per_metre);
    };
    const bool beside_nrd = alone(true, false, 1.f, true);
    const bool beside_rays = alone(false, true, 1.f, false);
    const bool nrd_saved = alone(true, false, 0.f, false);
    const bool no_bounce = alone(false, false, 0.f, false);
    Bar(25, beside_nrd && beside_rays && nrd_saved && no_bounce,
        Text("T8m: the mask alone beside NRD's bounce: %d, beside the rays': %d, NRD saved and no bounce: %d, no bounce: %d", beside_nrd, beside_rays, nrd_saved, no_bounce));
    module::one_mask = 2;
  }
#if defined(RENODX_NRD_D3D11)
  if (asked({"T8n"})) {
    // No cameras told: NRD itself does not run, its trace's own light is resolved (W16).
    const auto texels_of = [](ID3D11ShaderResourceView* view) {
      Need(view != nullptr, "NRD's light");
      ComPtr<ID3D11Resource> resource;
      view->GetResource(&resource);
      ComPtr<ID3D11Texture2D> texture;
      Need(SUCCEEDED(resource.As(&texture)), "its texture");
      return Read<Half4>(texture.Get());
    };
    std::array<std::vector<Half4>, 2> resolved;
    std::array<std::vector<Half4>, 2> texels;
    bool marched = false;
    ptrdiff_t covered = 0;
    march.resolution = 2.f;
    runtime.nrd = true;
    for (size_t arm = 0; arm < 2; ++arm) {
      module::one_mask = (arm == 0 ? 0 : 3);
      runtime.mask = {};
      Open(3840, 2160, 4);
      runtime.frame = 9000;  // NRD's white noise is the frame's number
      for (size_t frame = 0; frame < 3; ++frame) {
        Shot shot = Before(frame);
        shot.traced = true;
        shot.bounces = 1.f;
        Show(shot);
      }
      if (runtime.objects.nrd == nullptr) break;  // that march took the bounce's own objects: no picture of this arm, the bar falls
      resolved[arm] = texels_of(runtime.objects.nrd->Resolved().Get());
      texels[arm] = texels_of(runtime.objects.nrd->Texels());
      if (arm == 0) continue;
      marched = runtime.mask.before_frame == runtime.frame;
      covered = std::ranges::count_if(Read<uint16_t>(march.open.texture.Get()), [](uint16_t value) { return Un(value) < 0.9f; });
    }
    runtime.nrd = false;
    runtime.mask = {};
    march.resolution = 3.f;
    module::one_mask = 2;
    Bar(18, resolved[0] == resolved[1] && texels[0] == texels[1] && LitTexels(resolved[0]) > 10000 && marched && covered > 10000,
        Text("T8n: NRD's light at the pixels %s, its texels' %s the one without the mask's march beside it (%zu lit); that march ran: %d (%td pixels under .9)",
             resolved[0] == resolved[1] ? "is" : "is NOT", texels[0] == texels[1] ? "is" : "is NOT", LitTexels(resolved[0]), marched, covered));
  }
#endif
  if (asked({"T1o"})) {
    march.resolution = 2.f;
    march.noise = 7.f;
    Open(3840, 2160, 2);
    Shot shot = Meadow(0, 0x51);
    shot.history = 0.f;
    Show(shot);
    constexpr Float4 WHITE = {1.f, 1.f, 1.f, 1.f};
    context->ClearRenderTargetView(runtime.objects.kept_light.rtv.Get(), WHITE.data());
    Show(shot);
    march.noise.reset();
    march.resolution = 3.f;
    const auto told = Told();
    const auto traced = Read<Half4>(runtime.objects.traced.texture.Get());
    const auto share = Read<uint16_t>(runtime.objects.traced_open.texture.Get());
    std::array<size_t, 2> judged = {};  // the blades', the ground's
    std::array<size_t, 2> off = {};
    double least = 1.;
    for (size_t index = 0; index < told.size(); ++index) {
      if (told[index][0] == 0.f) continue;
      const size_t thing = (told[index][0] == 5.f ? 0 : 1);
      const double sum = double{Un(traced[index][1])} + (share[index] / 65535.);
      ++judged[thing];
      off[thing] += std::abs(sum - 1.) <= 1. / 32. ? 0 : 1;
      least = std::min(least, sum);
    }
    Bar(25, judged[0] > 20000 && judged[1] > 20000 && off[0] * 100 <= judged[0] && off[1] * 100 <= judged[1],
        Text("T1o: light 1 everywhere: the bounce + the open share are not 1 on %zu of %zu texels of blades and %zu of %zu of the ground (least %.3f)", off[0], judged[0],
             off[1], judged[1], least));
  }
  if (asked({"T10"})) {
    Open(3840, 2160, 4);
    march.left_out = true;
    size_t dark = 0;
    size_t made_again = 0;
    ComPtr<ID3D11Texture2D> last;
    for (size_t frame = 0; frame < 8; ++frame) {
      Shot shot = Before(frame);
      shot.traced = true;
      Show(shot);
      dark += runtime.objects.traced_frame != runtime.frame || LitTexels(Read<Half4>(runtime.objects.traced.texture.Get())) < 10000 ? 1 : 0;
      made_again += frame >= 4 && last != runtime.objects.traced.texture ? 1 : 0;
      last = runtime.objects.traced.texture;
    }
    march.left_out = false;
    Bar(25, dark == 0 && made_again == 0 && !runtime.shares && runtime.share_refusal.refused,
        Text("T10: without the march before: %zu frames without a bounce, textures made again in %zu, %s", dark, made_again, runtime.shares ? "still SHARED" : "two marches"));
    runtime.share_refusal = {};
  }
  if (asked({"T11"})) {
    // V at Full against the texel it is said to come from.
    const auto steps_off = [](const std::vector<uint16_t>& full, const std::vector<uint16_t>& texels) {
      const auto told = Told();
      size_t apart = 0;
      for (size_t index = 0; index < full.size(); ++index) apart += told[index][0] != 0.f && std::abs(int{full[index]} - int{texels[index]}) > 1 ? 1 : 0;
      return apart;
    };
    std::array<std::vector<uint16_t>, 2> open;
    march.resolution = 2.f;
    for (size_t arm = 0; arm < 2; ++arm) {
      bridge.reconstructing = arm == 0;
      Open(3840, 2160, 2);
      for (size_t frame = 0; frame < 4; ++frame) {
        march.noise = -static_cast<float>(1 + frame);
        Show(Before(frame));
      }
      open[arm] = Read<uint16_t>(march.open.texture.Get());
    }
    march.noise.reset();
    march.resolution = 0.f;
    bridge.reconstructing = true;
    Open(3840, 2160, 1);
    for (size_t frame = 0; frame < 2; ++frame) Show(Before(frame));
    bridge.reconstructing = false;
    const auto full = Read<uint16_t>(march.open.texture.Get());
    // The trace's share is a 16-bit UNORM, V a half and at least 1e-4 (light_bounce_apply.hlsli).
    auto traced_share = Read<uint16_t>(runtime.objects.traced_open.texture.Get());
    for (uint16_t& value : traced_share) value = packed::XMConvertFloatToHalf(std::max(static_cast<float>(value) / 65535.f, 1e-4f));
    const size_t apart = steps_off(full, traced_share);
    // A power of 0 is 1 everywhere, as the trace of an open field: the wall behind him has to be seen in it.
    const auto covered = std::ranges::count_if(full, [](uint16_t value) { return Un(value) < 0.9f; });
    const auto told = Told();
    const auto prepared = PreparedWords();
    size_t surfaces = 0;
    size_t found = 0;
    for (size_t index = 0; index < told.size(); ++index) {
      surfaces += told[index][0] != 0.f ? 1 : 0;
      found += told[index][0] != 0.f && prepared[index] != 0 ? 1 : 0;
    }
    Open(3840, 2160, 1);
    runtime.denoise = true;
    for (size_t frame = 0; frame < 2; ++frame) Show(Before(frame));
    const size_t undenoised = steps_off(Read<uint16_t>(march.open.texture.Get()), Read<uint16_t>(runtime.objects.denoised_open.texture.Get()));
    runtime.denoise = false;
    Bar(25, open[0] == open[1] && apart == 0 && covered > 10000 && found * 100 >= surfaces * 99 && undenoised == 0,
        Text("T11: Ray Reconstruction at Half: V %s the one without it; at Full %zu pixels over a step off the trace's own (%td under .9), the last light found on %zu of %zu; the Denoiser at Full: %zu off its texel",
             open[0] == open[1] ? "is" : "is NOT", apart, static_cast<ptrdiff_t>(covered), found, surfaces, undenoised));
  }
  if (asked({"T14"})) {
    std::array<std::vector<uint16_t>, 3> open;
    march.resolution = 2.f;
    for (size_t arm = 0; arm < 3; ++arm) {
      march.backface = (arm == 1 ? 1.f : 0.f);
      march.noise = 7.f;
      Open(3840, 2160, 2);
      for (size_t frame = 0; frame < 2; ++frame) Show(Meadow(0, arm == 2 ? uint8_t{0x01} : uint8_t{0x51}));
      open[arm] = Read<uint16_t>(march.open.texture.Get());
    }
    march.noise.reset();
    march.backface = 0.f;
    size_t as_solids = 0;
    for (size_t index = 0; index < open[0].size(); ++index) as_solids += open[0][index] != open[2][index] ? 1 : 0;
    Bar(25, open[0] == open[1] && as_solids > 10000, Text("T14: blades of grass: V with Back-Face Rejection on %s the one with it off; %zu pixels other than with the blades as solids", open[0] == open[1] ? "is" : "is NOT", as_solids));
  }
  if (asked({"T17"})) {
    std::array<std::vector<uint16_t>, 2> open;
    std::array<std::vector<Half4>, 2> traced;
    std::array<UINT, 2> wide = {};
    march.resolution = 0.f;
    for (size_t arm = 0; arm < 2; ++arm) {
      Open(3840u >> arm, 2160u >> arm, 1);
      for (size_t frame = 0; arm == 0 && frame < 2; ++frame) Show(Before(frame));
      rig.frame = 0;
      for (size_t frame = 0; frame < 3; ++frame) {
        Shot shot = Before(frame);
        shot.eye.width = 1920;
        shot.eye.height = 1080;
        Show(shot);
      }
      D3D11_TEXTURE2D_DESC desc = {};
      runtime.objects.traced_open.texture->GetDesc(&desc);
      wide[arm] = desc.Width;
      open[arm] = Read<uint16_t>(runtime.objects.history_open[runtime.objects.history_index].texture.Get());
      traced[arm] = Read<Half4>(runtime.objects.traced.texture.Get());
    }
    Bar(25, wide == std::array<UINT, 2>{1920, 1920} && open[0] == open[1] && traced[0] == traced[1] && LitTexels(traced[0]) > 10000,
        Text("T17: a view of 1920 pixels in a light buffer of 3840: the march's textures are %u wide; the open share %s, the bounce %s that of a light buffer of its size", wide[0],
             open[0] == open[1] ? "is" : "is NOT", traced[0] == traced[1] ? "is" : "is NOT"));
  }
  if (asked({"T18"})) {
    constexpr size_t STANDS = 60;
    std::array<std::array<std::vector<uint16_t>, 2>, 2> open;  // without him, with him: his last frame, the 8th without him
    std::array<std::vector<Float4>, 2> told;                   // in his last frame
    march.resolution = 2.f;
    for (size_t arm = 0; arm < 2; ++arm) {
      Open(3840, 2160, 2);
      for (size_t frame = 0; frame < STANDS + 8; ++frame) {
        Shot shot = Before(frame);
        shot.checkerboard = 1.f;
        shot.eye = Walk(frame, 4., 0., false, false).eye;  // from 12 m only some 100 texels are shaded by a fifth
        shot.men_there = (arm == 1 && frame < STANDS) ? 1 : 0;
        Show(shot);
        if (frame + 1 != STANDS && frame + 1 != STANDS + 8) continue;
        open[arm][frame < STANDS ? 0 : 1] = Read<uint16_t>(runtime.objects.history_open[runtime.objects.history_index].texture.Get());
        if (frame < STANDS) told[arm] = Told();
      }
    }
    double shade = 0.;
    double left = 0.;
    size_t judged = 0;
    for (size_t index = 0; index < told[0].size(); ++index) {
      const auto dark = [&](size_t when) { return (int{open[0][when][index]} - int{open[1][when][index]}) / 65535.; };
      if (told[0][index][0] == 0.f || told[0][index][0] != told[1][index][0] || dark(0) < 0.2) continue;
      ++judged;
      shade += dark(0);
      left += dark(1);
    }
    Bar(25, judged > 300 && left <= 0.25 * shade,
        Text("T18: 8 frames after a man is gone %.3f of his shade is left on %zu texels (%.3f deep)", shade > 0. ? left / shade : 1., judged, shade / static_cast<double>(std::max<size_t>(judged, 1))));
  }
  march = {};
  module::one_mask = 0;
  runtime.shares = false;
  runtime.mask_alone = false;
  module::mask_of.store(module::MaskOf::NONE);
}

// `row`: that row alone (a planted fault's; W3 with its middle cells), "debug": W9 on a device with the debug layer, else all.
void Run(const std::string& row) {
  auto& runtime = module::runtime;
  twattila::dlaa_bridge::bridge.nrd_bounce = false;
  bounce::SetOwnMotion(&Handed);
  const auto asked = [&](std::initializer_list<const char*> rows) {
    return row.empty() || std::ranges::any_of(rows, [&](const char* one) { return row == one; });
  };
  if (asked({"W1"})) NothingMoves();
  if (asked({"W2"})) Places(false);
  if (asked({"W3", "W3m", "W3t"})) ForeignLight(!row.empty());
  if (asked({"W3n"})) WithoutStencil();
  if (row.empty()) Reports();
  if (asked({"W4", "W5"})) CountsGoOn(false);
  if (asked({"W6"})) KeptSurfaces();
  if (asked({"W7", "W7b"})) Steps();
  if (asked({"W8"})) WithoutMotion();
  if (asked({"W11"})) Marks();
  if (asked({"W17"})) HistoryFrames();
  if (asked({"W12"})) SmallerView();
  if (asked({"W13", "W14"})) AfterOthers();
  if (asked({"W19"})) ShortHistoryGoes();
  if (asked({"W15"})) Callers(false);
  if (asked({"T13"})) Blades(false);
  if (asked({"W3o"})) ForeignLightOfTheMarch();
  if (asked({"W4o", "W5o"})) CountsGoOn(true);
  if (asked({"W15o"})) Callers(true);
  if (asked({"T13o"})) Blades(true);
  if (asked({"T4"})) Places(true);
  if (asked({"T1o", "T5", "T5c", "T6", "T8", "T8m", "T8n", "T9", "T10", "T11", "T14", "T17", "T18"})) OneMarch(asked);
  if (asked({"W9", "debug"})) SlotsAgain(row == "debug");
#if defined(RENODX_NRD_D3D11)
  if (asked({"W16"})) NrdBorders(false);
  if (row == "debug") NrdBorders(true);
#endif
  MemoryBar();
  bounce::SetOwnMotion(nullptr);
  module::ray_traced_trace.store(nullptr);
  runtime.settings = {};
  runtime.objects = {};
  rig = {};
  resolved = {};
  march = {};
  context->ClearState();
}

}  // namespace moving
