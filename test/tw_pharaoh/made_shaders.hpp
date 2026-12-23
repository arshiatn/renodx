// Part 17 (tests.cpp, included there): every vertex shader the add-ons run in a game shader's place against that shader.

// A texture of random values from 0 to 1, of a slice or an array (R32G32B32A32), or of random ids up to 1000. 512 texels: a noise, smooth, so
// that the rounding of a texel's edge gives no other value.
static ComPtr<ID3D11ShaderResourceView> RandomMap(Random* random, UINT size, UINT slices, bool array, bool integer) {
  std::vector<float> texels(static_cast<size_t>(size) * size * 4 * slices);
  for (size_t index = 0; index < texels.size(); ++index) {
    texels[index] = (*random)(0.f, 1.f);
    if (size == 512) {
      const double x = static_cast<double>((index / 4) % size) * 6.283185307 / size;
      const double y = static_cast<double>((index / 4) / size % size) * 6.283185307 / size;
      texels[index] = static_cast<float>(0.5 + (0.25 * std::sin(x + static_cast<double>(index % 4))) + (0.25 * std::cos(y)));
    }
    if (integer) texels[index] = std::bit_cast<float>(static_cast<uint32_t>(texels[index] * 1000.f));
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = slices,
                                     .Format = integer ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::vector<D3D11_SUBRESOURCE_DATA> initial(slices);
  for (UINT slice = 0; slice < slices; ++slice) initial[slice] = {.pSysMem = &texels[static_cast<size_t>(size) * size * 4 * slice], .SysMemPitch = size * 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateTexture2D(&desc, initial.data(), &texture);
  const D3D11_SHADER_RESOURCE_VIEW_DESC array_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY,
                                                      .Texture2DArray = {.MipLevels = 1, .ArraySize = slices}};
  device->CreateShaderResourceView(texture.Get(), array ? &array_desc : nullptr, &view);
  return view;
}

// The largest distance along an axis between two lists of places (x, y, z and a 4th value each), in metres up to 1 m from the origin, past it by
// the place's largest coordinate (the rounding there: random grass stands up to 7 km off); infinite where one alone is not finite, or the lists'
// sizes differ. A capture's 4th value is its UV: some divide by the vertex's w (1 in the game's meshes, random here), as the
// rasterizer does, the others leave it, so `made` is either all through.
static double PlaceError(const std::vector<float>& game, const std::vector<float>& made, bool capture) {
  if (game.size() != made.size() || game.empty()) return INFINITY;
  double worst = 0.0;
  double worst_divided = 0.0;
  for (size_t index = 0; index < game.size(); ++index) {
    if (index % 4 == 3) continue;
    const double have = made[index];
    for (double* const error : {&worst, &worst_divided}) {
      const float* const place = &game[index & ~size_t{3}];
      const double w = (error == &worst) ? 1.0 : place[3];
      const double want = game[index] / w;
      const double size = std::max(1.0, std::max({std::abs(place[0]), std::abs(place[1]), std::abs(place[2])}) / std::abs(w));
      if (std::isfinite(want) || std::isfinite(have)) *error = std::max(*error, std::isfinite(want) && std::isfinite(have) ? std::abs(want - have) / size : INFINITY);
    }
  }
  return capture ? std::min(worst, worst_divided) : worst;
}

static void TestEveryMade(const std::string& list) {
  // What is elsewhere than the game's on purpose, and how far a texel's edge moves the flames (their noise read at a rounded place).
  struct Exception {
    std::string_view name;
    std::string_view hash;  // empty: any
    double bar;
    const char* reason;
  };
  constexpr std::array<Exception, 6> EXCEPTIONS = {{
      {"rt_capture_campaign_billboard", "", INFINITY, "its card turned to the sun, not the camera"},
      {"rt_capture_far_tree", "", INFINITY, "its card turned to the sun, not the camera"},
      {"rt_capture_rigid_standard_cut_out", "1C4B8681", 0.2, "the palms' sway left out"},
      {"rt_capture_rigid_standard_cut_out", "54D2CFBD", 0.2, "the trees' sway left out"},
      {"motion_grass_vfx_phar_fire_base_2455", "", 0.005, "a texel's edge of its noise"},
      {"motion_grass_vfx_phar_house_flame_80af", "", 0.005, "a texel's edge of its noise"},
  }};
  const D3D11_SAMPLER_DESC wrap_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                        .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&wrap_desc, &wrap_sampler);
  std::ifstream file(list);
  int tested = 0;
  for (std::string line; std::getline(file, line);) {
    std::vector<std::string> field;
    std::stringstream stream(line);
    for (std::string part; std::getline(stream, part, '\t');) field.push_back(part);
    if (field.size() < 7) continue;
    const std::string label = field[0] + " " + field[1] + " " + field[5];
    const bool capture = field[2] == "capture";
    const auto game = ReadFile(field[6]);
    const auto made = ReadFile(field[3]);
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(game.data(), game.size(), IID_PPV_ARGS(&reflection));
    CHECK(reflection != nullptr && !made.empty(), "%s: its csos", label.c_str());
    if (reflection == nullptr || made.empty()) continue;
    std::map<UINT, UINT> last_slot_of;  // the game's texture slot -> last frame's in the version
    for (std::stringstream pairs(field[4] == "-" ? "" : field[4]); pairs.good();) {
      std::string part;
      if (std::getline(pairs, part, ',')) last_slot_of[static_cast<UINT>(std::stoi(part.substr(part.find('=') + 1)))] = static_cast<UINT>(std::stoi(part));
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    double now_error = 0.0;
    double last_error = 0.0;
    double moves = 0.0;
    double control = 0.0;
    size_t finite = 0;
    size_t all = 0;
    for (uint32_t seed = 1; seed <= 12; ++seed) {
      Random random = {.seed = seed * 7919u};
      // Every matrix of the camera the identity: SV_Position is the world position. The vertices lie within 2 m of the origin, the eye 5 m off.
      auto camera = CAMERA;
      for (size_t matrix = 4; matrix <= 84; matrix += 16) {
        for (size_t index = 0; index < 16; ++index) camera[matrix + index] = (index % 5 == 0) ? 1.f : 0.f;
      }
      camera[0] = 3.f;
      camera[1] = 2.f;
      camera[2] = -4.f;
      camera[104] = 20.f + (static_cast<float>(seed) * 3.7f);  // time_in_sec
      auto last_camera = camera;
      last_camera[104] -= (seed % 2 == 0) ? 0.5f : (1.f / 60.f);
      std::vector<ComPtr<ID3D11Buffer>> constants(13);
      std::vector<ComPtr<ID3D11ShaderResourceView>> textures(24);
      std::vector<ComPtr<ID3D11ShaderResourceView>> last_textures(24);
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bind = {};
        reflection->GetResourceBindingDesc(index, &bind);
        if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint != 0) {
          std::vector<float> values(1024);
          for (float& value : values) value = random(0.1f, 1.f);
          auto* const buffer = reflection->GetConstantBufferByName(bind.Name);
          D3D11_SHADER_BUFFER_DESC buffer_desc = {};
          buffer->GetDesc(&buffer_desc);
          for (UINT member = 0; member < buffer_desc.Variables; ++member) {
            D3D11_SHADER_VARIABLE_DESC variable = {};
            D3D11_SHADER_TYPE_DESC type = {};
            buffer->GetVariableByIndex(member)->GetDesc(&variable);
            buffer->GetVariableByIndex(member)->GetType()->GetDesc(&type);
            const std::string_view name(variable.Name);
            const bool is_size = name.find("esolution") != name.npos || name.find("_Size") != name.npos || name.find("animation_texture") != name.npos;
            // Whole numbers (switches) 0, textures' sizes theirs, no level sea.
            if (name == "g_vs_sea_info") {
              std::fill_n(values.begin() + (variable.StartOffset / 4), 4, -1.f);
            } else if (is_size || type.Type != D3D_SVT_FLOAT) {
              std::fill_n(values.begin() + (variable.StartOffset / 4), variable.Size / 4, is_size ? 64.f : 0.f);
            }
          }
          constants[bind.BindPoint] = ConstantBuffer(values.data(), static_cast<UINT>(values.size() * 4));
        } else if (bind.Type == D3D_SIT_TEXTURE) {
          const bool array = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
          const UINT size = (std::string_view(bind.Name).find("Noise") != std::string_view::npos) ? 512 : 64;
          textures[bind.BindPoint] = RandomMap(&random, size, array ? 4 : 1, array, bind.ReturnType == D3D_RETURN_TYPE_UINT);
          last_textures[bind.BindPoint] = last_slot_of.contains(bind.BindPoint) ? RandomMap(&random, size, array ? 4 : 1, array, false) : textures[bind.BindPoint];
        }
      }
      constants[0] = ConstantBuffer(camera.data(), sizeof(camera));
      auto last_constants = constants;
      last_constants[0] = ConstantBuffer(last_camera.data(), sizeof(last_camera));
      // The motion versions' b12: identity rows, last frame's time and this one's, the size; no placement of last frame's.
      std::array<float, 64> motion = {};
      for (size_t row = 0; row < 4; ++row) motion[(row * 4) + row] = motion[16 + (row * 4) + row] = 1.f;
      motion[32] = last_camera[104];
      motion[33] = camera[104];
      motion[34] = 3840.f;
      motion[35] = 2160.f;
      constants[12] = ConstantBuffer(motion.data(), sizeof(motion));
      auto made_textures = textures;
      for (const auto& [slot, last_slot] : last_slot_of) made_textures[last_slot] = last_textures[slot];
      std::vector<float> vertices;
      std::vector<float> shifted;
      constexpr size_t VERTICES = 512;
      for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
        for (UINT parameter = 0; parameter < desc.InputParameters; ++parameter) {
          D3D11_SIGNATURE_PARAMETER_DESC input = {};
          reflection->GetInputParameterDesc(parameter, &input);
          if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
          const std::string name = std::string(input.SemanticName) + std::to_string(input.SemanticIndex);
          for (int component = 0; component < 4; ++component) {
            float value = random(-1.f, 1.f);
            if (name.starts_with("COLOR") || name.starts_with("BLEND") || name == "TEXCOORD0") value = random(0.f, 1.f);
            if (field[5].find("unit") != std::string::npos && name.starts_with("POSITION") && name != "POSITION0") value = random(0.f, 1.f);
            if (name == "POSITION0" && component == 3) value = random(0.5f, 1.5f);
            if (name == "POSITION4" && component == 3) value = random(0.f, 1000.f);
            if (input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) value = std::bit_cast<float>(static_cast<uint32_t>(random(0.f, 8.f)));
            vertices.push_back(value);
            shifted.push_back((name == "POSITION0" && component < 3) ? value + 0.01f : value);
          }
        }
      }
      const auto now = StreamOut(game, "SV_Position", vertices, constants, 0, textures);
      const auto made_now = StreamOut(made, "TEXCOORD", vertices, constants, 0, made_textures);
      now_error = std::max(now_error, PlaceError(now, made_now, capture));
      control = std::max(control, PlaceError(now, StreamOut(made, "TEXCOORD", shifted, constants, 0, made_textures), capture));
      finite += static_cast<size_t>(std::ranges::count_if(now, [](float value) { return std::isfinite(value); }));
      all += now.size();
      if (!capture) {
        const auto last = StreamOut(game, "SV_Position", vertices, last_constants, 0, last_textures);
        last_error = std::max(last_error, PlaceError(last, StreamOut(made, "TEXCOORD", vertices, constants, 1, made_textures), false));
        moves = std::max(moves, PlaceError(now, last, false));
      }
    }
    const auto exception = std::ranges::find_if(EXCEPTIONS, [&](const Exception& entry) { return entry.name == field[5] && (entry.hash.empty() || entry.hash == field[1]); });
    const double bar = (exception != EXCEPTIONS.end()) ? exception->bar : 1e-4;
    CHECK(now_error <= bar && last_error <= bar, "%s: %g off the game's place this frame, %g last frame", label.c_str(), now_error, last_error);
    CHECK(control > 1e-3, "%s: CONTROL 1 cm on its vertices not seen (%g)", label.c_str(), control);
    CHECK(finite * 2 > all, "%s: only %zu of %zu values finite", label.c_str(), finite, all);
    std::printf("17 %s: within %.2g m", label.c_str(), now_error);
    if (!capture) std::printf(", last frame's within %.2g m while the game moves it %.2g m", last_error, moves);
    std::printf("; CONTROL 1 cm: %.2g m%s%s\n", control, exception != EXCEPTIONS.end() ? "; " : "", exception != EXCEPTIONS.end() ? exception->reason : "");
    ++tested;
  }
  CHECK(tested > 100, "every made vertex shader: only %d in the list", tested);
  wrap_sampler.Reset();
}
