// Parts 8-11 of tests.cpp (included after its helpers): the names of the engine values, and the game's shaders patched as it
// creates them, drawn on the GPU beside the game's own with random inputs.
#pragma once

// Every engine value named once: two options on one value multiply each other's write each frame (R-2337d M1).
static void TestValueOwners() {
  const std::string file = __FILE__;
  const std::string folder = file.substr(0, file.find_last_of("\\/")) + "\\..\\..\\src\\games\\twpharaohdynasties\\";
  const auto names_of = [&folder](const char* name) {
    const std::vector<char> bytes = ReadFile(folder + name);
    const std::string text(bytes.begin(), bytes.end());
    std::vector<std::string> names;
    constexpr std::string_view KEY = "{.name = \"";
    for (size_t at = text.find(KEY); at != std::string::npos; at = text.find(KEY, at + 1)) {
      const size_t start = at + KEY.size();
      names.push_back(text.substr(start, text.find('"', start) - start));
    }
    return names;
  };
  const auto sliders = names_of("addon.cpp");
  std::vector<std::string> rows;
  for (const auto& test : more_tests::MoreTests()) {
    for (const auto& tweak : test.option.tweaks) rows.emplace_back(tweak.name);
  }
  int shared = 0;
  for (const auto& name : rows) {
    const bool taken = std::ranges::find(sliders, name) != sliders.end();
    CHECK(!taken, "%s: a Graphics slider's and a More Tests row's", name.c_str());
    shared += taken ? 1 : 0;
  }
  CHECK(sliders.size() > 40 && rows.size() > 300, "%zu sliders' names, %zu rows' names read", sliders.size(), rows.size());
  std::printf("8 %zu engine values of the Graphics sliders, %zu of the More Tests rows, %d in both\n", sliders.size(), rows.size(), shared);
  for (const char* game : {"twpharaohdynasties", "twwarhammer", "twwarhammer2"}) {
    const std::vector<char> bytes = ReadFile(folder + "..\\" + game + "\\more_tests.h");
    const std::string text(bytes.begin(), bytes.end());
    CHECK(text.find("\"GraphicsTest_UNIT_AURA_COLOUR\"") != std::string::npos, "%s: more_tests.h's rows not read", game);
    for (const char* name : {"ALL_UNITS_VISIBLE", "CAMPAIGN_DISPLAY_SHROUD_ENABLED", "campaign_shroud_display_suppress",
                             "campaign_agent_locomotion_speed", "combat_witness_kill_without_animation",
                             "MIN_TRAVEL_DISTANCE_FOR_UNIT_APPROACHING", "SOFT_COLLISION_OBJECT_DEAD_MASS_MODIFIER",
                             "RELEASE_ANIMALS_ON", "RELEASE_ANIMALS_RANGE", "tower_reveal_units_range_mod",
                             "heroes_visibility_in_grid_min_cell_size", "grass_visibility", "FORT_WALL_VISIBILITY_GRID_LOG2",
                             "LOCOMOTIVE_FORCE_ANIMATION_SPEED", "FORCE_SPECIAL_ABILITY_ANIMATIONS", "AEC_LOOK_AHEAD_DIST",
                             "AVOIDANCE_FLY_VS_SIEGE_TOWER_LOOK_AHEAD_DISTANCE",
                             "PRIORITIZE_THE_TARGET_ENTITY_BY_DISTANCE_TO_SQUAD_CENTER_ONLY", "pocket_ladders_max_crowded_value",
                             "crowded_wall_analysis_max_value", "ailp_distance_to_enemy_distance_to_building_threshold",
                             "ENABLE_FAMILY_TREE_INFANT_MORTILITY", "FAMILY_TREE_RANDOM_CHARACTER_FOR_MARRIAGE_MIN_AGE",
                             "FAMILY_TREE_RANDOM_CHARACTER_FOR_MARRIAGE_MAX_AGE", "building_burn_time",
                             "BUILDING_FIRE_PROPAGATION", "building_fire_propagation_obb_additional_distance",
                             "START_EVERY_BUILDING_ON_FIRE", "ESCALATION_BUILDINGS_ON_FIRE",
                             "can_pillagers_manually_target_buildings_with_fire_torch",
                             "can_raiders_manually_target_buildings_with_fire_torch", "grass_fire_area_effect_radius_multiplier",
                             "grass_ignition_threshold", "flamable_grass_height_threshold",
                             "grass_max_ignition_contribution_per_sec", "grass_burnt_colour",
                             "campaign_name_province_outline_colour", "campaign_name_realm_outline_colour"}) {
      CHECK(text.find("\"GraphicsTest_" + std::string(name) + "\"") == std::string::npos, "%s: a More Tests row for %s", game, name);
    }
  }
}

// A game's pixel shader with everything it reads random, drawn as 64 quads into two float targets.
struct RandomDraw {
  static constexpr UINT SIZE = 64;
  static constexpr float SENTINEL = -7.f;

  ComPtr<ID3D11ShaderReflection> reflection;
  ComPtr<ID3D11VertexShader> vertex_shader;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views = std::vector<ComPtr<ID3D11ShaderResourceView>>(32);
  std::vector<ComPtr<ID3D11SamplerState>> samplers = std::vector<ComPtr<ID3D11SamplerState>>(16);
  std::vector<ComPtr<ID3D11Buffer>> buffers = std::vector<ComPtr<ID3D11Buffer>>(14);
  std::array<ComPtr<ID3D11Texture2D>, 2> targets;
  std::array<ComPtr<ID3D11Texture2D>, 2> readbacks;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> target_views;

