/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The see-through layers' own rays through the add-on's table, the bridge and the helper (rt_see_through.hlsl): the cells layers_plates, layers_tree
// and layers_lists of tests.cpp, which includes this. The plates' light, shade and guides by known formulas stand in tw_see_through_rays; none of
// NVIDIA's rooms has a half see-through leaf drawn by a list a pixel, nor the game's leaf words, so these scenes are ours.
//
// The truth of what covers a pixel is the D3D11 rasterizer's: the same corners, each side that the draw has, every fragment into its pixel's list,
// sorted by its distance. (Whether these corners are the game's own is tw_captured_materials' question.) The writers are the game's leaf and its
// grass, with maps of one colour all over, so that the alpha is the same at every mip. The view is a cut-out of a 3840 x 2160 picture of 60 degrees,
// from an eye that the requests name, as the game's.
//
// Bars, written before the first run:
//   layers_plates  five plates of .49, .51, .2, .8 and .35 whose bands overlap, a wall between the third and the fourth in a part of the picture, at
//                  most 4 layers. Inside of the bands (their edges' pixels left out) what is let through within 1e-3 of the list's at every pixel,
//                  the same bytes in every frame. The light is a sum: of all plates together it is each one's alone, less what lies before it, within
//                  1 % and three standard errors for each set of plates that covers 1000 pixels; a standard error is at most 1 %. A pixel without a
//                  layer or with the mark of a draw left out: no answer. No late bounce was asked for, so the layers do without it.
//   layers_tree    the crown with the most leaves of the packs (tw_plant_rays' meshes.py, RENODX_TW_TEST_PLANTS) and a patch of grass whose blades are
//                  there twice, once for each side, before it, 5 and 20 m off, at most 8 layers. What is let through within 2/255 of the list's at
//                  99 % of the pixels that have a list; none without an answer whose eight neighbours have a list too. Then, told without a bar, the
//                  crown with leaves cut out of its cards: the rasterizer mixes the map's mips by the pixel, the rays read one level by their cone.
//   layers_lists   the sun's rays, the torches, the bounced light, the reflections, late light on water and on solid things and the plates in one
//                  frame, 600 times, another alpha for each plate in each: every pixel within 1e-3 of its own frame's.
// The debug layer finds no error in any of them. Faults of the test's own, each must fail its cell: cap (one layer less), end (the wall is not
// told), both (both copies of a blade are met), cull (a leaf from one side alone), old (the frame before is the truth).

struct LayerView {
  static constexpr std::array<float, 3> EYE = {3000.f, 60.f, 1000.f};  // away from all that the scene has; it looks along z
  static constexpr float NEAR_PLANE = 0.1f;
  static constexpr float PIXEL = 2.f * 0.57735027f / 2160.f;
  static constexpr float ACROSS = PIXEL * WIDTH / 2.f;
  static constexpr float DOWN = PIXEL * HEIGHT / 2.f;
  static constexpr std::array<float, 16> PROJECTION = {1.f / ACROSS, 0.f, 0.f, -EYE[0] / ACROSS, 0.f, 1.f / DOWN, 0.f, -EYE[1] / DOWN, 0.f, 0.f, 1.f, -EYE[2] - NEAR_PLANE, 0.f, 0.f, 1.f, -EYE[2]};
  // Of (the picture's place, depth - 1, 1): the place from the eye (rt_positions.cs_5_0.hlsl's rows for a camera at 0).
  static constexpr std::array<float, 16> UNPROJECT = {ACROSS, 0.f, 0.f, 0.f, 0.f, DOWN, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, -1.f / NEAR_PLANE, 0.f};
  static float DepthOf(float along) { return 1.f - (NEAR_PLANE / along); }
};

// One draw of layers: the corners in the world, its writer's case with its maps, its alpha.
struct LayerThing {
  std::vector<std::array<float, 3>> places;
  WriterCase* writer = nullptr;
  uint32_t flags = 0;
  uint32_t alpha = 0;  // of 255
  size_t maps = 0;     // LayerMaps::maps
  bool blades = false;
  bool flat = false;  // the same words at every corner
  std::vector<std::array<float, 2>> uvs;  // the corners', of a map with leaves cut out (LEAF_MAP); empty: the alpha is the same all over
};

class RasterLists {
 public:
  struct Fragment {
    float along = 0.f;  // metres from the eye
    uint32_t thing = 0;
    float alpha = 0.f;
  };
  static constexpr float DISSOLVE = 0.6f;  // the maps' (LayerMaps)

