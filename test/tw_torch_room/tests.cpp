// The room that the sun asks for in the torches' memory (R-2545), by the helper's own lines (run.ps1 cuts them out of rt_d3d12.hpp): a stand-in
// card counts what stands on it, at 3840 x 2160. No GPU, under a second.
// 1. Three reservoir pages stand (NVIDIA's NRD had the torches) and the sun asks for two: the old ones go first, so their room is the new ones'.
// 2. The torches' cells, which the sun's torches and its sky are picked from, are in the question: at its border nothing takes the 896 MB.
// 3. Cells that the card refuses are not asked for again every frame, and come once there is room.
// 4. When the torches' shading, and the memory's sky, share the matte light with the shine (DiTrace::matte_shares): beside unified paths that did so in
//    the last trace, where nobody else takes the light, with the lobes' table, and with every torch or the sun in the memory; and what is bound then.
// tw_room_fault: the planted faults (run.ps1), each of which must turn its own part red, and no other.
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <utility>

namespace {

int tw_room_fault = 0;

constexpr uint64_t SCREEN[2] = {3840, 2160};

#define RENODX_REGIR
#define RENODX_UNIFIED_PT_MODULE
#undef IID_PPV_ARGS
#define IID_PPV_ARGS(PLACE) PLACE

struct Resource {
  D3D12_RESOURCE_DESC desc = {};
  [[nodiscard]] D3D12_RESOURCE_DESC GetDesc() const { return desc; }
};
// What the lines ask of WRL's.
struct Held {
  std::shared_ptr<Resource> resource;
  explicit operator bool() const { return resource != nullptr; }
  Resource* operator->() const { return resource.get(); }
  [[nodiscard]] Resource* Get() const { return resource.get(); }
  std::shared_ptr<Resource>* GetAddressOf() { return std::addressof(resource); }
  void Reset() { resource.reset(); }
};
Held Made(uint64_t width, uint32_t height = 1) { return {std::make_shared<Resource>(Resource{.desc = {.Width = width, .Height = height}})}; }

struct Card {
  uint64_t free = 0;
  int asked = 0;
  bool refuses_texture = false;
  bool refuses_buffer = false;
  HRESULT CreateCommittedResource(const D3D12_HEAP_PROPERTIES* /*heap*/, D3D12_HEAP_FLAGS /*flags*/, const D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_STATES /*state*/,
                                  const D3D12_CLEAR_VALUE* /*clear*/, std::shared_ptr<Resource>* made) {
    ++asked;
    if (refuses_texture) return E_OUTOFMEMORY;
    *made = std::make_shared<Resource>(Resource{.desc = *desc});
    return S_OK;
  }
};

struct RTXDI_ReservoirBufferParameters {
  uint32_t reservoirArrayPitch = 0;
};
namespace dlaa_bridge {
constexpr uint32_t RT_LIGHT_TILE = 8;
constexpr uint32_t RT_DI_UNIFIED = 2;
}  // namespace dlaa_bridge
struct DiPages {
  uint32_t held = 0;
  static constexpr uint32_t Asked(bool gradient) { return gradient ? 3u : 2u; }
};
struct Cells {
  struct {
    uint32_t risBufferOffset = 131072;
  } commonParams;
};

struct Helper {
  static constexpr std::array<UINT, 2> LIGHT_PDF_SIZE = {256, 128};
  static constexpr UINT LIGHT_PDF_MIPS = 9;
  static constexpr uint32_t NEIGHBOR_OFFSETS = 8192;
  static constexpr uint64_t DI_RESERVOIR_BYTES = 32;
  static constexpr D3D12_UNORDERED_ACCESS_VIEW_DESC DI_LAST_SUN_VIEW = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                                       .Buffer = {.NumElements = 4, .StructureByteStride = 16}};
  static constexpr uint64_t VIDEO_ROOM_KEPT = uint64_t{896} << 20;