  bool Open(std::span<const uint8_t> code) {
    if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return false;
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    // The outputs in the inputs' order with their widths, so both signatures pack alike.
    std::string parameters = "uint id : SV_VertexID";
    std::string body;
    bool has_position = false;
    constexpr const char* POSITION = "  position = float4(cell * float2(2, -2) + float2(-1, 1), 0.5, 1);\n";
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(index, &parameter);
      if (parameter.SystemValueType == D3D_NAME_POSITION) {
        parameters += ", out float4 position : SV_Position";
        has_position = true;
        continue;
      }
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      const std::string out = "o" + std::to_string(index);
      const std::string width = std::to_string(std::popcount(static_cast<unsigned>(parameter.Mask)));
      const std::string swizzle = std::string(".xyzw").substr(0, 1 + std::popcount(static_cast<unsigned>(parameter.Mask)));
      const bool integer = parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32;
      parameters += std::string(integer ? ", nointerpolation out uint" : ", out float") + width + " " + out + " : " + parameter.SemanticName
                    + std::to_string(parameter.SemanticIndex);
      body += integer ? "  " + out + " = uint4(quad % 4u, quad % 8u, 3u, 7u)" + swizzle + ";\n"
                      : "  " + out + " = (frac(sin(float4(id, id + 1, id + 2, id + 3) * 12.9898 + " + std::to_string(index)
                            + " * 78.233) * 43758.5453) * 3.0 - 1.0)" + swizzle + ";\n";
    }
    if (!has_position) parameters += ", out float4 position : SV_Position";
    const std::string source =
        "void main(" + parameters + ") {\n  const uint quad = id / 6u;\n  const uint corner = id % 6u;\n"
        "  const float2 offset = float2((corner == 1u || corner == 4u || corner == 5u) ? 1.0 : 0.0, "
        "(corner == 2u || corner == 3u || corner == 5u) ? 1.0 : 0.0);\n"
        "  const float2 cell = (float2(quad % 8u, quad / 8u) + offset) / 8.0;\n" + POSITION + body + "}\n";
    ComPtr<ID3DBlob> compiled;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &compiled, &errors))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
      return false;
    }
    device->CreateVertexShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, &vertex_shader);
    for (size_t index = 0; index < targets.size(); ++index) {
      D3D11_TEXTURE2D_DESC target = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
      device->CreateTexture2D(&target, nullptr, &targets[index]);
      device->CreateRenderTargetView(targets[index].Get(), nullptr, &target_views[index]);
      target.Usage = D3D11_USAGE_STAGING;
      target.BindFlags = 0;
      target.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      device->CreateTexture2D(&target, nullptr, &readbacks[index]);
    }
    return vertex_shader != nullptr;
  }

  // Everything the shader reads, new from `seed`: constants 0-4 (the float2 constant `zeroed` 0), texels 0-1. `named`: every whole-number
  // constant 0 (switches off, no loop of a random length) and each named float constant (all of it) at its value.
  void Fill(uint32_t seed, const char* zeroed = nullptr, std::span<const std::pair<const char*, float>> named = {}) {
    const auto random = [&seed] {
      seed = (seed * 1664525u) + 1013904223u;
      return static_cast<float>(seed >> 8) / 16777216.f;
    };
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        const bool comparison = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
        const D3D11_SAMPLER_DESC sampler = {.Filter = comparison ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                            .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                            .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .ComparisonFunc = D3D11_COMPARISON_LESS, .MaxLOD = D3D11_FLOAT32_MAX};
        device->CreateSamplerState(&sampler, samplers[bind.BindPoint].ReleaseAndGetAddressOf());
        continue;
      }
      // A constant buffer's slot is not a view's: its number may be a texture's too.
      auto* view = (bind.Type == D3D_SIT_CBUFFER) ? nullptr : views[bind.BindPoint].ReleaseAndGetAddressOf();
      if (bind.Type == D3D_SIT_CBUFFER || bind.Type == D3D_SIT_STRUCTURED) {
        D3D11_SHADER_BUFFER_DESC buffer_desc = {};
        reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
        const bool structured = bind.Type == D3D_SIT_STRUCTURED;
        std::vector<float> values(buffer_desc.Size * (structured ? 8 : 1) / 4);
        for (float& value : values) value = random() * 4.f;
        D3D11_SHADER_VARIABLE_DESC variable = {};
        if (zeroed != nullptr && SUCCEEDED(reflection->GetConstantBufferByName(bind.Name)->GetVariableByName(zeroed)->GetDesc(&variable))) {
          std::memset(values.data() + (variable.StartOffset / 4), 0, variable.Size);
        }
        for (UINT member = 0; !named.empty() && !structured && member < buffer_desc.Variables; ++member) {
          auto* const constant = reflection->GetConstantBufferByName(bind.Name)->GetVariableByIndex(member);
          D3D11_SHADER_TYPE_DESC type = {};
          constant->GetDesc(&variable);
          constant->GetType()->GetDesc(&type);
          const auto value = std::ranges::find_if(named, [&](const auto& pair) { return std::string_view(pair.first) == variable.Name; });
          if (type.Type == D3D_SVT_FLOAT && value == named.end()) continue;
          std::fill_n(values.begin() + (variable.StartOffset / 4), variable.Size / 4, (type.Type == D3D_SVT_FLOAT) ? value->second : 0.f);
        }
        if (structured) {
          MakeBuffer(values, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, buffer_desc.Size, nullptr, view);
        } else {
          buffers[bind.BindPoint] = ConstantBuffer(values.data(), static_cast<UINT>(values.size() * 4));
        }
      } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
        std::vector<float> values(64);
        for (float& value : values) value = random();
        const D3D11_SHADER_RESOURCE_VIEW_DESC typed = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                                       .Buffer = {.FirstElement = 0, .NumElements = 16}};
        MakeBuffer(values, 0, 0, &typed, view);
      } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) {
        const D3D11_TEXTURE2D_DESC surface = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                              .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> target;
        device->CreateTexture2D(&surface, nullptr, &texture);
        device->CreateRenderTargetView(texture.Get(), nullptr, &target);
        const float colour[4] = {random(), random(), random(), random()};
        context->ClearRenderTargetView(target.Get(), colour);
        device->CreateShaderResourceView(texture.Get(), nullptr, view);
      } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D) {
        std::vector<float> texels(16 * 16 * 16 * 4);
        for (float& texel : texels) texel = random();
        const D3D11_TEXTURE3D_DESC volume = {.Width = 16, .Height = 16, .Depth = 16, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = 256, .SysMemSlicePitch = 4096};
        ComPtr<ID3D11Texture3D> texture;
        device->CreateTexture3D(&volume, &initial, &texture);
        device->CreateShaderResourceView(texture.Get(), nullptr, view);
      } else {
        // 2D textures as large as the target (Load at the pixel) and single-channel where a comparison sampler may read them.
        const bool cube = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE || bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
        const bool layered = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
        const UINT channels = (bind.NumSamples != 0 && std::string_view(bind.Name).find("hadow") != std::string_view::npos) ? 1 : 4;
        const UINT layers = cube ? 6 : (layered ? 4 : 1);
        std::vector<float> texels(SIZE * SIZE * channels * layers);
        for (float& texel : texels) texel = random();
        std::vector<D3D11_SUBRESOURCE_DATA> initial(layers);
        for (UINT layer = 0; layer < layers; ++layer) {
          initial[layer] = {.pSysMem = texels.data() + (layer * SIZE * SIZE * channels), .SysMemPitch = SIZE * channels * 4};
        }
        const D3D11_TEXTURE2D_DESC surface = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = layers,
                                              .Format = (channels == 1) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT,
                                              .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                              .MiscFlags = cube ? static_cast<UINT>(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u};
        ComPtr<ID3D11Texture2D> texture;
        device->CreateTexture2D(&surface, initial.data(), &texture);
        D3D11_SHADER_RESOURCE_VIEW_DESC array_view = {.Format = surface.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY,
                                                      .TextureCubeArray = {.MipLevels = 1, .NumCubes = 1}};
        device->CreateShaderResourceView(texture.Get(), (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) ? &array_view : nullptr, view);
      }
    }
  }

  // Both targets, 8 floats a pixel; `constants` (none: nothing) at `slot`.
  std::vector<float> Draw(ID3D11PixelShader* pixel_shader, uint32_t slot, const std::array<float, 4>* constants) {
    context->ClearState();
    const float clear[4] = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
    std::array<ID3D11RenderTargetView*, 2> bound_targets;
    for (size_t index = 0; index < targets.size(); ++index) {
      context->ClearRenderTargetView(target_views[index].Get(), clear);
      bound_targets[index] = target_views[index].Get();
    }
    context->OMSetRenderTargets(2, bound_targets.data(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = SIZE, .Height = SIZE, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader, nullptr, 0);
    for (UINT index = 0; index < views.size(); ++index) context->PSSetShaderResources(index, 1, views[index].GetAddressOf());
    for (UINT index = 0; index < samplers.size(); ++index) context->PSSetSamplers(index, 1, samplers[index].GetAddressOf());
    for (UINT index = 0; index < buffers.size(); ++index) context->PSSetConstantBuffers(index, 1, buffers[index].GetAddressOf());
    ComPtr<ID3D11Buffer> own;
    if (constants != nullptr) own = ConstantBuffer(constants->data(), 16);
    context->PSSetConstantBuffers(slot, 1, own.GetAddressOf());
    context->Draw(64 * 6, 0);
    std::vector<float> values(SIZE * SIZE * 8);
    for (size_t index = 0; index < targets.size(); ++index) {
      context->CopyResource(readbacks[index].Get(), targets[index].Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(context->Map(readbacks[index].Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
      for (UINT pixel = 0; pixel < SIZE * SIZE; ++pixel) {
        std::memcpy(&values[(pixel * 8) + (index * 4)],
                    static_cast<const uint8_t*>(mapped.pData) + ((pixel / SIZE) * mapped.RowPitch) + ((pixel % SIZE) * 16), 16);
      }
      context->Unmap(readbacks[index].Get(), 0);
    }
    return values;
  }

 private:
  static void MakeBuffer(const std::vector<float>& values, UINT misc, UINT stride, const D3D11_SHADER_RESOURCE_VIEW_DESC* view_desc,
                         ID3D11ShaderResourceView** view) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = misc, .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &initial, &buffer);
    device->CreateShaderResourceView(buffer.Get(), view_desc, view);
  }
};

static size_t DifferingFloats(const std::vector<float>& a, const std::vector<float>& b) {
  size_t differing = std::max(a.size(), b.size()) - std::min(a.size(), b.size());
  for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) differing += (std::memcmp(&a[i], &b[i], 4) != 0) ? 1 : 0;
  return differing;
}