  RasterLists(ID3D11Device* device, ID3D11DeviceContext* context) : device_(device), context_(context) {
    constexpr char PLACES[] = R"(struct Corner { float3 place; float2 uv; };
      StructuredBuffer<Corner> corners : register(t0);
      void main(uint id : SV_VertexID, out float3 place : PLACE, out float2 uv : UV, out float4 clip : SV_Position) {
        place = corners[id].place;
        uv = corners[id].uv;
        clip = float4(place.x / ACROSS, place.y / DOWN, place.z - 0.1f, place.z);
      })";
    constexpr char FRAGMENT[] = R"(struct Node { uint next; float along; uint thing; float alpha; };
      cbuffer Draw : register(b0) { uint thing; uint blades; float alpha; uint mapped; };
      Texture2D<float4> map : register(t0);
      SamplerState filter : register(s0);
      RWStructuredBuffer<Node> nodes : register(u0);
      RWTexture2D<uint> heads : register(u1);
      void main(float3 place : PLACE, float2 uv : UV, float4 at : SV_Position) {
        const float own = (mapped != 0u) ? map.Sample(filter, uv).a : alpha;
        if (own < 1.f / 255.f) return;
        // The game's cut of grass that its camera sees edge-on.
        if (blades != 0u && saturate(2.f * abs(dot(normalize(cross(ddx(place), ddy(place))), normalize(place)))) - DISSOLVE < 0.f) return;
        const uint number = nodes.IncrementCounter();
        Node node = {0u, length(place), thing, own};
        InterlockedExchange(heads[uint2(at.xy)], number, node.next);
        nodes[number] = node;
      })";
    const std::string numbers = std::format("#define ACROSS {:.9f}\n#define DOWN {:.9f}\n#define DISSOLVE {:.9f}\n", LayerView::ACROSS, LayerView::DOWN, DISSOLVE);
    const auto vertex = Scene::Compile((numbers + PLACES).c_str(), "vs_5_0");
    const auto pixel = Scene::Compile((numbers + FRAGMENT).c_str(), "ps_5_0");
    Check(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &vertex_), "the lists' vertex shader");
    Check(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &pixel_), "the lists' pixel shader");
    for (uint32_t flags = 0; flags < sides_.size(); ++flags) {
      const D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = (flags & bridge_api::RT_LAYER_BOTH_SIDES) != 0 ? D3D11_CULL_NONE : D3D11_CULL_BACK,
                                          .FrontCounterClockwise = (flags & bridge_api::RT_LAYER_COUNTER_CLOCKWISE) != 0 ? TRUE : FALSE, .DepthClipEnable = TRUE};
      Check(device->CreateRasterizerState(&desc, &sides_[flags]), "the lists' rasterizer state");
    }
    const D3D11_SAMPLER_DESC filter = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
    Check(device->CreateSamplerState(&filter, &filter_), "the lists' sampler");
    const D3D11_BUFFER_DESC node_desc = {.ByteWidth = NODES * NODE_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = NODE_BYTES};
    Check(device->CreateBuffer(&node_desc, nullptr, &nodes_), "the lists' nodes");
    const D3D11_UNORDERED_ACCESS_VIEW_DESC node_view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = NODES, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
    Check(device->CreateUnorderedAccessView(nodes_.Get(), &node_view, &node_view_), "the lists' nodes' view");
    const D3D11_TEXTURE2D_DESC head_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    Check(device->CreateTexture2D(&head_desc, nullptr, &heads_), "the lists' heads");
    Check(device->CreateUnorderedAccessView(heads_.Get(), nullptr, &head_view_), "the lists' heads' view");
  }

  // Each pixel's fragments, the nearest first.
  std::vector<std::vector<Fragment>> Of(std::span<const LayerThing> things, ID3D11ShaderResourceView* map = nullptr) const {
    constexpr std::array<UINT, 4> NO_NODE = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    context_->ClearUnorderedAccessViewUint(head_view_.Get(), NO_NODE.data());
    const std::array<ID3D11UnorderedAccessView*, 2> views = {node_view_.Get(), head_view_.Get()};
    constexpr std::array<UINT, 2> COUNTS = {0, 0};
    context_->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, 2, views.data(), COUNTS.data());
    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    context_->RSSetViewports(1, &viewport);
    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_.Get(), nullptr, 0);
    context_->GSSetShader(nullptr, nullptr, 0);
    context_->PSSetShader(pixel_.Get(), nullptr, 0);
    for (uint32_t index = 0; index < things.size(); ++index) {
      const LayerThing& thing = things[index];
      std::vector<std::array<float, 5>> given;
      for (size_t corner = 0; corner < thing.places.size(); ++corner) {
        const auto& [x, y, z] = thing.places[corner];
        const std::array<float, 2> uv = (thing.uvs.empty() ? std::array<float, 2>{} : thing.uvs[corner]);
        given.push_back({x - LayerView::EYE[0], y - LayerView::EYE[1], z - LayerView::EYE[2], uv[0], uv[1]});
      }
      const auto corners = MakeBuffer(given.data(), static_cast<UINT>(given.size() * 20), 20);
      ComPtr<ID3D11ShaderResourceView> view;
      Check(device_->CreateShaderResourceView(corners.Get(), nullptr, &view), "the lists' corners' view");
      const std::array<uint32_t, 4> words = {index, thing.blades ? 1u : 0u, std::bit_cast<uint32_t>(static_cast<float>(thing.alpha) / 255.f), thing.uvs.empty() ? 0u : 1u};
      const auto constants = MakeBuffer(words.data(), 16, 0);
      context_->VSSetShaderResources(0, 1, view.GetAddressOf());
      context_->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context_->PSSetShaderResources(0, 1, &map);
      context_->PSSetSamplers(0, 1, filter_.GetAddressOf());
      context_->RSSetState(sides_[thing.flags].Get());
      context_->Draw(static_cast<UINT>(given.size()), 0);
    }
    context_->ClearState();

    const auto nodes = Read(nodes_.Get());
    const auto heads = Read(heads_.Get());
    std::vector<std::vector<Fragment>> lists(size_t{WIDTH} * HEIGHT);
    for (uint32_t pixel = 0; pixel < lists.size(); ++pixel) {
      uint32_t number = 0;
      std::memcpy(&number, heads.first.data() + (size_t{pixel / WIDTH} * heads.second) + (size_t{pixel % WIDTH} * 4), 4);
      while (number != UINT32_MAX) {
        if (number >= NODES) End("the lists have no room");
        std::array<uint32_t, NODE_BYTES / 4> node = {};
        std::memcpy(node.data(), nodes.first.data() + (size_t{number} * NODE_BYTES), NODE_BYTES);
        lists[pixel].push_back({.along = std::bit_cast<float>(node[1]), .thing = node[2], .alpha = std::bit_cast<float>(node[3])});
        number = node[0];
      }
      std::ranges::sort(lists[pixel], {}, &Fragment::along);
    }
    return lists;
  }

  // A texture's or a buffer's bytes and its rows' pitch.
  std::pair<std::vector<uint8_t>, UINT> Read(ID3D11Resource* source) const {
    ComPtr<ID3D11Resource> staging;
    UINT rows = 1;
    if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(source->QueryInterface(IID_PPV_ARGS(&texture)))) {
      D3D11_TEXTURE2D_DESC desc = {};
      texture->GetDesc(&desc);
      rows = desc.Height;
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> copy;
      Check(device_->CreateTexture2D(&desc, nullptr, &copy), "a read-back texture");
      staging = copy;
    } else {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = NODES * NODE_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Buffer> copy;
      Check(device_->CreateBuffer(&desc, nullptr, &copy), "a read-back buffer");
      staging = copy;
    }
    context_->CopyResource(staging.Get(), source);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read-back");
    const auto* const bytes = static_cast<const uint8_t*>(mapped.pData);
    std::pair<std::vector<uint8_t>, UINT> read = {{bytes, bytes + (rows == 1 ? size_t{NODES} * NODE_BYTES : size_t{mapped.RowPitch} * rows)}, mapped.RowPitch};
    context_->Unmap(staging.Get(), 0);
    return read;
  }

 private:
  static constexpr UINT NODES = 4u << 20;
  static constexpr UINT NODE_BYTES = 16;
  // Structured by `stride`; 0: a constant buffer.
  [[nodiscard]] ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT bytes, UINT stride) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = static_cast<UINT>(stride != 0 ? D3D11_BIND_SHADER_RESOURCE : D3D11_BIND_CONSTANT_BUFFER),
                                    .MiscFlags = (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u), .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    Check(device_->CreateBuffer(&desc, &initial, &buffer), "the lists' buffer");
    return buffer;
  }
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<ID3D11VertexShader> vertex_;
  ComPtr<ID3D11PixelShader> pixel_;
  std::array<ComPtr<ID3D11RasterizerState>, 4> sides_;  // by RT_LAYER_*
  ComPtr<ID3D11SamplerState> filter_;
  ComPtr<ID3D11Buffer> nodes_;
  ComPtr<ID3D11UnorderedAccessView> node_view_;
  ComPtr<ID3D11Texture2D> heads_;
  ComPtr<ID3D11UnorderedAccessView> head_view_;
};

