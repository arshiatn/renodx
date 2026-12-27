// The campaign map's sky dome (vs 0x347F3DD9, axes 37.5 units long), which the game hangs at a fixed step from the eye: its own motion
// (motion_past.hlsli MotionPastRigidPlacement) is a direction's. Included by tests.cpp.
//   T-SKY  (part "sky") the recorded dome (RENODX_TW_SKY_MESH: its 1,632 corners, three floats each; not in the repository) through the add-on's
//          own draw and the upscalers' motion pass behind it (aa_dlaa_prepare.cs), with a recording's projection and eye at the campaign's 0.04 units a
//          metre, a new jitter each frame; that pass's motion in every pixel the dome covers (at least 5 % of the picture) against the motion of
//          the pixel's direction in doubles.
//          Bars, written down before the first run. (D3 said "the drawn motion" until that run, 12-27 11:46; Z447's bar, written before it,
//          says the final one.) D1: the camera travelling 0.05, 0.16, 0.27 and 0.6 units a frame aside, 0.27 along the view, and
//          0.16 with a turn of 3 degrees: from the second frame on every pixel known and within 0.01 px (the first: not known). D3: a camera
//          that stands: every pixel "stands" (no motion of its own: the camera's), the motion exactly 0; one that only turns: "stands", within
//          0.01 px. D4: things beside it with axes of 1, 1.5, 37 and 38, of 37.5 along x alone and along all but x, in a battle one of 37.5
//          along all three too: motion and word the bytes of the look-up by place alone. D6: a cut: not known, the frame after it known.
//          CONTROLS: D1 without the sky's branch (at each speed); D2 the eye's travel with the other sign; D3 without the word's line
//          (and its motion is then not 0); D4 the mark at an axis of 1, the first axis asked alone, a battle not asked for; D6 the past not
//          asked for. A report without a bar: how often the look-up by place knows the dome while a camera speeds up to 15.9 units a second in
//          0.3 s and travels on, 60 frames a second.
#pragma once