// The game's shader and its patch, the draw ready. False: a failure, reported.
static bool OpenPatched(const std::string& game_folder, uint32_t hash, auto&& patch, std::vector<char>* game, std::vector<uint8_t>* patched,
                        RandomDraw* draw, ComPtr<ID3D11PixelShader>* game_shader, ComPtr<ID3D11PixelShader>* patched_shader) {
  char name[16];
  std::snprintf(name, sizeof(name), "0x%08X", hash);
  for (const char* model : {".ps_5_0.cso", ".ps_4_1.cso", ".ps_4_0.cso"}) {
    if (game->empty()) *game = ReadFile(game_folder + "\\" + name + model);
  }
  CHECK(!game->empty(), "%s: the cso", name);
  if (game->empty()) return false;
  const std::span<const uint8_t> code(reinterpret_cast<const uint8_t*>(game->data()), game->size());
  *patched = patch(code);
  CHECK(!patched->empty(), "%s: not patched", name);
  if (patched->empty()) return false;
  const bool ready = draw->Open(code) && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, game_shader->GetAddressOf()))
                     && SUCCEEDED(device->CreatePixelShader(patched->data(), patched->size(), nullptr, patched_shader->GetAddressOf()));
  CHECK(ready, "%s: on the device", name);
  return ready;
}