  Card card;
  Card* device_ = std::addressof(card);
  Held positions_ = Made(SCREEN[0], SCREEN[1]);
  Held di_members_;
  Held di_reservoirs_;
  Held di_last_sun_;
  std::array<Held, 2> di_origin_;
  std::array<Held, 2> di_sun_origin_;
  Held light_surface_previous_;
  Held di_offsets_;
  Held regir_cells_;
  Held light_pdf_;
  DiPages di_pages_;
  bool regir_pipeline_ = true;
  bool pt_reservoirs_ = true;
  std::string slow_report_;

  struct Room {
    uint64_t bytes = 0;
  };
  [[nodiscard]] Room FreeVideoRoom() const { return {.bytes = card.free}; }
  [[nodiscard]] static std::pair<Cells, uint32_t> Onion() { return {{}, 1300000}; }
  static void Name(Resource* /*resource*/) {}
  bool GrowBuffer(Held* buffer, uint64_t bytes) {
    if (*buffer) return true;
    ++card.asked;
    if (card.refuses_buffer) return false;
    *buffer = Made(bytes);
    return true;
  }

#include "torch_room_members.inc"

  MemoryRefusal di_refusal_;
  MemoryRefusal di_sun_refusal_;
  MemoryRefusal torch_cells_refusal_;

  // The question as it stands in Record. True: the sun is in.
  bool SunComes(uint32_t frame) {
    const struct {
      uint32_t rt_di_flags = dlaa_bridge::RT_DI_UNIFIED;
    } shared;
    constexpr bool di_gradient = false;
    const RTXDI_ReservoirBufferParameters di_layout = LAYOUT;
    bool sun_asked = true;
    bool sun_left_out = false;
#include "torch_room_question.inc"
    return sun_asked;
  }

  static constexpr RTXDI_ReservoirBufferParameters LAYOUT = {.reservoirArrayPitch = static_cast<uint32_t>(SCREEN[0] * SCREEN[1])};
  static constexpr uint64_t PAGE = SCREEN[0] * SCREEN[1] * DI_RESERVOIR_BYTES;

  void Hold(uint32_t pages) {
    di_pages_.held = pages;
    di_reservoirs_ = Made(PAGE * pages);
  }
  // All that the sun's first frame makes, as EnsureDi and Record do it. The least that was free on the way.
  uint64_t MakeAll() {
    uint64_t room = card.free;
    if (di_reservoirs_ && di_pages_.held != 2) {
      room += di_reservoirs_->GetDesc().Width;
      di_reservoirs_.Reset();
      di_pages_.held = 0;
    }
    return room - DiMissingBytes(true, true, LAYOUT, 2) - TorchCellsBytes();
  }
};

bool PagesGoFirst() {
  // The torches' memory with three pages stands; the sun lacks its two rays' starts, and the pages it takes are one fewer.
  Helper helper;
  helper.Hold(3);
  helper.di_members_ = helper.di_last_sun_ = helper.light_surface_previous_ = helper.di_offsets_ = Made(1);
  helper.di_origin_ = {Made(1), Made(1)};
  helper.regir_cells_ = helper.light_pdf_ = Made(1);
  helper.card.free = Helper::VIDEO_ROOM_KEPT;  // 126 MB less than nothing, were it not for the page that goes
  const bool comes = helper.SunComes(1);
  const uint64_t stays = helper.MakeAll();
  // Two pages in place of two: only what lacks is asked for.
  Helper same;
  same.Hold(2);
  same.di_members_ = same.di_last_sun_ = same.light_surface_previous_ = same.di_offsets_ = Made(1);
  same.di_origin_ = {Made(1), Made(1)};
  same.regir_cells_ = same.light_pdf_ = Made(1);
  const uint64_t starts = SCREEN[0] * SCREEN[1] * 16;
  same.card.free = Helper::VIDEO_ROOM_KEPT + starts;
  const bool fits = same.SunComes(1);
  same.card.free -= 1;
  const bool refused = !same.SunComes(1);
  std::printf("  three pages stand, %llu MB free: the sun %s, %llu MB stay; two stand: it asks for its %llu MB %s\n", helper.card.free >> 20, comes ? "comes" : "is REFUSED",
              stays >> 20, starts >> 20, (fits && refused) ? "to the byte" : "WRONGLY");
  return comes && stays >= Helper::VIDEO_ROOM_KEPT && fits && refused;
}