class LayerRays {
 public:
  using Lists = std::vector<std::vector<RasterLists::Fragment>>;
  static constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  // The colours of the maps, by LayerThing::maps.
  static constexpr std::array<std::array<uint8_t, 3>, 5> COLOURS = {{{200, 40, 30}, {30, 180, 60}, {40, 60, 210}, {190, 170, 40}, {160, 60, 180}}};

  LayerRays(Scene* scene, const std::filesystem::path& shaders) : lists(scene->device.Get(), scene->context.Get()), scene_(scene), bench_(scene->device.Get(), scene->context.Get(), {}) {
    const auto make = [&](WriterCase* one, uint32_t hash, std::vector<std::pair<size_t, float>> words) {
      one->own_words = std::move(words);
      std::string error;
      const auto writer = std::ranges::find(material::WRITER_FORMS, hash, &material::WriterForm::hash);
      if (writer == material::WRITER_FORMS.end() || !one->Make(&bench_, shaders, *writer, decode_bench::RUNS[0], {}, &error)) End(std::format("the writer 0x{:08X}: {}", hash, error));
    };
    // rt_material.hlsli MaterialDecodeTree and MaterialDecodeGrass: neither faded nor burnt, a leaf's own rows turn nothing.
    make(&leaf, LEAF_WRITER, {{1, 0.f}, {2, 0.f}, {4, 1.f}, {5, 0.f}, {6, 0.f}, {7, 0.f}, {8, 0.f}, {9, 1.f}, {10, 0.f}, {11, 0.f}, {12, 0.f}, {13, 0.f}, {14, 1.f}, {15, 0.f}});
    make(&grass, GRASS_WRITER, {{0, 0.f}});
    maps_.Make(scene->device.Get(), 64, 1);
    house_ = StandingHouse(scene);
    constexpr auto DISSOLVED = static_cast<uint8_t>(RasterLists::DISSOLVE * 255.f);
    maps_.Put(MATERIAL_MAP_DISSOLVE, Flat({DISSOLVED, DISSOLVED, DISSOLVED, 255}));
    maps_.Put(MATERIAL_MAP_NORMAL, Flat({128, 128, 255, 255}));
    maps_.Put(MATERIAL_MAP_GLOSS, Flat({60, 60, 60, 255}));
    maps_.Put(MATERIAL_MAP_SPECULAR, Flat({40, 40, 40, 255}));

    scene->eye = {LayerView::EYE[0], LayerView::EYE[1], LayerView::EYE[2], 1.f};
    scene->view_projection = LayerView::PROJECTION;
    scene->layer_unproject = LayerView::UNPROJECT;
    // No pixel of the picture shows a solid thing. The sun stands high and has no light; the game's ambient light is the same from every side.
    auto& bridge = bridge_api::bridge;
    const std::vector<std::array<float, 4>> nothing(PIXELS);
    scene->context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, nothing.data(), WIDTH * 16, 0);
    std::array<std::array<float, 4>, 16> sun = {};
    sun[0] = {0.f, 1.f, 0.f, 1.f};
    sun[1] = {0.f, 0.f, 0.f, 1.f};
    for (size_t side = 3; side < 9; ++side) sun[side] = {1.f, 1.f, 1.f, 0.f};
    sun[3][3] = 1.f;
    sun[4][3] = 1.f;
    scene->context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, nullptr, sun.data(), sizeof(sun), 0);
  }

  // The add-on's own pictures of the frame: the nearest layer's alpha, the mark of a draw left out, the depth behind them.
  void Show(std::span<const LayerThing> things, const Lists& drawn, const std::function<bool(size_t)>& left_out, const std::function<float(size_t)>& depth) const {
    std::vector<std::array<uint8_t, 2>> alphas(PIXELS);
    std::vector<float> depths(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      depths[pixel] = depth(pixel);
      alphas[pixel] = {static_cast<uint8_t>(drawn[pixel].empty() ? 0l : std::lround(255. * AlphaOf(things, drawn[pixel].front()))), static_cast<uint8_t>(left_out(pixel) ? 255 : 0)};
    }
    auto& bridge = bridge_api::bridge;
    scene_->context->UpdateSubresource(bridge.rt_see_through_alpha.texture.Get(), 0, nullptr, alphas.data(), WIDTH * 2, 0);
    scene_->context->UpdateSubresource(bridge.rt_see_through_depth.texture.Get(), 0, nullptr, depths.data(), WIDTH * 4, 0);
  }

  // One frame with `things`, whose rays start behind the Light Bounce's; `others`: the frame's requests between the two; `path_flags`: beside RT_PATH_TRACING.
  void Frame(std::span<const LayerThing> things, uint32_t path_flags = 0, const std::function<void()>& others = {}) {
    std::vector<Layer> layers;
    for (const LayerThing& thing : things) {
      const auto count = static_cast<uint32_t>(thing.places.size());
      Layer& layer = layers.emplace_back(Layer{.thing = {.instance_corners = count, .places = thing.places, .copies = {thing.writer->copy}, .writer = thing.writer->given.hash, .layout = thing.writer->given.layout}, .flags = thing.flags});
      for (uint32_t corner = 0; corner < count; ++corner) {
        auto& words = layer.thing.corners.emplace_back(thing.writer->given.corners[thing.flat ? 0 : corner % 3]);
        using DirectX::PackedVector::XMConvertFloatToHalf;
        if (!thing.uvs.empty()) words[0] = XMConvertFloatToHalf(thing.uvs[corner][0]) | (uint32_t{XMConvertFloatToHalf(thing.uvs[corner][1])} << 16u);  // rt_material_inputs.hpp LEAF_INPUTS
      }
      const auto& view = views_.try_emplace({thing.maps, thing.alpha}).first->second;
      if (!view) views_[{thing.maps, thing.alpha}] = Flat({COLOURS[thing.maps][0], COLOURS[thing.maps][1], COLOURS[thing.maps][2], static_cast<uint8_t>(thing.alpha)});
      layer.bind = [this, &thing] {
        // The stream output of the layer before is bound yet, and would take what this draws.
        scene_->context->SOSetTargets(0, nullptr, nullptr);
        scene_->context->GSSetShader(nullptr, nullptr, 0);
        thing.writer->colour = views_[{thing.maps, thing.alpha}].Get();
        thing.writer->DrawGame(scene_, &bench_, maps_, nullptr, nullptr);
      };
    }
    scene_->behind_trace = [&] {
      if (!scene_->torches.empty() && !bridge_api::TraceDi(scene_->context.Get(), {.frame = scene_->frame, .width = WIDTH, .height = HEIGHT, .di_flags = bridge_api::RT_DI_LIGHTS})) End("the torches were not traced");
      if (!bridge_api::TraceBounce(scene_->context.Get(), {.frame = scene_->frame, .width = WIDTH, .height = HEIGHT, .bounce_width = WIDTH / 2, .bounce_height = HEIGHT / 2, .scale = 2, .rays = 1, .range = 50.f,
                                                           .view_projection = scene_->view_projection, .eye = scene_->eye, .path_flags = bridge_api::RT_PATH_TRACING | path_flags})) {
        End("the bounce light was not traced");
      }
      if (others) others();
      // As the add-on before its request: no answer.
      static const std::vector<uint16_t> NO_ANSWER(PIXELS * 4, DirectX::PackedVector::XMConvertFloatToHalf(-1.f));
      scene_->context->UpdateSubresource(bridge_api::bridge.rt_see_through.texture.Get(), 0, nullptr, NO_ANSWER.data(), WIDTH * 8, 0);
      scene_->TraceLayers(layers, {});
    };
    if (!scene_->Trace(house_, 5)) End(std::format("frame {} was not traced: {}", scene_->frame, bridge_api::bridge.status));
    scene_->behind_trace = {};
    ++scene_->frame;
  }

  // The layers' light and what they let through; below 0: no answer.
  [[nodiscard]] std::vector<std::array<float, 4>> Answer() const {
    const auto [bytes, pitch] = lists.Read(bridge_api::bridge.rt_see_through.texture.Get());
    std::vector<std::array<float, 4>> answer(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      std::array<uint16_t, 4> halves = {};
      std::memcpy(halves.data(), bytes.data() + (pixel / WIDTH * pitch) + (pixel % WIDTH * 8), 8);
      for (size_t channel = 0; channel < 4; ++channel) answer[pixel][channel] = DirectX::PackedVector::XMConvertHalfToFloat(halves[channel]);
    }
    return answer;
  }

  // Frames until every pixel that `drawn` has a layer at is answered or no more come: the textures are on the card from then on.
  void Wait(std::span<const LayerThing> things, const Lists& drawn, uint32_t path_flags = 0) {
    constexpr uint32_t FRAMES = 600;
    ptrdiff_t missing = 0;
    for (uint32_t tries = 0; tries < FRAMES; ++tries) {
      Frame(things, path_flags);
      Sleep(5);
      if (tries % 10 != 9) continue;
      const auto answer = Answer();
      missing = 0;
      size_t asked = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        asked += drawn[pixel].empty() ? 0 : 1;
        missing += (!drawn[pixel].empty() && answer[pixel][3] < 0.f) ? 1 : 0;
      }
      if (static_cast<double>(missing) <= 0.01 * static_cast<double>(asked)) {
        std::printf("  the layers' materials came after %u frames\n", tries + 1);
        return;
      }
    }
    End(std::format("{} pixels have no answer after {} frames: {}", missing, FRAMES, bridge_api::bridge.shared->rt_status));
  }

  // Of a frame whose things are drawn where the lists' stood, with alphas of their own.
  static double AlphaOf(std::span<const LayerThing> things, const RasterLists::Fragment& fragment) {
    const LayerThing& thing = things[fragment.thing];
    return thing.uvs.empty() ? thing.alpha / 255. : fragment.alpha;
  }
  // What is let through, and the layers it took.
  static std::pair<double, uint32_t> Through(std::span<const LayerThing> things, std::span<const RasterLists::Fragment> list, uint32_t cap) {
    double through = 1.;
    uint32_t layers = 0;
    for (const auto& fragment : list) {
      if (layers == cap || through <= 1. / 256.) break;
      through *= 1. - AlphaOf(things, fragment);
      ++layers;
    }
    return {through, layers};
  }

  // Leaves cut out of a card, 4 x 4 of them, each mip the mean of the finer one's four texels.
  static constexpr size_t LEAF_MAP = 4;
  static constexpr uint32_t LEAF_MAP_ALPHA = 256;  // the map's name in `views_`: no thing without a map has it
  [[nodiscard]] ID3D11ShaderResourceView* LeafMap() {
    auto& view = views_[{LEAF_MAP, LEAF_MAP_ALPHA}];
    if (view) return view.Get();
    std::vector<std::vector<std::array<uint8_t, 4>>> mips;
    std::vector<D3D11_SUBRESOURCE_DATA> data;
    std::vector<double> alphas(size_t{LEAF_SIDE} * LEAF_SIDE);
    for (size_t texel = 0; texel < alphas.size(); ++texel) {
      const double x = (static_cast<double>(texel % LEAF_SIDE % (LEAF_SIDE / 4)) + 0.5) / (LEAF_SIDE / 4) - 0.5;
      const double y = (static_cast<double>(texel / LEAF_SIDE % (LEAF_SIDE / 4)) + 0.5) / (LEAF_SIDE / 4) - 0.5;
      alphas[texel] = std::clamp((0.45 - std::hypot(x * 1.6, y)) * 8., 0., 1.);
    }
    for (UINT side = LEAF_SIDE; side != 0; side /= 2) {
      if (side != LEAF_SIDE) {
        std::vector<double> coarse(size_t{side} * side);
        for (size_t texel = 0; texel < coarse.size(); ++texel) {
          const size_t first = (texel / side * 4 * side) + (texel % side * 2);
          coarse[texel] = (alphas[first] + alphas[first + 1] + alphas[first + (side * 2)] + alphas[first + (side * 2) + 1]) / 4.;
        }
        alphas = std::move(coarse);
      }
      auto& texels = mips.emplace_back();
      for (const double alpha : alphas) texels.push_back({40, 150, 50, static_cast<uint8_t>(std::lround(255. * alpha))});
      data.push_back({.pSysMem = texels.data(), .SysMemPitch = side * 4});
    }
    view = MapOf(LEAF_SIDE, data);
    return view.Get();
  }

  WriterCase leaf;
  WriterCase grass;
  RasterLists lists;

 private:
  static constexpr uint32_t LEAF_WRITER = 0x75F9138C;
  static constexpr uint32_t GRASS_WRITER = 0x39F985CD;
  static constexpr UINT LEAF_SIDE = 512;

  [[nodiscard]] ComPtr<ID3D11ShaderResourceView> Flat(const std::array<uint8_t, 4>& texel) const {
    const std::vector<std::array<uint8_t, 4>> texels(size_t{TEXTURE_SIDE} * TEXTURE_SIDE, texel);
    std::array<D3D11_SUBRESOURCE_DATA, TEXTURE_MIPS> data;
    data.fill({.pSysMem = texels.data(), .SysMemPitch = TEXTURE_SIDE * 4});
    return MapOf(TEXTURE_SIDE, data);
  }
  [[nodiscard]] ComPtr<ID3D11ShaderResourceView> MapOf(UINT side, std::span<const D3D11_SUBRESOURCE_DATA> data) const {
    const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = static_cast<UINT>(data.size()), .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Check(scene_->device->CreateTexture2D(&desc, data.data(), &texture), "a map");
    Check(scene_->device->CreateShaderResourceView(texture.Get(), nullptr, &view), "a map's view");
    return view;
  }

  Scene* scene_;
  decode_bench::Bench bench_;
  std::vector<Draw> house_;
  SmoothMaps maps_;
  std::map<std::pair<size_t, uint32_t>, ComPtr<ID3D11ShaderResourceView>> views_;
};