// The instructions of a program, one a line, and how many constant buffers it declares.
static std::pair<std::vector<std::string>, size_t> Instructions(std::span<const uint8_t> code) {
  ComPtr<ID3DBlob> text;
  std::pair<std::vector<std::string>, size_t> result;
  if (FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, &text))) return result;
  std::string line;
  for (const char c : std::string_view(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize())) {
    if (c != '\n') {
      line += c;
      continue;
    }
    const size_t start = line.find_first_not_of(" \r");
    if (start != std::string::npos && !line.substr(start).starts_with("//") && !line.substr(start).starts_with("ps_")) {
      const std::string trimmed = line.substr(start, line.find_last_not_of(" \r") - start + 1);
      if (trimmed.starts_with("dcl_constantbuffer")) ++result.second;
      if (!trimmed.starts_with("dcl_")) result.first.push_back(trimmed);
    }
    line.clear();
  }
  return result;
}

static void TestVfxBrightness(const std::string& game_folder) {
  namespace vfx = twpharaohdynasties::vfx_brightness;
  constexpr std::array<float, 4> AT_ONE = {};
  size_t particles = 0;
  size_t lights = 0;
  size_t compared = 0;
  for (const auto& [hash, kind] : vfx::SHADERS) {
    std::vector<char> game;
    std::vector<uint8_t> patched;
    RandomDraw draw;
    ComPtr<ID3D11PixelShader> game_shader;
    ComPtr<ID3D11PixelShader> patched_shader;
    if (!OpenPatched(game_folder, hash, [kind](std::span<const uint8_t> code) { return vfx::Patch(code, kind); }, &game, &patched, &draw,
                     &game_shader, &patched_shader)) {
      continue;
    }
    const bool particle = kind == vfx::Kind::PARTICLE;
    // The program: the game's and one mad, on the light right before its max with 0, on the particles' colour before the fog's test.
    const auto [before, before_buffers] = Instructions({reinterpret_cast<const uint8_t*>(game.data()), game.size()});
    auto [after, after_buffers] = Instructions(patched);
    const auto mad = std::ranges::find_if(after, [](const std::string& line) { return line.starts_with("mad ") && line.find("cb7[0]") != std::string::npos; });
    bool placed = false;
    if (mad != after.end() && mad + 2 < after.end()) {
      const std::string colour = mad->substr(4, mad->find('.') - 4);
      placed = *mad == "mad " + colour + ".xyz, " + colour + ".xyzx, cb7[0]." + (particle ? "xxxx" : "yyyy") + ", " + colour + ".xyzx"
               && (particle ? ((mad + 1)->starts_with("and ") && (mad + 2)->ends_with("l(0x40000000)") && (*(mad - 1) == "endif"))
                            : (mad + 1)->starts_with("max o0.xyz, " + colour + ".xyzx, l("));
      after.erase(mad);
    }
    CHECK(placed && after == before && after_buffers == before_buffers + 1, "%08X: the program is not the game's and the one mad", hash);

    // Drawn: the game's bits with nothing bound, at 0 and with the other slider alone; a light at 2 twice the game's, exactly.
    size_t lit = 0;
    for (uint32_t seed = 1; seed <= 48 && lit < 64; ++seed) {
      draw.Fill(hash ^ (seed * 0x9E3779B9u));
      const auto reference = draw.Draw(game_shader.Get(), vfx::SLOT, nullptr);
      const size_t unbound = DifferingFloats(draw.Draw(patched_shader.Get(), vfx::SLOT, nullptr), reference);
      const size_t one = DifferingFloats(draw.Draw(patched_shader.Get(), vfx::SLOT, &AT_ONE), reference);
      const std::array<float, 4> other = {particle ? 0.f : 5.f, particle ? 5.f : 0.f, 0.f, 0.f};
      const size_t other_off = DifferingFloats(draw.Draw(patched_shader.Get(), vfx::SLOT, &other), reference);
      CHECK(unbound == 0 && one == 0 && other_off == 0, "%08X seed %u: %zu floats off unbound, %zu at 1, %zu with the other slider", hash, seed,
            unbound, one, other_off);
      const std::array<float, 4> two = {particle ? 1.f : 0.f, particle ? 0.f : 1.f, 0.f, 0.f};
      const auto doubled = draw.Draw(patched_shader.Get(), vfx::SLOT, &two);
      size_t wrong = 0;
      for (size_t at = 0; at + 7 < reference.size(); at += 8) {
        const bool drawn = reference[at + 3] != RandomDraw::SENTINEL;
        for (size_t channel = 0; drawn && channel < 3; ++channel) {
          const float value = reference[at + channel];
          if (!std::isfinite(value) || value == 0.f || value > 1e37f) continue;
          if (particle) {
            lit += (doubled[at + channel] != value) ? 1 : 0;
          } else {
            ++lit;
            wrong += (doubled[at + channel] != 2.f * value) ? 1 : 0;
          }
        }
        wrong += (drawn && std::memcmp(&doubled[at + 3], &reference[at + 3], 4) != 0) ? 1 : 0;
      }
      CHECK(wrong == 0, "%08X seed %u: at 2 %zu values are not the game's x 2 (or its alpha)", hash, seed, wrong);
      compared += reference.size();
    }
    CHECK(lit >= 64, "%08X: CONTROL at 2 changes only %zu values", hash, lit);
    (particle ? particles : lights) += 1;
  }
  std::printf("9 VFX and Fire Brightness: %zu particle and %zu light shaders: the game's program and one mad; the game's bits at 1, unbound and with "
              "the other slider (%zu floats); at 2 the lights exactly twice the game's, the particles changed, alpha kept\n",
              particles, lights, compared);
}