namespace sky {

constexpr double AXIS = 37.5;
constexpr std::array<double, 3> FROM_EYE = {-0.9175415, 111.42114, 0.5519867};
constexpr std::array<double, 3> PROJECTION = {0.66782, 1.18724, 1.002004};
constexpr Eye START = {.at = {540.18011475, 5.35064459, 238.47225952}, .pitch = -0.5776};
constexpr double PIXEL_BAR = 0.01;
constexpr size_t LEAST_PIXELS = size_t{WIDTH} * HEIGHT / 20;

static Eye eye_now;
static Eye eye_before;
static bool View(ID3D11Buffer*, om::View* view) {
  MakeView(nullptr, view);
  for (size_t axis = 0; axis < 3; ++axis) {
    view->constants.eye[axis] = static_cast<float>(eye_now.at[axis]);
    view->constants.previous_eye[axis] = static_cast<float>(eye_before.at[axis]);
  }
  return true;
}

// The host at the start of a scene; the clock too, so that two hosts get the same frames.
static void StartScene(Host* host, const Row& row) {
  Start(host, row);
  om::internal::make_view.store(&View);
  time_now = 1.f;
  eye_now = START;
  camera_now = Camera(START, PROJECTION);
}
static void BeginSceneFrame(const Eye& eye) {
  eye_before = eye_now;
  eye_now = eye;
  BeginFrame(Camera(eye, PROJECTION), 1.f / 60.f);
}

static Eye Moved(Eye eye, double aside, double ahead, double turn = 0.0) {
  const auto axes = eye.Axes();
  for (size_t axis = 0; axis < 3; ++axis) eye.at[axis] += (aside * axes[0][axis]) + (ahead * axes[2][axis]);
  eye.yaw += turn;
  return eye;
}

// aa_dlaa_prepare.cs behind the frame's draws: the motion the upscalers get, two floats a pixel. Its cameras as the add-on gives them
// (aa.hlsli aa_taa): both take places from this frame's eye, the inverse is of the jittered one.
static std::vector<uint8_t> FinalMotion(ID3D11ComputeShader* prepare, const om::Targets& targets) {
  const auto axes = eye_now.Axes();
  const auto axes_before = eye_before.Axes();
  std::array<float, 24> settings = {1.f / WIDTH, 1.f / HEIGHT, WIDTH, HEIGHT};
  settings[19] = 2.f;  // g_dlaa_debug.w: the scene's own light
  std::array<float, 60> cameras = {};
  std::array<double, 4> travel = {};  // last frame's clip position of this frame's eye, but for z's near plane
  for (size_t axis = 0; axis < 3; ++axis) {
    for (size_t row = 0; row < 4; ++row) {
      const size_t of = std::min<size_t>(row, 2);
      const double scale = (row < 3 ? PROJECTION[row] : 1.0);
      cameras[(row * 4) + axis] = static_cast<float>(scale * axes[of][axis]);
      cameras[32 + (row * 4) + axis] = static_cast<float>(scale * axes_before[of][axis]);
      travel[row] += scale * axes_before[of][axis] * (eye_now.at[axis] - eye_before.at[axis]);
    }
    cameras[16 + (axis * 4)] = static_cast<float>(axes[0][axis] / PROJECTION[0]);
    cameras[16 + (axis * 4) + 1] = static_cast<float>(axes[1][axis] / PROJECTION[1]);
    cameras[16 + (axis * 4) + 3] = static_cast<float>(axes[2][axis] - (axes[0][axis] * camera_jitter[0] / PROJECTION[0]) - (axes[1][axis] * camera_jitter[1] / PROJECTION[1]));
  }
  for (size_t row = 0; row < 4; ++row) cameras[32 + (row * 4) + 3] = static_cast<float>(travel[row] - (row == 2 ? PROJECTION[2] : 0.0));
  cameras[(2 * 4) + 3] = static_cast<float>(-PROJECTION[2]);
  cameras[16 + (3 * 4) + 2] = static_cast<float>(-1.0 / PROJECTION[2]);
  cameras[16 + (3 * 4) + 3] = 1.f;
  const std::array<ComPtr<ID3D11Buffer>, 2> constants = {MakeBuffer(sizeof(settings), D3D11_BIND_CONSTANT_BUFFER, settings.data()),
                                                         MakeBuffer(sizeof(cameras), D3D11_BIND_CONSTANT_BUFFER, cameras.data())};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC DEPTH_DESC = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> depth;
  Require(SUCCEEDED(device->CreateShaderResourceView(depth_texture.Get(), &DEPTH_DESC, depth.GetAddressOf())), "the depth's view");
  constexpr D3D11_TEXTURE2D_DESC MOTION_DESC = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                                .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> motion;
  ComPtr<ID3D11UnorderedAccessView> motion_uav;
  Require(SUCCEEDED(device->CreateTexture2D(&MOTION_DESC, nullptr, motion.GetAddressOf()))
              && SUCCEEDED(device->CreateUnorderedAccessView(motion.Get(), nullptr, motion_uav.GetAddressOf())), "the final motion");
  context->OMSetRenderTargets(0, nullptr, nullptr);
  om::internal::targets_kept.store(false);
  context->CSSetShader(prepare, nullptr, 0);
  context->CSSetConstantBuffers(0, 2, std::array{constants[0].Get(), constants[1].Get()}.data());
  context->CSSetShaderResources(0, 5, std::array<ID3D11ShaderResourceView*, 5>{nullptr, depth.Get(), targets.redrawn.Get(), targets.drawn_motion.Get(), targets.drawn_depth.Get()}.data());
  context->CSSetUnorderedAccessViews(0, 3, std::array<ID3D11UnorderedAccessView*, 3>{nullptr, nullptr, motion_uav.Get()}.data(), nullptr);
  context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
  context->CSSetShaderResources(0, 5, std::array<ID3D11ShaderResourceView*, 5>{}.data());
  context->CSSetUnorderedAccessViews(0, 3, std::array<ID3D11UnorderedAccessView*, 3>{}.data(), nullptr);
  return ReadTexture(motion.Get(), 8);
}

struct Scene {
  std::string name;
  std::vector<Eye> eyes;
  int cut = -1;
};
static Scene Travel(const std::string& name, int frames, const std::function<Eye(const Eye&, int)>& next) {
  Scene scene = {.name = name, .eyes = {START}};
  for (int frame = 1; frame < frames; ++frame) scene.eyes.push_back(next(scene.eyes.back(), frame));
  return scene;
}

struct Seen {
  bool good = true;
  double largest = 0.0;  // px, over the frames after the first but a cut's
  double middle = 0.0;   // the largest of those frames' mean errors
  float standing_motion = 0.f;  // px, the largest motion of the frames whose camera stands
  size_t pixels = SIZE_MAX;
  std::string words;  // by frame: '?' not known, 'K' known, 'S' stands, 'x' mixed
};

static Seen Draw(Host* host, const Row& row, const Scene& scene, const std::vector<float>& mesh) {
  static const auto PREPARE = CompileFile("aa_dlaa_prepare.cs_5_0");
  ComPtr<ID3D11ComputeShader> prepare;
  Require(SUCCEEDED(device->CreateComputeShader(PREPARE.data(), PREPARE.size(), nullptr, prepare.GetAddressOf())), "aa_dlaa_prepare");
  StartScene(host, row);
  const auto corners = static_cast<UINT>(mesh.size() / 3);
  std::vector<float> data(size_t{corners} * host->vertex_stride / 4, 0.5f);
  for (size_t corner = 0; corner < corners; ++corner) {
    float* place = &data[(corner * host->vertex_stride + host->vertex_offsets.at("POSITION0")) / 4];
    std::copy_n(&mesh[corner * 3], 3, place);
    place[3] = 1.f;
  }
  const auto vertices = MakeBuffer(static_cast<UINT>(data.size() * 4), D3D11_BIND_VERTEX_BUFFER, data.data());
  Seen seen;
  camera_jitters = true;
  for (size_t frame = 0; frame < scene.eyes.size(); ++frame) {
    const Eye& eye = scene.eyes[frame];
    BeginSceneFrame(eye);
    cut_told = static_cast<int>(frame) == scene.cut;
    const auto place = [&](size_t axis) { return static_cast<float>(eye.at[axis] + FROM_EYE[axis]); };
    const Rows rows = {AXIS, 0.f, 0.f, place(0), 0.f, AXIS, 0.f, place(1), 0.f, 0.f, AXIS, place(2)};
    const auto instance = MakeBuffer(sizeof(rows), D3D11_BIND_VERTEX_BUFFER, rows.data());
    BindGame(*host, vertices.Get(), instance.Get(), depth_less.Get());
    Command command = MakeCommand(*host, corners, 1, 0);
    bool draw_again = false;
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the dome's draw");
    context->DrawInstanced(corners, 1, 0, 0);
    EndFrame();
    const auto targets = om::Target(context.Get(), frame_number);
    Require(targets.drawn_motion && targets.drawn_depth, "the dome's targets");
    const auto motions = FinalMotion(prepare.Get(), targets);
    ComPtr<ID3D11Resource> stored_resource;
    targets.drawn_depth->GetResource(stored_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> stored_texture;
    Require(SUCCEEDED(stored_resource.As(&stored_texture)), "the drawn depth");
    D3D11_TEXTURE2D_DESC stored_desc = {};
    stored_texture->GetDesc(&stored_desc);
    const UINT word_bytes = (stored_desc.Format == DXGI_FORMAT_R32G32_FLOAT ? 8 : 4);
    const auto stored_depths = ReadTexture(stored_texture.Get(), word_bytes);
    const auto depths = ReadTexture(depth_texture.Get(), 4);

    const auto axes = eye.Axes();
    const auto axes_before = eye_before.Axes();
    std::array<std::array<double, 3>, 3> turn = {};  // a direction of this frame's view in last frame's
    for (size_t to = 0; to < 3; ++to) {
      for (size_t from = 0; from < 3; ++from) {
        for (size_t axis = 0; axis < 3; ++axis) turn[to][from] += axes_before[to][axis] * axes[from][axis];
      }
    }
    std::array<size_t, 3> words = {};  // not known, known, stands
    double largest = 0.0;
    double sum = 0.0;
    float motion_most = 0.f;
    for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
      uint32_t depth = 0;
      std::memcpy(&depth, &depths[at * 4], 4);
      if ((depth & 0xFFFFFFu) == 0xFFFFFFu) continue;
      float stored = 0.f;
      std::memcpy(&stored, &stored_depths[at * word_bytes], 4);
      // -2 or less: drawn, without a motion of its own (dxbc.hpp STANDING_WORD).
      ++words[(stored == 0.f || stored <= -2.f) ? 2 : (stored < 0.f ? 0 : 1)];
      std::array<float, 2> motion = {};
      std::memcpy(motion.data(), &motions[at * 8], 8);
      const double x = ((static_cast<double>(at % WIDTH) + 0.5) / WIDTH * 2.0) - 1.0 - camera_jitter[0];
      const double y = 1.0 - ((static_cast<double>(at / WIDTH) + 0.5) / HEIGHT * 2.0) - camera_jitter[1];
      const std::array<double, 3> direction = {x / PROJECTION[0], y / PROJECTION[1], 1.0};
      const auto before = [&](size_t to) { return (turn[to][0] * direction[0]) + (turn[to][1] * direction[1]) + turn[to][2]; };
      const double off = std::max(std::abs(motion[0] - (((PROJECTION[0] * before(0) / before(2)) - x) * 0.5 * WIDTH)),
                                  std::abs(motion[1] - (((PROJECTION[1] * before(1) / before(2)) - y) * -0.5 * HEIGHT)));
      largest = std::max(largest, (std::isfinite(off) ? off : 1e9));
      sum += off;
      motion_most = std::max({motion_most, std::abs(motion[0]), std::abs(motion[1])});
    }
    const size_t pixels = words[0] + words[1] + words[2];
    const char word = (words[0] == pixels ? '?' : (words[1] == pixels ? 'K' : (words[2] == pixels ? 'S' : 'x')));
    seen.words += word;
    seen.pixels = std::min(seen.pixels, pixels);
    const bool unasked = frame == 0 || cut_told;
    const bool stands = eye.at == eye_before.at;
    const bool still = stands && eye.yaw == eye_before.yaw;
    seen.good = seen.good && pixels >= LEAST_PIXELS && word == (unasked ? '?' : (stands ? 'S' : 'K'));
    if (unasked) continue;
    seen.good = seen.good && largest <= PIXEL_BAR && (!still || motion_most == 0.f);
    if (still) {
      seen.standing_motion = std::max(seen.standing_motion, motion_most);
    }
    seen.largest = std::max(seen.largest, largest);
    seen.middle = std::max(seen.middle, sum / static_cast<double>(std::max<size_t>(pixels, 1)));
  }
  camera_jitters = false;
  cut_told = false;
  return seen;
}

// D4: the motions of things beside the dome, as the draw streams them out over a scroll.
struct Thing {
  float x_axis = 1.f;
  float other_axes = 1.f;
  double place = 0.0;
  double travel = 0.0;  // a frame
};
static std::vector<uint8_t> DrawBeside(Host* host, const std::vector<Thing>& things) {
  StartScene(host, RIGID_SM3);
  std::vector<float> vertex(size_t{host->vertex_stride} / 4 * 3, 0.1f);
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  const auto motions = MakeBuffer(static_cast<UINT>(things.size() * 32), D3D11_BIND_STREAM_OUTPUT);
  std::vector<uint8_t> all;
  for (int frame = 0; frame < 10; ++frame) {
    BeginSceneFrame(Moved(START, 0.27 * frame, 0.0));
    std::vector<Rows> rows;
    for (const auto& [x_axis, other, place, travel] : things) {
      rows.push_back({x_axis, 0.f, 0.f, static_cast<float>(START.at[0] + place + (travel * frame)), 0.f, other, 0.f, 1.f, 0.f, 0.f, other, static_cast<float>(START.at[2] + 20.0)});
    }
    const auto instances = MakeBuffer(static_cast<UINT>(rows.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
    BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
    Command command = MakeCommand(*host, 3, static_cast<UINT>(rows.size()), 0);
    bool draw_again = false;
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the draw beside the dome");
    StreamPoints(host->motions_out.Get(), motions.Get(), static_cast<UINT>(rows.size()), 0);
    EndFrame();
    const auto bytes = ReadBuffer(motions.Get(), static_cast<UINT>(things.size() * 32));
    all.insert(all.end(), bytes.begin(), bytes.end());
  }
  return all;
}

static void Test() {
  char* file = nullptr;
  size_t length = 0;
  _dupenv_s(&file, &length, "RENODX_TW_SKY_MESH");
  const auto bytes = Load(file != nullptr ? file : "");
  std::free(file);
  std::vector<float> mesh(bytes.size() / 4);
  std::memcpy(mesh.data(), bytes.data(), mesh.size() * 4);
  Check(mesh.size() == size_t{1632} * 3, "T-SKY the recorded dome is there (RENODX_TW_SKY_MESH)", std::format("{} corners", mesh.size() / 3));
  if (mesh.size() != size_t{1632} * 3) return;
  twattila::frame_history::campaign_frames.store(1000000);
  twattila::frame_history::campaign_metre.store(0.04f);

  constexpr double DEGREES = std::numbers::pi / 180.0;
  std::vector<Scene> travels;
  for (const double speed : {0.05, 0.16, 0.27, 0.6}) {
    travels.push_back(Travel(std::format("{} units a frame aside", speed), 8, [speed](const Eye& eye, int) { return Moved(eye, speed, 0.0); }));
  }
  travels.push_back(Travel("0.27 units a frame along the view", 8, [](const Eye& eye, int) { return Moved(eye, 0.0, 0.27); }));
  const Scene turning = Travel("0.16 units and 3 degrees a frame", 8, [](const Eye& eye, int) { return Moved(eye, 0.16, 0.0, 3.0 * DEGREES); });
  travels.push_back(turning);
  const Scene stands = Travel("a camera that stands", 4, [](const Eye& eye, int) { return eye; });
  const Scene stops = Travel("a scroll that stops", 8, [](const Eye& eye, int frame) { return (frame < 4 ? Moved(eye, 0.27, 0.0) : eye); });
  const Scene turns = Travel("a camera that only turns, 3 degrees a frame", 4, [](const Eye& eye, int) { return Moved(eye, 0.0, 0.0, 3.0 * DEGREES); });
  Scene cut = Travel("a cut 100 units aside", 8, [](const Eye& eye, int frame) { return Moved(eye, (frame == 4 ? 100.0 : 0.27), 0.0); });
  cut.cut = 4;

  const auto show = [&](Host* host, const Row& row, const Scene& scene, const std::string& name, const std::string& control = "") {
    const Seen seen = Draw(host, row, scene, mesh);
    Check(seen.good == control.empty(), (control.empty() ? "T-SKY " : "CONTROL T-SKY ") + name + " " + scene.name + (control.empty() ? "" : ", " + control + ", must fail"),
          std::format("words {}, off by at most {:.2e} px, {:.2e} in the mean (bar {}), at least {} pixels; the largest motion while the camera stands {:.2e} px",
                      seen.words, seen.largest, seen.middle, PIXEL_BAR, seen.pixels, seen.standing_motion));
    return seen;
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  for (const Scene& scene : travels) show(&host, RIGID_SM3, scene, "D1");
  for (const Scene& scene : {stands, stops, turns}) show(&host, RIGID_SM3, scene, "D3");
  show(&host, RIGID_SM3, cut, "D6");
  for (const Row& row : {Row{"rigid_sm41", "vs_4_1", 0xD830AD9B}, Row{"rigid_blend_sm3", "vs_4_0", 0xB06CB969}}) {
    Host other = MakeHost(row, true, true);
    show(&other, row, turning, "D1 " + row.name);
  }

  const auto changed = [](const std::string& from, const std::string& to) { return MakeHost(RIGID_SM3, true, true, {{from, to}}); };
  const std::string asks = "[branch] if (motion_unit.y != 0u && motion_unit.z != 0u && all(abs(";
  Host by_place = changed(asks, "[branch] if (false && all(abs(");
  for (const Scene& scene : travels) show(&by_place, RIGID_SM3, scene, "D1", "found by its place alone");
  Host other_sign = changed("motion_previous_eye.xyz - motion_eye.xyz;", "motion_eye.xyz - motion_previous_eye.xyz;");
  for (const Scene& scene : travels) show(&other_sign, RIGID_SM3, scene, "D2", "the travel with the other sign");
  Host no_word = changed("motion_stands = all(carried == 0.f);", "");
  const Seen wordless = show(&no_word, RIGID_SM3, stands, "D3", "without the word's line");
  Check(wordless.standing_motion > 0.f, "CONTROL T-SKY D3 without the word's line its motion is not 0 either", std::format("{:.2e} px", wordless.standing_motion));
  Host unasked = changed(asks, "[branch] if (motion_unit.z != 0u && all(abs(");
  show(&unasked, RIGID_SM3, cut, "D6", "the past not asked for");

  std::vector<Thing> things = {{.x_axis = 1.f, .other_axes = 1.f},
                               {.x_axis = 1.5f, .other_axes = 1.5f, .place = 2.0, .travel = 0.02},
                               {.x_axis = 37.f, .other_axes = 37.f, .place = 4.0},
                               {.x_axis = 38.f, .other_axes = 38.f, .place = 6.0},
                               {.x_axis = 37.5f, .other_axes = 1.f, .place = 8.0},
                               {.x_axis = 1.f, .other_axes = 37.5f, .place = 10.0}};
  const auto beside = DrawBeside(&by_place, things);
  Check(DrawBeside(&host, things) == beside, "T-SKY D4 things beside the dome with axes of 1, 1.5, 37 and 38, of 37.5 along x alone and along all but x: the bytes of the look-up by place",
        std::format("{} bytes", beside.size()));
  Host house_mark = changed("MOTION_SKY_AXIS = 37.5f;", "MOTION_SKY_AXIS = 1.f;");
  Check(DrawBeside(&house_mark, things) != beside, "CONTROL T-SKY D4 the mark at an axis of 1 must fail");
  Host first_axis = changed("all(abs(lengths", "(abs(lengths.x");
  Check(DrawBeside(&first_axis, things) != beside, "CONTROL T-SKY D4 the first axis asked alone must fail");

  Host any_world = changed(asks, "[branch] if (motion_unit.y != 0u && all(abs(");
  things.push_back({.x_axis = 37.5f, .other_axes = 37.5f, .place = 12.0});
  twattila::frame_history::campaign_frames.store(0);
  const auto beside_battle = DrawBeside(&by_place, things);
  Check(DrawBeside(&host, things) == beside_battle, "T-SKY D4 as in a battle, one of 37.5 along all three axes too: the bytes of the look-up by place", std::format("{} bytes", beside_battle.size()));
  Check(DrawBeside(&any_world, things) != beside_battle, "CONTROL T-SKY D4 a battle not asked for must fail");
  twattila::frame_history::campaign_frames.store(1000000);

  const Seen speeds_up = Draw(&by_place, RIGID_SM3, Travel("", 40, [](const Eye& eye, int frame) { return Moved(eye, 15.9 / 60.0 * std::min(1.0, frame / 18.0), 0.0); }), mesh);
  std::printf("     by its place alone, a camera that speeds up to 15.9 units a second in 0.3 s, 60 frames a second: known in %td of 39 frames (%s)\n",
              std::ranges::count(speeds_up.words, 'K'), speeds_up.words.c_str());
  twattila::frame_history::campaign_frames.store(0);
}

}  // namespace sky