// Shuts the helper; false: its debug layer was off or found something, or it refused the layers.
bool HelperWasQuiet() {
  bridge_api::Shutdown();
  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");
  const bool layer = helper_log.find("(D3D12 debug layer on") != std::string::npos;
  const bool errors = helper_log.find("D3D12: ERROR") != std::string::npos || helper_log.find("D3D12: CORRUPTION") != std::string::npos;
  const size_t refused = helper_log.find("See-through layers:");
  if (refused != std::string::npos) std::printf("  helper: %s\n", helper_log.substr(refused, std::min<size_t>(helper_log.find('\n', refused) - refused, 300)).c_str());
  std::printf("  the helper's debug layer: %s, %s\n", layer ? "on" : "OFF", errors ? "ERRORS" : "no error");
  return layer && !errors && refused == std::string::npos;
}

constexpr float PlateAlong(uint32_t plate) { return 4.f + static_cast<float>(plate); }
// Five plates across the view, each in a band of its own that overlaps the others': `turn` shifts the alphas among them.
std::vector<LayerThing> Plates(LayerRays* rays, uint32_t turn) {
  constexpr std::array<uint32_t, 5> ALPHAS = {125, 130, 51, 204, 90};
  std::vector<LayerThing> plates;
  for (uint32_t index = 0; index < ALPHAS.size(); ++index) {
    const float along = PlateAlong(index);
    const auto corner = [&](float x, float y) { return std::array{LayerView::EYE[0] + (x * LayerView::ACROSS * along), LayerView::EYE[1] + (y * LayerView::DOWN * along), LayerView::EYE[2] + along}; };
    const float left = -0.9f + (0.2f * static_cast<float>(index));
    const float right = left + 1.2f;
    plates.push_back({.places = {corner(left, 0.9f), corner(right, 0.9f), corner(left, -0.9f), corner(left, -0.9f), corner(right, 0.9f), corner(right, -0.9f)}, .writer = &rays->leaf,
                      .flags = bridge_api::RT_LAYER_BOTH_SIDES, .alpha = ALPHAS[(index + turn) % ALPHAS.size()], .maps = index, .flat = true});
  }
  return plates;
}