static void TestFogStrength(const std::string& game_folder) {
  namespace fog = twpharaohdynasties::fog_strength;
  size_t shaders = 0;
  size_t clamped = 0;
  double worst = 0.;
  for (const auto& [hash, kind] : fog::SHADERS) {
    std::vector<char> game;
    std::vector<uint8_t> patched;
    RandomDraw draw;
    ComPtr<ID3D11PixelShader> game_shader;
    ComPtr<ID3D11PixelShader> patched_shader;
    if (!OpenPatched(game_folder, hash, [kind](std::span<const uint8_t> code) { return fog::Patch(code, kind); }, &game, &patched, &draw,
                     &game_shader, &patched_shader)) {
      continue;
    }
    size_t judged = 0;
    for (uint32_t seed = 1; seed <= 24 && judged < 256; ++seed) {
      draw.Fill(hash ^ (seed * 0x9E3779B9u));
      const auto reference = draw.Draw(game_shader.Get(), fog::SLOT, nullptr);
      constexpr std::array<float, 4> AT_ONE = {};
      const size_t unbound = DifferingFloats(draw.Draw(patched_shader.Get(), fog::SLOT, nullptr), reference);
      const size_t one = DifferingFloats(draw.Draw(patched_shader.Get(), fog::SLOT, &AT_ONE), reference);
      CHECK(unbound == 0 && one == 0, "%08X seed %u: %zu floats off unbound, %zu at 1", hash, seed, unbound, one);
      for (const float strength : {0.f, 0.5f, 1.5f, 2.f}) {
        const std::array<float, 4> constants = {strength - 1.f, 0.f, 0.f, 0.f};
        const auto values = draw.Draw(patched_shader.Get(), fog::SLOT, &constants);
        size_t wrong = 0;
        for (size_t at = 0; at + 7 < reference.size(); at += 8) {
          if (reference[at + 3] == RandomDraw::SENTINEL) continue;
          for (size_t channel = 0; channel < 3; ++channel) {
            const double in = reference[at + channel];
            const double t = reference[at + ((kind == fog::Kind::TRANSMITTANCE_TARGET) ? 4 + channel : 3)];
            double expected_in = in;
            double expected_t = 0.;
            double read_t = 0.;
            if (kind == fog::Kind::OPACITY_ALPHA) {
              expected_t = std::min(t * strength, std::max(t, 1.));
              read_t = values[at + 3];
            } else {
              // The fog's own colour in / (1 - T) kept: the opacity x the strength, at most 1 (T outside 0-1 is no fog's).
              if (!(t >= 0. && t <= 1.)) continue;
              const double opacity = std::min((1. - t) * strength, 1.);
              expected_in = (t == 1.) ? in * strength : in * opacity / (1. - t);
              expected_t = 1. - opacity;
              read_t = values[at + ((kind == fog::Kind::TRANSMITTANCE_TARGET) ? 4 + channel : 3)];
              clamped += (strength > 1.f && (1. - t) * strength > 1.0001 && in != 0.) ? 1 : 0;
            }
            if (!std::isfinite(in) || !std::isfinite(t) || std::abs(in) > 1e30 || std::abs(t) > 1e30) continue;
            const double error = std::max(std::abs(values[at + channel] - expected_in) / std::max(std::abs(expected_in), 1e-6),
                                          std::abs(read_t - expected_t) / std::max(std::abs(expected_t), 1.));
            worst = std::max(worst, error);
            // Float rounding of 1 - T: small where T nears 1.
            wrong += (error > 1e-5 / std::max(1. - std::min(t, 1.), 1e-2)) ? 1 : 0;
            ++judged;
          }
        }
        CHECK(wrong == 0, "%08X seed %u: at strength %g %zu values off the formula", hash, seed, strength, wrong);
      }
    }
    CHECK(judged > 0, "%08X: nothing judged", hash);
    ++shaders;
  }
  CHECK(clamped > 0, "CONTROL: no pixel where the older form (x the strength alone) goes past the fog's colour");
  std::printf("10 Fog Strength: %zu shaders: the game's bits at 1 and unbound; at 0, 0.5, 1.5 and 2 the opacity x the strength (at most 1) with the "
              "fog's own colour kept (worst relative error %.2g); CONTROL: %zu values where x the strength alone goes past that colour\n",
              shaders, worst, clamped);
}

static void TestFogShadowCopies(const std::string& game_folder, const std::string& built_folder) {
  const float lit = 1.f;
  const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = &lit, .SysMemPitch = 4};
  ComPtr<ID3D11Texture2D> rays;
  ComPtr<ID3D11ShaderResourceView> rays_view;
  device->CreateTexture2D(&desc, &initial, &rays);
  device->CreateShaderResourceView(rays.Get(), nullptr, &rays_view);
  // The game's build, our copy: FOG_SHADERS' in addon.cpp.
  constexpr std::array<std::pair<const char*, const char*>, 4> BUILDS = {{{"0x598C59F3.ps_5_0", "0x598C59F3"}, {"0x3041D79C.ps_5_0", "0x3041D79C"},
                                                                          {"0x14F6BAC1.ps_5_0", "0x14F6BAC1"}, {"0xE2BCC579.ps_4_1", "0x3041D79C"}}};
  for (const auto& [game_name, own_name] : BUILDS) {
    const auto game = ReadFile(game_folder + "\\" + game_name + ".cso");
    const auto own = ReadFile(built_folder + "\\" + own_name + ".cso");
    RandomDraw draw;
    ComPtr<ID3D11PixelShader> game_shader;
    ComPtr<ID3D11PixelShader> own_shader;
    const bool ready = !game.empty() && !own.empty() && draw.Open({reinterpret_cast<const uint8_t*>(game.data()), game.size()})
                       && SUCCEEDED(device->CreatePixelShader(game.data(), game.size(), nullptr, &game_shader))
                       && SUCCEEDED(device->CreatePixelShader(own.data(), own.size(), nullptr, &own_shader));
    CHECK(ready, "%s: the csos on the device", game_name);
    if (!ready) continue;
    size_t judged = 0;
    size_t off = 0;
    size_t any_bit = 0;
    for (uint32_t seed = 1; seed <= 24; ++seed) {
      // The game's shadow march off (g_fog_shadow_strength 0) is the rays' sun open everywhere.
      draw.Fill(seed * 0x9E3779B9u, "g_fog_shadow_strength");
      const auto reference = draw.Draw(game_shader.Get(), 13, nullptr);
      draw.views.resize(44);
      draw.views[43] = rays_view;
      const auto values = draw.Draw(own_shader.Get(), 13, nullptr);
      draw.views[43].Reset();
      for (size_t i = 0; i < reference.size(); ++i) {
        const float a = reference[i];
        const float b = values[i];
        if (a == RandomDraw::SENTINEL || !std::isfinite(a) || a == 0.f) continue;
        ++judged;
        off += (!(std::abs(a - b) <= 1e-3f * std::abs(a))) ? 1 : 0;
      }
      any_bit += DifferingFloats(values, reference);
    }
    CHECK(judged > 10000 && off * 1000 <= judged, "%s: %zu of %zu values off the game's by more than 0.1 %%", game_name, off, judged);
    std::printf("11 Fog Shadows' copy for %s: with the sun open everywhere %zu of %zu values off the game's (its shadow march off) by more than "
                "0.1 %% (%zu floats differ in any bit)\n",
                game_name, off, judged, any_bit);
  }
}