bool CellsAreAsked() {
  // Nothing stands. The smallest room with which it comes, by halves, and what then stays.
  const auto least = [] {
    uint64_t low = 0;
    uint64_t high = uint64_t{8} << 30;
    while (high - low > 1) {
      Helper helper;
      helper.card.free = (low + high) / 2;
      (helper.SunComes(1) ? high : low) = (low + high) / 2;
    }
    return high;
  }();
  Helper helper;
  helper.card.free = least;
  const uint64_t stays = helper.MakeAll();
  std::printf("  nothing stands: it comes from %llu MB on, %lld bytes beside the 896 MB stay\n", least >> 20, static_cast<int64_t>(stays - Helper::VIDEO_ROOM_KEPT));
  return stays == Helper::VIDEO_ROOM_KEPT;
}

bool CellsWait(bool texture) {
  Helper helper;
  (texture ? helper.card.refuses_texture : helper.card.refuses_buffer) = true;
  bool right = true;
  int looks = 0;
  uint32_t last = 0;
  // 600 frames, asked three times each (the list's picks, the sky's, the paths').
  for (uint32_t frame = 0; frame < 600; ++frame) {
    const int before = helper.card.asked;
    for (int ask = 0; ask < 3; ++ask) right = !helper.EnsureTorchCells(frame) && right;
    if (helper.card.asked != before) {
      ++looks;
      last = frame;
    }
  }
  const int asked = helper.card.asked;
  const size_t said = helper.slow_report_.size();
  const bool once = helper.slow_report_.find("cells") == helper.slow_report_.rfind("cells") && said != 0;
  // Room again: they come at the next look, in 480 frames, and stand from then on without another word to the card.
  helper.card.refuses_texture = helper.card.refuses_buffer = false;
  uint32_t came = 0;
  for (uint32_t frame = 600; frame < 1200 && came == 0; ++frame) came = helper.EnsureTorchCells(frame) ? frame : 0;
  const int made = helper.card.asked;
  const bool stand = helper.EnsureTorchCells(came + 1) && helper.card.asked == made;
  // Gone and refused once more: the wait begins at 60 frames again.
  helper.regir_cells_.Reset();
  helper.card.refuses_buffer = true;
  const bool gone = !helper.EnsureTorchCells(2000) && !helper.EnsureTorchCells(2059);
  const int second = helper.card.asked;
  const bool looked = !helper.EnsureTorchCells(2060) && helper.card.asked > second;
  std::printf("  %s refused for 600 frames: %d looks (4), the last in frame %u (420), %d calls to the card, said %s; there again in frame %u (900); then 60 frames %s\n",
              texture ? "the powers" : "the cells", looks, last, asked, once ? "once" : "NOT ONCE", came, (gone && looked) ? "again" : "NOT AGAIN");
  return right && looks == 4 && last == 420 && once && came == 900 && stand && gone && looked;
}