// Whether the pixel and all around it have the same layers, so that no edge of a plate goes through it.
bool Inside(const LayerRays::Lists& lists, size_t pixel) {
  const size_t x = pixel % WIDTH;
  const size_t y = pixel / WIDTH;
  if (x == 0 || y == 0 || x + 1 == WIDTH || y + 1 == HEIGHT) return false;
  for (size_t row = y - 1; row <= y + 1; ++row) {
    for (size_t column = x - 1; column <= x + 1; ++column) {
      if (!std::ranges::equal(lists[pixel], lists[(row * WIDTH) + column], {}, &RasterLists::Fragment::thing, &RasterLists::Fragment::thing)) return false;
    }
  }
  return true;
}

int LayerPlatesCell(Scene* scene, LayerRays* rays, std::string_view fault) {
  constexpr uint32_t FRAMES = 12;
  constexpr uint32_t CAP = 4;
  constexpr float WALL = 6.5f;
  constexpr size_t LEAST_PIXELS = 1000;
  const std::vector<LayerThing> plates = Plates(rays, 0);
  auto drawn = rays->lists.Of(plates);
  const auto walled = [](size_t pixel) { return pixel / WIDTH > HEIGHT * 3 / 5; };
  const auto left_out = [](size_t pixel) { return pixel / WIDTH < 40; };
  // The sky's depth is 1, or 0 where the game has none.
  const auto depth = [&](size_t pixel) { return (walled(pixel) && fault != "end") ? LayerView::DepthOf(WALL) : (pixel / WIDTH < HEIGHT / 3 ? 0.f : 1.f); };
  for (size_t pixel = 0; pixel < LayerRays::PIXELS; ++pixel) {
    if (walled(pixel)) std::erase_if(drawn[pixel], [](const auto& fragment) { return PlateAlong(fragment.thing) > WALL; });
  }
  scene->layer_cap = CAP - (fault == "cap" ? 1u : 0u);
  rays->Show(plates, drawn, [](size_t) { return false; }, depth);
  rays->Wait(plates, drawn);

  // Of each frame the sums of the light over each set of pixels with the same layers before the wall, of all plates and of each alone.
  std::map<uint32_t, std::vector<size_t>> groups;  // by the plates that count there, a bit each
  std::array<uint32_t, 4> wrong = {};  // let through, not the same bytes, an answer where none belongs, none where one does
  double worst = 0;
  for (size_t pixel = 0; pixel < LayerRays::PIXELS; ++pixel) {
    if (left_out(pixel) || !Inside(drawn, pixel) || std::abs(static_cast<int>(pixel / WIDTH) - static_cast<int>(HEIGHT * 3 / 5)) < 2) continue;
    uint32_t set = 0;
    const uint32_t layers = LayerRays::Through(plates, drawn[pixel], CAP).second;
    for (uint32_t layer = 0; layer < layers; ++layer) set |= 1u << drawn[pixel][layer].thing;
    if (set != 0) groups[set].push_back(pixel);
  }
  using Light = std::array<double, 3>;
  std::map<uint32_t, std::array<std::vector<Light>, 6>> light;  // by the group: all plates', then each one's alone
  std::vector<std::array<float, 4>> first;
  for (uint32_t alone = 0; alone < 6; ++alone) {
    const std::vector<LayerThing> shown = (alone == 0 ? plates : std::vector{plates[alone - 1]});
    auto shown_lists = drawn;
    if (alone != 0) {
      for (auto& list : shown_lists) std::erase_if(list, [&](const auto& fragment) { return fragment.thing != alone - 1; });
      for (auto& list : shown_lists) {
        for (auto& fragment : list) fragment.thing = 0;
      }
    }
    rays->Show(shown, shown_lists, left_out, depth);
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      auto order = shown;
      std::ranges::rotate(order, order.begin() + (frame % order.size()));
      rays->Frame(order);
      const auto answer = rays->Answer();
      if (alone == 0) {
        if (frame == 0) first = answer;
        for (size_t pixel = 0; pixel < LayerRays::PIXELS; ++pixel) {
          wrong[1] += answer[pixel][3] == first[pixel][3] ? 0 : 1;
          if (left_out(pixel)) wrong[2] += answer[pixel] == std::array{-1.f, -1.f, -1.f, -1.f} ? 0 : 1;
        }
      }
      for (const auto& [set, pixels] : groups) {
        if (alone != 0 && (set & (1u << (alone - 1))) == 0) continue;
        double through = 1.;
        for (uint32_t plate = 0; plate < plates.size(); ++plate) {
          if ((set & (1u << plate)) != 0 && (alone == 0 || plate == alone - 1)) through *= 1. - (plates[plate].alpha / 255.);
        }
        Light sum = {};
        for (const size_t pixel : pixels) {
          wrong[3] += answer[pixel][3] < 0.f ? 1 : 0;
          const double apart = std::abs(answer[pixel][3] - through);
          worst = std::max(worst, apart);
          wrong[0] += apart <= 1.e-3 ? 0 : 1;
          for (size_t channel = 0; channel < 3; ++channel) sum[channel] += answer[pixel][channel] / static_cast<double>(pixels.size());
        }
        light[set][alone].push_back(sum);
      }
    }
  }
  std::printf("  let through: %u wrong, %.5f off at most; %u other bytes in another frame; %u answers where a draw is left out; %u pixels of a layer without one\n", wrong[0], worst, wrong[1], wrong[2], wrong[3]);

  uint32_t judged = 0;
  uint32_t most_layers = 0;
  uint32_t light_wrong = 0;
  double least_light = 1.e9;
  for (const auto& [set, frames] : light) {
    if (groups[set].size() < LEAST_PIXELS) continue;
    ++judged;
    most_layers = std::max<uint32_t>(most_layers, std::popcount(set));
    for (size_t channel = 0; channel < 3; ++channel) {
      const auto mean = [&](uint32_t alone) {
        double sum = 0;
        double squares = 0;
        for (const Light& of : frames[alone]) sum += of[channel] / FRAMES;
        for (const Light& of : frames[alone]) squares += (of[channel] - sum) * (of[channel] - sum);
        return std::pair{sum, squares / (FRAMES * (FRAMES - 1.))};
      };
      const auto [all, all_error] = mean(0);
      double known = 0;
      double error = all_error;
      double through = 1.;
      for (uint32_t plate = 0; plate < plates.size(); ++plate) {
        if ((set & (1u << plate)) == 0) continue;
        const auto [own, own_error] = mean(plate + 1);
        known += through * own;
        error += through * through * own_error;
        through *= 1. - (plates[plate].alpha / 255.);
      }
      error = std::sqrt(error);
      least_light = std::min(least_light, known);
      const bool good = std::abs(all - known) <= (0.01 * known) + (3. * error) && error <= 0.01 * known;
      light_wrong += good ? 0 : 1;
      if (!good) std::printf("  plates %02X, channel %zu: %.5f, known %.5f, standard error %.5f (%zu pixels)\n", set, channel, all, known, error, groups[set].size());
    }
  }
  std::printf("  the light over %u sets of plates, up to %u in one: %u channels wrong, %.4f at least\n", judged, most_layers, light_wrong, least_light);
  const bool passed = wrong == std::array<uint32_t, 4>{} && light_wrong == 0 && judged >= 8 && most_layers == CAP && least_light > 1.e-3;
  return HelperWasQuiet() && passed ? 0 : 1;
}