// The share of `values` more than 0.1 % off `reference` (a value that isn't finite on one side alone counts).
static double ShareOff(const std::vector<float>& reference, const std::vector<float>& values) {
  if (reference.size() != values.size() || reference.empty()) return 1.0;
  size_t off = 0;
  for (size_t index = 0; index < reference.size(); ++index) {
    const float a = reference[index];
    const float b = values[index];
    if (std::isfinite(a) != std::isfinite(b)) {
      ++off;
    } else if (std::isfinite(a) && std::abs(a - b) > 1e-3f * std::max(std::abs(a), 1e-3f)) {
      ++off;
    }
  }
  return static_cast<double>(off) / static_cast<double>(reference.size());
}

// A 2D texture of `side` x `side` texels with 1 or 4 `channels`, each `value`(x, y, channel).
static ComPtr<ID3D11ShaderResourceView> MadeTexture(UINT side, UINT channels, auto&& value) {
  std::vector<float> texels;
  for (UINT index = 0; index < side * side * channels; ++index) texels.push_back(value(index / channels % side, index / channels / side, index % channels));
  const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = 1, .ArraySize = 1,
                                     .Format = (channels == 1) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = side * channels * 4};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateTexture2D(&desc, &initial, &texture);
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// A constant value everywhere as a 2D texture: t49's shadow (1: all of the sun's light gone), a baked map far away.
static ComPtr<ID3D11ShaderResourceView> FlatTexture(float value) {
  return MadeTexture(RandomDraw::SIZE, 1, [=](UINT, UINT, UINT) { return value; });
}

// 15: the sun shaders the game draws with Shadows Off (Pharaoh's, and Troy's from its own dump beside `game_folder`'s), as the
// add-ons mark them (SunDraw::shadowless).
static void TestShadowsOff(const std::string& game_folder) {
  using twattila::screen_space_shadows::SunRead;
  constexpr SunRead BARE = {uint8_t{0}, 0.f};
  constexpr SunRead ONCE = {uint8_t{1}, 0.f};
  const std::vector<SunRead> bounce_first = {BARE, ONCE, ONCE, ONCE, ONCE};
  const std::vector<SunRead> bounce_last = {ONCE, ONCE, BARE};
  struct Build {
    const char* hash;
    bool troy;
    const std::vector<SunRead>* reads;  // null: every read of the sun's colour shadowed
  };
  for (const Build& build : {Build{"40BE26E9", false, &bounce_first}, Build{"4CA2F7BA", false, &bounce_first}, Build{"A3EA9117", false, &bounce_first},
                             Build{"46B411BB", false, &bounce_last}, Build{"4F5B587C", false, &bounce_last}, Build{"7B122E81", false, &bounce_last},
                             Build{"0989C3CE", true, nullptr}, Build{"0EFE48EB", true, nullptr}, Build{"464036D6", true, nullptr},
                             Build{"43A9A4D2", true, nullptr}, Build{"B9910A51", true, nullptr}, Build{"D07380B1", true, nullptr}}) {
    const std::string folder = build.troy ? game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso" : game_folder;
    const auto game = ReadFile(folder + "\\0x" + build.hash + ".ps_5_0.cso");
    CHECK(!game.empty(), "Shadows Off %s: the game's cso", build.hash);
    if (game.empty()) continue;
    const std::span<const uint8_t> code(reinterpret_cast<const uint8_t*>(game.data()), game.size());
    // CONTROL, the add-ons before: without the mark no patch, so no shadow of ours.
    CHECK(twattila::screen_space_shadows::internal::Patch(code, false, 3).empty(), "Shadows Off %s: CONTROL patched without the mark", build.hash);
    const auto patched = twattila::screen_space_shadows::internal::Patch(code, false, 3, false, false, true);
    // The reads' rules: Patch takes them with `end_site` (the same patch here: no shadow map, no fog in these) until the shared change.
    const auto ruled = (build.reads == nullptr) ? patched : twattila::screen_space_shadows::internal::Patch(code, false, 3, false, true, true, 0, *build.reads);
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11PixelShader> patched_shader;
    ComPtr<ID3D11PixelShader> ruled_shader;
    device->CreatePixelShader(code.data(), code.size(), nullptr, &shader);
    if (!patched.empty()) device->CreatePixelShader(patched.data(), patched.size(), nullptr, &patched_shader);
    if (!ruled.empty()) device->CreatePixelShader(ruled.data(), ruled.size(), nullptr, &ruled_shader);
    RandomDraw draw;
    const bool ready = shader != nullptr && patched_shader != nullptr && ruled_shader != nullptr && draw.Open(code);
    CHECK(ready, "Shadows Off %s: the shaders (%zu, %zu bytes)", build.hash, patched.size(), ruled.size());
    if (!ready) continue;
    double shadowed = 0.0;
    double ruled_shadowed = 0.0;
    double lit = 0.0;
    double sun = 0.0;  // in the seed that shows it most: a multisampled G-buffer's random material can take no sun
    for (uint32_t seed = 1; seed <= 16; ++seed) {
      // The campaign's flat map (1) skips the whole lighting.
      const std::array<std::pair<const char*, float>, 2> no_sun = {{{"sun_colour", 0.f}, {"g_campaign_flat_map", 0.f}}};
      const std::array<std::pair<const char*, float>, 2> a_sun = {{{"sun_colour", 1e5f}, {"g_campaign_flat_map", 0.f}}};
      draw.views.assign(64, nullptr);
      draw.Fill(seed, nullptr, no_sun);
      const auto dark = draw.Draw(shader.Get(), 13, nullptr);
      draw.Fill(seed, nullptr, a_sun);
      const auto game_lit = draw.Draw(shader.Get(), 13, nullptr);
      draw.views[twattila::screen_space_shadows::internal::MASK_SLOT] = FlatTexture(1.f);
      shadowed = std::max(shadowed, ShareOff(dark, draw.Draw(patched_shader.Get(), 13, nullptr)));
      ruled_shadowed = std::max(ruled_shadowed, ShareOff(dark, draw.Draw(ruled_shader.Get(), 13, nullptr)));
      draw.views[twattila::screen_space_shadows::internal::MASK_SLOT] = FlatTexture(0.f);
      lit = std::max({lit, ShareOff(game_lit, draw.Draw(patched_shader.Get(), 13, nullptr)), ShareOff(game_lit, draw.Draw(ruled_shader.Get(), 13, nullptr))});
      sun = std::max(sun, ShareOff(dark, game_lit));
    }
    CHECK(shadowed <= 1e-3 && ruled_shadowed <= 1e-3, "Shadows Off %s: in full shadow %.4f / %.4f of the values off the picture without the sun", build.hash, shadowed, ruled_shadowed);
    CHECK(lit <= 1e-3, "Shadows Off %s: with no shadow %.4f of the values off the game's", build.hash, lit);
    CHECK(sun > 0.02, "Shadows Off %s: CONTROL the sun changes only %.4f of the values", build.hash, sun);
    std::printf("15 %s %s: in full shadow %.4f (with the reads' rules %.4f) of the values off the picture without the sun, unshadowed %.4f off the "
                "game's; CONTROL the sun changes %.3f\n",
                build.troy ? "Troy" : "Pharaoh", build.hash, shadowed, ruled_shadowed, lit, sun);
  }
}