// Who shades: 0 the plain build, 1 the one with the shares, 2 NVIDIA's NRD's; -1: the trace's word is not the build's.
struct ShadeCase {
  const char* what;
  int right;
  bool made = true;        // the build with the shares
  bool neeat = false;
  bool nrd = false;
  uint32_t flags = dlaa_bridge::RT_DI_UNIFIED;
  uint32_t pt_frame = 99;  // ReSTIR PT's last trace; this one is `frame`
  uint32_t frame = 100;
  bool lobes = true;       // that trace carried the shine
  bool table = true;
  bool whole_list = true;
  bool sun = false;
};
int Shades(const ShadeCase& at) {
  struct Pipeline {
    int number;
    bool made = true;
    [[nodiscard]] explicit operator bool() const { return made; }
    [[nodiscard]] const int* Get() const { return std::addressof(number); }
  };
  using ID3D12PipelineState = const int;
  const Pipeline di_shade_pipeline_ = {.number = 0};
  const Pipeline di_shade_shares_pipeline_ = {.number = 1, .made = at.made};
  const Pipeline di_shade_pair_pipeline_ = {.number = 2};
  const struct {
    uint32_t rt_di_flags;
  } shared = {at.flags};
  const bool neeat = at.neeat, di_nrd_asked = at.nrd, pt_lobes_ = at.lobes, lobe_weight_ = at.table, lights_all = at.whole_list, di_sun = at.sun;
  const uint32_t pt_frame_ = at.pt_frame, frame = at.frame;
  struct {
    bool matte_shares;
    ID3D12PipelineState* neeat = nullptr;
  } decided = {
#include "torch_room_shares.inc"
  };
  // The two parts for the add-on's own draw come behind a developer's switch alone, never beside unified paths.
  constexpr bool in_parts = false;
  constexpr ID3D12PipelineState* parts_program = nullptr;
  // No water bed's sky here: the shading keeps its build.
  constexpr bool with_sky = false;
  const auto WithMaterials = [](ID3D12PipelineState* program) { return program; };
  struct Denoiser {
    static void ToWritten(const int* /*list*/) {}
  } denoiser;
  const struct {
    Denoiser* denoiser;
  } nrd_pair_ = {std::addressof(denoiser)};
  constexpr const int* list = nullptr;
  const bool by_nrd = at.nrd;
#define RENODX_NRD_PAIR
#include "torch_room_choice.inc"
  return (decided.matte_shares == (*shade == 1)) ? *shade : -1;
}
bool ShadesWithShares() {
  constexpr std::array<ShadeCase, 12> CASES = {{
      {.what = "unified paths with the shine", .right = 1},
      {.what = "the build refused", .right = 0, .made = false},
      {.what = "NEE-AT", .right = 0, .neeat = true},
      {.what = "NVIDIA's NRD", .right = 2, .nrd = true},
      {.what = "the hybrid", .right = 0, .flags = 0},
      {.what = "ReSTIR PT never ran, frame 0", .right = 0, .pt_frame = UINT32_MAX, .frame = 0},
      {.what = "ReSTIR PT two traces ago", .right = 0, .pt_frame = 98},
      {.what = "the first trace with the shine", .right = 0, .lobes = false},
      {.what = "no table of the lobes", .right = 0, .table = false},
      {.what = "no room for the whole list", .right = 0, .whole_list = false},
      {.what = "no room for it, the sun in the memory", .right = 1, .whole_list = false, .sun = true},
      {.what = "the first trace after the shine went", .right = 1},  // by the last trace's word: a few % too dark, once
  }};
  int wrong = 0;
  for (const ShadeCase& at : CASES) {
    const int found = Shades(at);
    wrong += (found == at.right) ? 0 : 1;
    if (found != at.right) std::printf("  %s: build %d, right is %d\n", at.what, found, at.right);
  }
  return wrong == 0;
}

}  // namespace

int main() {
  constexpr std::array<std::pair<const char*, bool (*)()>, 4> PARTS = {{{"pages in another count go first", PagesGoFirst},
                                                                         {"the cells are in the question", CellsAreAsked},
                                                                         {"refused cells wait", [] { return static_cast<bool>(CellsWait(true) & CellsWait(false)); }},
                                                                         {"who shades", ShadesWithShares}}};
  constexpr std::array<size_t, 16> TURNS_RED = {0, 0, 1, 2, 2, 2, 0, 3, 3, 3, 3, 3, 3, 3, 3, 3};  // a fault's part
  bool passed = true;
  for (tw_room_fault = 0; tw_room_fault < static_cast<int>(TURNS_RED.size()); ++tw_room_fault) {
    std::printf("%s\n", (tw_room_fault == 0) ? "as it ships" : std::format("planted fault {}", tw_room_fault).c_str());
    for (size_t part = 0; part < PARTS.size(); ++part) {
      const bool right = PARTS[part].second();
      const bool wanted = tw_room_fault == 0 || part != TURNS_RED[static_cast<size_t>(tw_room_fault)];
      std::printf("%s: %s%s\n", right ? "right" : "red", PARTS[part].first, (right == wanted) ? "" : "  <- NOT AS IT MUST BE");
      passed = passed && right == wanted;
    }
  }
  std::printf("%s\n", passed ? "TORCH ROOM PASSED" : "TORCH ROOM FAILED");
  return passed ? 0 : 1;
}