// The leaves of the packs' fullest crown, their two sets of rows an upright tree's, its middle at `middle`.
std::vector<std::array<float, 3>> Crown(const std::array<float, 3>& middle, std::vector<std::array<float, 2>>* uvs) {
  std::array<char, MAX_PATH> path = {};
  GetEnvironmentVariableA("RENODX_TW_TEST_PLANTS", path.data(), static_cast<DWORD>(path.size()));
  std::ifstream file(path.data(), std::ios::binary);
  const std::vector<char> bytes(std::istreambuf_iterator<char>(file), {});
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "PLNT", 4) != 0) End("RENODX_TW_TEST_PLANTS names no meshes of tw_plant_rays\\meshes.py");
  constexpr uint32_t LEAVES = 75;
  constexpr size_t STRIDE = 60;
  std::vector<std::array<float, 3>> crown;
  for (size_t at = 12; at + 12 <= bytes.size();) {
    std::array<uint32_t, 3> head = {};  // the material, vertices, indices
    std::memcpy(head.data(), bytes.data() + at, sizeof(head));
    const char* const vertices = bytes.data() + at + sizeof(head);
    const char* const indices = vertices + (size_t{head[1]} * STRIDE);
    at += sizeof(head) + (size_t{head[1]} * STRIDE) + (size_t{head[2]} * 2);
    if (head[0] != LEAVES || head[2] <= crown.size() || at > bytes.size()) continue;
    crown.clear();
    uvs->clear();
    for (uint32_t index = 0; index < head[2]; ++index) {
      uint16_t vertex = 0;
      std::memcpy(&vertex, indices + (size_t{index} * 2), 2);
      std::array<uint16_t, 30> halves = {};
      std::memcpy(halves.data(), vertices + (size_t{vertex} * STRIDE), STRIDE);
      const auto value = [&](size_t half) { return DirectX::PackedVector::XMConvertHalfToFloat(halves[half]); };
      uvs->push_back({value(20), value(21)});
      auto& corner = crown.emplace_back();
      for (size_t axis = 0; axis < 3; ++axis) corner[axis] = (value(axis) * value(22)) + (value(4 + axis) * value(23));
    }
  }
  if (crown.empty()) End("the meshes have no leaves");
  for (size_t axis = 0; axis < 3; ++axis) {
    const auto [least, most] = std::ranges::minmax(crown | std::views::transform([axis](const auto& corner) { return corner[axis]; }));
    for (auto& corner : crown) corner[axis] += middle[axis] - ((least + most) / 2.f);
  }
  return crown;
}