// 16: the sun shaders of in-game Shadows 1 (the kept baked map alone) and each game's 12 with the per-frame atlas (compared through s2, ALWAYS
// before too): under the rays an ALWAYS sampler at s1 (sun_replace_maps.hpp) takes the baked shadow away, so the rays' is the only one.
// CONTROL: the game's sampler (the add-on before) shadows twice.
static void TestBakedOnly(const std::string& game_folder) {
  const D3D11_SAMPLER_DESC always_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .ComparisonFunc = D3D11_COMPARISON_ALWAYS, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> always;
  device->CreateSamplerState(&always_desc, &always);
  const std::string troy_folder = game_folder + "\\..\\..\\dump_shader_twtroy_pack\\cso";
  struct Build {
    const char* hash;
    bool troy = false;
    bool atlas = false;
  };
  for (const auto& [hash, troy, atlas] : {Build{"5FF8081D"}, Build{"6C317272"}, Build{"8213B16B"}, Build{"C69A7EEB"}, Build{"0F955270"}, Build{"64FD79C8"},
                                   Build{"F883F5B2", false, true}, Build{"FA856110", false, true}, Build{"1549C88A", false, true}, Build{"E238D4C7", false, true},
                                   Build{"24FD1318", false, true}, Build{"6AFC2ACA", false, true}, Build{"C701CDD0", false, true}, Build{"E5A6A379", false, true},
                                   Build{"3323BDCC", false, true}, Build{"47DDD6EE", false, true}, Build{"955658C3", false, true}, Build{"F4E19A48", false, true},
                                   Build{"3120FEA6", true}, Build{"76E178F0", true}, Build{"32FC67C6", true}, Build{"3E215AAC", true}, Build{"A8D1CDD2", true},
                                   Build{"E616A792", true}, Build{"049C3CFB", true, true}, Build{"66D6229E", true, true}, Build{"5B17424A", true, true},
                                   Build{"6D3D2B69", true, true}, Build{"E1707311", true, true}, Build{"5835F96C", true, true}, Build{"2599D799", true, true},
                                   Build{"D38FA7E4", true, true}, Build{"EB98DED2", true, true}, Build{"707B069C", true, true}, Build{"089D1B5B", true, true},
                                   Build{"E885C018", true, true}}) {
    const std::string file = (troy ? troy_folder : game_folder) + "\\0x" + hash;
    auto game = ReadFile(file + ".ps_5_0.cso");
    if (game.empty()) game = ReadFile(file + ".ps_4_1.cso");
    CHECK(!game.empty(), "Shadows 1 %s: the game's cso", hash);
    if (game.empty()) continue;
    const std::span<const uint8_t> code(reinterpret_cast<const uint8_t*>(game.data()), game.size());
    const auto patched = twattila::screen_space_shadows::internal::Patch(code, false, 3);
    // PLANTED FAULT: the campaign's comparisons, the first 5, through s2 (the game's sampler there, everything through s1 ALWAYS).
    const std::span<const uint8_t> whole = patched.empty() ? code : std::span<const uint8_t>(patched);
    auto program = twattila::dxbc::Read(whole);
    size_t moved = 0;
    for (size_t at = 2; at < program.tokens.size() && moved < 5;) {
      const uint32_t token = program.tokens[at];
      const bool custom = (token & 0x7FFu) == twattila::dxbc::OP_CUSTOMDATA;
      const size_t length = std::max(custom ? program.tokens[at + 1] : ((token >> 24) & 0x7Fu), 1u);
      const std::span<uint32_t> instruction = std::span(program.tokens).subspan(at, std::min(length, program.tokens.size() - at));
      at += length;
      if ((token & 0x7FFu) != twattila::dxbc::OP_SAMPLE_C_LZ) continue;
      constexpr std::array<uint32_t, 2> BAKED_SAMPLER = {0x00106000u, 1u};
      const auto sampler = std::ranges::search(instruction, BAKED_SAMPLER);
      if (sampler.empty()) continue;
      sampler[1] = 2;
      ++moved;
    }
    const auto faulty = twattila::dxbc::Write(whole, program);
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11PixelShader> faulty_shader;
    CHECK(!patched.empty() || atlas, "Shadows 1 %s: not patched", hash);
    device->CreatePixelShader(whole.data(), whole.size(), nullptr, &shader);
    if (atlas) device->CreatePixelShader(faulty.data(), faulty.size(), nullptr, &faulty_shader);
    CHECK(!atlas || (moved == 5 && faulty_shader != nullptr), "Shadows 1 %s: PLANTED FAULT not made (%zu comparisons moved)", hash, moved);
    RandomDraw draw;
    const bool ready = shader != nullptr && draw.Open(code);
    CHECK(ready, "Shadows 1 %s: the patched shader (%zu bytes)", hash, patched.size());
    if (!ready) continue;
    // The baked map: the one texture compared (not its directions, tBakedShadowDirs).
    UINT baked_slot = UINT_MAX;
    UINT directions_slot = UINT_MAX;
    UINT atlas_slot = UINT_MAX;
    D3D11_SHADER_DESC desc = {};
    draw.reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      draw.reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_TEXTURE && std::string_view(bind.Name).find("tBakedShadowBuffer") != std::string_view::npos) baked_slot = bind.BindPoint;
      if (bind.Type == D3D_SIT_TEXTURE && std::string_view(bind.Name).find("tBakedShadowDirs") != std::string_view::npos) directions_slot = bind.BindPoint;
      if (bind.Type == D3D_SIT_TEXTURE && std::string_view(bind.Name).find("tShadowBuffer_SM50") != std::string_view::npos) atlas_slot = bind.BindPoint;
    }
    CHECK(directions_slot != UINT_MAX && (atlas_slot != UINT_MAX) == atlas, "Shadows 1 %s: the directions' map at %u, the atlas at %u", hash, directions_slot, atlas_slot);
    if (directions_slot == UINT_MAX || (atlas && atlas_slot == UINT_MAX)) continue;
    CHECK(baked_slot != UINT_MAX, "Shadows 1 %s: no baked map among its textures", hash);
    if (baked_slot == UINT_MAX) continue;
    // The baked map fades with the distance x g_vBakedShadowmapParams.x's size; below 0 (the campaign map) its places come from the
    // directions' map.
    for (const float fade : {-1e-4f, 1e-4f}) {
      double off = 0.0;
      double before = 0.0;  // in the seed that shows it most, as above
      double fault = 0.0;
      for (uint32_t seed = 1; seed <= 16; ++seed) {
        const std::array<std::pair<const char*, float>, 3> a_sun = {{{"sun_colour", 1e5f}, {"g_campaign_flat_map", 0.f}, {"g_vBakedShadowmapParams", fade}}};
        draw.views.assign(64, nullptr);
        draw.Fill(seed, nullptr, a_sun);
        // Every cell its own offset and shear, as the campaign's.
        draw.views[directions_slot] = MadeTexture(4, 4, [&](UINT x, UINT y, UINT channel) {
          return 0.01f * std::sin(static_cast<float>((((((seed * 4) + y) * 4) + x) * 4) + channel) * 12.9898f);
        });
        const auto atlas_sampler = draw.samplers[2];
        if (atlas) draw.samplers[2] = always;
        draw.views[twattila::screen_space_shadows::internal::MASK_SLOT] = FlatTexture(0.f);
        const auto baked = draw.views[baked_slot];
        const auto game_sampler = draw.samplers[1];
        // Both maps flat, one in front of everything and one behind it: a shadow everywhere and none.
        draw.views[baked_slot] = FlatTexture(FLT_MAX);
        const auto unshadowed = draw.Draw(shader.Get(), 13, nullptr);
        draw.views[baked_slot] = FlatTexture(-FLT_MAX);
        const auto twice = draw.Draw(shader.Get(), 13, nullptr);
        draw.samplers[1] = always;
        off = std::max(off, ShareOff(unshadowed, draw.Draw(shader.Get(), 13, nullptr)));
        draw.views[baked_slot] = baked;
        off = std::max(off, ShareOff(unshadowed, draw.Draw(shader.Get(), 13, nullptr)));
        before = std::max(before, ShareOff(unshadowed, twice));
        if (atlas && faulty_shader != nullptr) {
          // The atlas unshadowed by its map now, so what the game's sampler at s2 shadows is the baked map's.
          draw.views[baked_slot] = FlatTexture(-FLT_MAX);
          draw.views[atlas_slot] = FlatTexture(FLT_MAX);
          draw.samplers[2] = atlas_sampler;
          fault = std::max(fault, ShareOff(unshadowed, draw.Draw(faulty_shader.Get(), 13, nullptr)));
        }
        draw.samplers[1] = game_sampler;
        draw.samplers[2] = atlas_sampler;
      }
      const char* const map = (fade < 0.f) ? "campaign" : "battle";
      CHECK(off <= 1e-3, "Shadows 1 %s, %s: %.4f of the values still shadowed by the baked map", hash, map, off);
      CHECK(before > 0.005, "Shadows 1 %s, %s: CONTROL the baked map changes only %.4f of the values", hash, map, before);
      CHECK(!atlas || ((fade < 0.f) ? (fault > 0.005) : (fault <= 1e-3)), "Shadows 1 %s, %s: PLANTED FAULT %.4f of the values", hash, map, fault);
      std::printf("16 %s, %s%s: under the rays %.4f of the values off the picture without the baked shadow; CONTROL with the game's sampler %.3f; "
                  "PLANTED FAULT (the campaign's comparisons at the game's) %.3f\n",
                  hash, map, atlas ? " with the atlas" : "", off, before, fault);
    }
  }
}