// Blades about `middle`, each there twice, once for each side.
std::vector<std::array<float, 3>> Blades(const std::array<float, 3>& middle, float across) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> share(-1.f, 1.f);
  std::vector<std::array<float, 3>> blades;
  for (uint32_t blade = 0; blade < 900; ++blade) {
    const std::array<float, 3> foot = {middle[0] + (across * share(rng)), middle[1], middle[2] + share(rng)};
    const float turn = 3.1415927f * share(rng);
    const float lean = 0.15f * share(rng);
    const std::array<float, 2> side = {0.03f * std::cos(turn), 0.03f * std::sin(turn)};
    const auto corner = [&](float x, float up) { return std::array{foot[0] + (x * side[0]) + (lean * up), foot[1] + (0.45f * up), foot[2] + (x * side[1])}; };
    const std::array<std::array<float, 3>, 4> quad = {corner(-1.f, 0.f), corner(-1.f, 1.f), corner(1.f, 0.f), corner(1.f, 1.f)};
    for (const size_t index : {0, 1, 2, 2, 1, 3, 0, 2, 1, 2, 3, 1}) blades.push_back(quad[index]);
  }
  return blades;
}

// How one frame of `things` agrees with `drawn`.
struct Agreement {
  size_t with_list = 0;
  size_t within = 0;  // 2 / 255
  size_t deeper = 0;  // more layers than a pixel gets
  size_t most = 0;
  size_t blades_first = 0;
  std::array<size_t, 2> holes = {};  // no answer: at an edge, inside
  double apart = 0;                  // the sum
  Agreement(std::span<const LayerThing> things, const LayerRays::Lists& drawn, std::span<const std::array<float, 4>> answer, uint32_t cap) {
    for (size_t pixel = 0; pixel < LayerRays::PIXELS; ++pixel) {
      const auto& list = drawn[pixel];
      if (list.empty()) continue;
      ++with_list;
      most = std::max(most, list.size());
      deeper += list.size() > cap ? 1 : 0;
      blades_first += things[list.front().thing].blades ? 1 : 0;
      if (answer[pixel][3] < 0.f) {
        const size_t x = pixel % WIDTH;
        const size_t y = pixel / WIDTH;
        bool inside = x != 0 && y != 0 && x + 1 != WIDTH && y + 1 != HEIGHT;
        for (size_t around = 0; inside && around < 9; ++around) inside = !drawn[((y + (around / 3) - 1) * WIDTH) + x + (around % 3) - 1].empty();
        ++holes[inside ? 1 : 0];
        continue;
      }
      const double difference = std::abs(answer[pixel][3] - LayerRays::Through(things, list, cap).first);
      apart += difference;
      within += difference <= 2. / 255. ? 1 : 0;
    }
  }
  [[nodiscard]] double Share() const { return static_cast<double>(within) / static_cast<double>(std::max<size_t>(with_list, 1)); }
  void Print(std::string_view what, float off) const {
    std::printf("  %s, %2.0f m: %zu pixels with a list (%zu a blade first), up to %zu deep, %zu deeper than a pixel gets; what is let through within 2/255 at %.3f %%, %.5f off in the mean; no answer at %zu pixels of an edge, %zu inside\n",
                std::string(what).c_str(), off, with_list, blades_first, most, deeper, 100. * Share(), apart / static_cast<double>(std::max<size_t>(with_list, 1)), holes[0], holes[1]);
  }
};

int LayerTreeCell(Scene* scene, LayerRays* rays, std::string_view fault) {
  constexpr uint32_t CAP = 8;
  constexpr auto EYE = LayerView::EYE;
  constexpr auto WHOLE = [](size_t) { return false; };
  constexpr auto SKY = [](size_t) { return 1.f; };
  scene->layer_cap = CAP;
  bool passed = true;
  std::vector<std::array<float, 2>> uvs;
  const std::vector<std::array<float, 3>> crown = Crown(EYE, &uvs);
  const float nearest = std::ranges::min(crown, {}, [](const auto& corner) { return corner[2]; })[2] - EYE[2];
  for (const float off : {5.f, 20.f}) {
    std::vector<LayerThing> things = {
        {.places = crown, .writer = &rays->leaf, .flags = bridge_api::RT_LAYER_BOTH_SIDES, .alpha = 90, .maps = 1},
        {.places = Blades({EYE[0], EYE[1] - (LayerView::DOWN * off * 0.9f), EYE[2] + off}, LayerView::ACROSS * off), .writer = &rays->grass, .alpha = 191, .maps = 3, .blades = true}};
    for (auto& place : things[0].places) place[2] += off - nearest;
    const auto drawn = rays->lists.Of(things);
    rays->Show(things, drawn, WHOLE, SKY);
    if (off == 5.f) rays->Wait(things, drawn);
    if (fault == "both") {
      things[1].flags = bridge_api::RT_LAYER_BOTH_SIDES;
    } else if (fault == "cull") {
      things[0].flags = 0;
    }
    rays->Frame(things);
    const Agreement agreed(things, drawn, rays->Answer(), CAP);
    agreed.Print("cards", off);
    passed = passed && agreed.Share() >= 0.99 && agreed.holes[1] == 0 && agreed.with_list > LayerRays::PIXELS / 4 && agreed.blades_first > 5000;
    if (!fault.empty()) continue;

    std::vector<LayerThing> leaves = {things[0]};
    leaves[0].uvs = uvs;
    leaves[0].maps = LayerRays::LEAF_MAP;
    leaves[0].alpha = LayerRays::LEAF_MAP_ALPHA;
    const auto cut_out = rays->lists.Of(leaves, rays->LeafMap());
    rays->Show(leaves, cut_out, WHOLE, SKY);
    // Its map comes in steps, the finest mip last: no answer says when it is there.
    for (uint32_t frame = 0; frame < 200; ++frame) {
      rays->Frame(leaves);
      Sleep(5);
    }
    Agreement(leaves, cut_out, rays->Answer(), CAP).Print("told: leaves cut out", off);
  }
  return HelperWasQuiet() && passed ? 0 : 1;
}

int LayerListsCell(Scene* scene, LayerRays* rays, std::string_view fault) {
  constexpr uint32_t FRAMES = 600;
  constexpr uint32_t PATHS = bridge_api::RT_PATH_SHARC | bridge_api::RT_PATH_TORCH_LIGHT;
  constexpr uint32_t CAP = 8;
  scene->layer_cap = CAP;
  for (uint32_t torch = 0; torch < 200; ++torch) {
    scene->torches.push_back({.place = {LayerView::EYE[0] + static_cast<float>(torch % 20) - 10.f, LayerView::EYE[1] + 1.5f, LayerView::EYE[2] + static_cast<float>(torch / 20)}, .reach = 9.f, .colour = {8.f, 5.f, 3.f}});
  }
  const auto drawn = rays->lists.Of(Plates(rays, 0));
  std::array<std::vector<LayerThing>, 5> turns;
  const auto draw = [&](uint32_t turn) { rays->Show(turns[turn], drawn, [](size_t) { return false; }, [](size_t) { return 1.f; }); };
  for (uint32_t turn = 0; turn < turns.size(); ++turn) {
    turns[turn] = Plates(rays, turn);
    draw(turn);
    rays->Wait(turns[turn], drawn, PATHS);
  }
  std::vector<size_t> inside;
  for (size_t pixel = 0; pixel < LayerRays::PIXELS; ++pixel) {
    if (!drawn[pixel].empty() && Inside(drawn, pixel)) inside.push_back(pixel);
  }
  auto* const context = scene->context.Get();
  const auto others = [&] {
    if (!bridge_api::TraceReflections(context, {.frame = scene->frame, .width = WIDTH, .height = HEIGHT, .flags = bridge_api::RT_REFLECTIONS | PATHS, .view_projection = scene->view_projection, .eye = scene->eye})) {
      End("the reflections were not traced");
    }
    for (const uint32_t layer : {bridge_api::RT_LATE_WATER, bridge_api::RT_LATE_SOLID}) {
      if (!bridge_api::TraceLate(context, {.frame = scene->frame, .size = {WIDTH, HEIGHT}, .inverse_view_projection = LayerView::UNPROJECT, .layer = layer, .bounced = layer == bridge_api::RT_LATE_SOLID})) End("a late request was not traced");
    }
  };
  uint32_t wrong_frames = 0;
  size_t wrong = 0;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    const uint32_t turn = (frame * 2) % 5;
    draw(turn);
    rays->Frame(turns[turn], PATHS, others);
    const auto answer = rays->Answer();
    const auto& truth = turns[fault == "old" ? (turn + 3) % 5 : turn];
    size_t off = 0;
    for (const size_t pixel : inside) off += std::abs(answer[pixel][3] - LayerRays::Through(truth, drawn[pixel], CAP).first) <= 1.e-3 ? 0 : 1;
    wrong += off;
    if (off != 0 && wrong_frames++ < 5) std::printf("  frame %u (turn %u): %zu of %zu pixels are another frame's\n", frame, turn, off, inside.size());
  }
  std::printf("  %u frames with all of a frame's lists, %u wrong, %zu pixels of %zu\n", FRAMES, wrong_frames, wrong, inside.size() * FRAMES);
  return HelperWasQuiet() && wrong == 0 && inside.size() > LayerRays::PIXELS / 2 ? 0 : 1;
}

int LayerRaysCell(Scene* scene, const std::filesystem::path& shaders, std::string_view cell, std::string_view fault) {
  LayerRays rays(scene, shaders);
  const int code = (cell == "layers_plates" ? LayerPlatesCell(scene, &rays, fault) : cell == "layers_tree" ? LayerTreeCell(scene, &rays, fault) : LayerListsCell(scene, &rays, fault));
  std::printf("%s: %s\n", std::string(cell).c_str(), code == 0 ? "PASS" : "FAIL");
  return code;
}
