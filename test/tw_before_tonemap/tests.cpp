// D4 (design d4_upscale, section 5's bars; ruling_d4): the upscaler before the tone mapper. The real anti_aliasing.hpp
// (Update, OnSunDraw, OnSceneRead, OnPointsDraw, OnTonemapDrawn, OnBindViewports, OnPresent) and dlaa_bridge.hpp over a mock
// command list and a fake helper in this process, at 3840 x 2160 on the GPU. The fake helper answers
// each request while the game's thread waits for it, so it may use the same context: its evaluation writes the output (the
// input itself, one value, or none) and records what it was asked. Bars set before any data (12-19):
// B1  order and rebinding at 50 %, the luma pass 781681E4, the points pass 00016F65, the tone mapper t00: one evaluation, at the
//     first reader; both readers see the result and get the game's view back; cb12's share 1 in both; the points pass untouched.
// B1d another view than the scene (a depth of field pass's new picture) and a portrait's tone mapper (a small target): neither
//     gets the result; the main one does, after them.
// B3  t10 alone, t09 alone, t00 without the luma pass: one evaluation each, at that draw. Control: a table without t10: none.
// B4  no result at 50 %: the scene's corner stretched over the display (bilinear of the texels, 1 / 1024 relative), read where
//     the jitter moved it: two jittered frames give the same picture (the wrong sign does not: the control); the size stays;
//     no jitter on the next frame; the helper gone: 100 % at the next present, nothing stretched.
// B5  the game's state before = after the first reader's evaluation, at 100 % and 50 %: but for the viewport (the game's own
//     back) and cb12.
// B6  the feeds' round trip through an upscaler that changes nothing: 0 and 1e-5 to 1e4 within 2 half-float steps, the alpha the
//     input's; before the tone mapper (as it is) and after it (preset L's square root); a negative result is 0. The root goes
//     through two half-float stores (the shared texture, the result) that round toward zero (D3D11.3 spec 3.2.2, WARP and the RTX 5090): 3 steps lost by
//     the format alone; so it is judged against a root and its square stored that way.
// B8  preset K's exposure texture = 1 / (white - black) of the points t00 reads in the same frame, also from t10's constants;
//     none for L and with Ray Reconstruction; from a cold start one upscaler feature.
// B9  DLSS's modes draw at NGX's sizes for them, Ultra Quality and Custom at frame_history::AspectSize (a Balanced of 2226 x
//     1252 that AspectSize does not give: the control).
// B11 the texture LOD bias: -1 at DLAA, -2 at 50 %, 0 Off, XeSS 0 and -1; the main view alone (not a shadow map's viewport,
//     not after the scene was read).
// B12 one history reset on a camera cut, a preset change that changes the exposure, and none on a steady frame.
// B12c (R-972, C2a) the engine's own word for a cut, a 5 m jump the limit does not see: DLSS's reset and frame generation's on
//     that very frame, on the next none; the same jump without the word, or the word without a move: none.
// B12d (R-2322a N5) after the tone mapper, another frame gamma (Gamma Correction, 2.0 to 2.2) at Square Root: one history reset, on DLSS
//     and on Ray Reconstruction; none where that gamma is not read: t00's light, DLSS Input at Linear, before the tone mapper.
// B14 a Debug View at 50 %: over the whole display; the same evaluations as without.
// B15 from a cold start at 50 %: every evaluation asks for the same feature (size, preset, exposure): one is ever made.
// B15c (R-2647) the sizes asked for are those of the feature in use alone: Ray Reconstruction's once, when it is picked; none on the way
//     back. B15d 120 answers without its sizes, then Ray Reconstruction refused in the same set: DLSS's are asked for all the same.
// B15e (R-2647) what the menus tell the helper to make is what the settings' set opens, told once; B15f no object motion before a set.
// S (R-2535, 12-25, set before its data; alone: the argument SIZES): the shared inputs at the render size.
//  S1 at 2227 x 1253 every texture of the set has its size: the inputs that, the fog a quarter of it rounded up, the torch mask that and
//     its tiles' rows below, the output and late light's drawn two the display's; at DLAA and with the switch off all the display's.
//  S2 one set for a change of the mode, none for a menu, a cut or a still battle; a cold start at that size: two, at half: one.
//     The mode changed in a menu: the set stays through it and the battle's first frame, its one exchange comes with the second.
//  S3 an exchange of the size alone: the output and late light's drawn two are the same textures under new handles, the others new and
//     zero; the helper's empty set says that another follows; frame generation's next frame is a reset, the upscaler's none.
//  S4 what Ray Reconstruction answered outlasts it; another option's change does not keep it.
//  S5 our view leaves the game's slot, the game's own stays.
//  S6 a menu, then the battle: one frame at the display's size without an evaluation, the set stays; the helper silent in a battle: the
//     size before for 120 frames, stretched, then the display's.
//  S7 a set made in the middle of a frame whose guides were written: before the tone mapper no evaluation and a whole picture, after it one.
//  S8 the inputs at the display's size refused for lack of memory: half of it is made in the next frame.
//     The same with a card that refuses for real (its shared textures' bytes limited to between the two sets' own): the refusal in the
//     battle's exchange, the page's status names the size and says to pick a lower mode; Performance's set in the next frame.
//  S9 a frame larger than the inputs: not sent, said once.
// The review pair's bars (ruling_s04 E2-E12, 12-19, set before their data):
// B1b a pixel shader view_share patches is found by the game's hash: one draw callback on its pipeline.
// B2  the engine draws into the scene after its first reader (SCENE_LATE_DRAWS) in frame n: from n + 1 one evaluation a frame,
//     at the tone mapper, that layer's texels in its result; the luma pass reads the game's scene at its share; a draw into
//     another target, or one after the tone mapper, changes nothing; a new device starts at the first reader again.
// B4b NGX's sizes: a helper that opens for more than 120 frames still gives them; 120 answers without them draw the picked
//     share and say so once; another display size asks again.
// B6  coloured texels (each channel its own value) before the tone mapper: the upscaler's input is the scene as it is.
// B8b a frame whose points pass does not draw (the game cleared the texture): the next exposure is what the tone mapper reads;
//     no line about other points.
// B21 a pass dump (every draw, or one frame's passes; at 100 % and 50 %) holds the motion the upscaler got in that frame, byte for
//     byte, and not the frame before's.
// B16 frame generation on, DLSS and Ray Reconstruction: the HUD-less image comes from the pass after the tone mapper, not from
//     the tone mapper's linear output.
// B17 2227 x 1253 (odd, not the display's exact aspect): 0 motion on a still jittered camera, at every pixel (a moved camera
//     gives some: the control); a half-size pass's viewport is its camera's.
// B18 (ruling_s06 V14, 12-20) the readers' own camera motion where Attila's battles are fought: aa_dlaa_prepare's and
//     aa_taa_resolve's (its real text, the motion kept instead of the picture), at 32 bits, 1920 x 1080, from the constants the
//     host uploads, against the game's float32 rows in doubles. This frame's eye at the map's origin, 300 m and 1 km from it;
//     surfaces 3 to 30 m away and 30 m to 2 km away (with the sky, at infinity), each its own bars; a new jitter a frame. A still
//     camera: exactly 0. Moving, turning, both fast: 99.9 % within 1e-2 pixels, none above 0.1 (design d_motion T-RIG0's).
//     Never farther from the truth than the game's matrices give it, the origin's rows too: the mean by 1e-5 pixels, the
//     worst by 1e-3.
//     Control: the game's matrices (places from the map's origin), which miss the 99.9 % at 1 km: every path with the closer near
//     plane, the turning ones with Attila's too.
//     A cut and the first frame after a gap: one camera in both frames' rows, motion exactly 0. WriteMotion's cameras are Apply's, bit for bit.
//     An eye that is not a number: the game's matrices as they are.
// B8c (12-22) preset Default (0) gets the exposure as the preset the guide names for the mode: at 100 % and Quality (K), not at
//     Performance (M).
// B19 (R-2382; turned round 12-22 after the reviews; XeSS 12-29, R-3799) DLSS / XeSS Sharpness: the host's sharpener gets the output of
//     the pass after the tone mapper (hdr_to_screen: tone-mapped, in the display's encoding), once a frame DLSS or XeSS ran in, wherever
//     it runs, before frame generation's HUD-less image comes from it; never the tone mapper's own output; never at 0, under FSR (it
//     sharpens by itself) or with a Debug View. NVIDIA room: none: the pass reads a finished picture, no light.
// B20 (R-2387, 12-22) DLSS after the tone mapper, at K, L, M, Default and with Ray Reconstruction, where t00 writes linear, HDR and SDR,
//     gamma 2.2. DLSS Input at Linear: the upscaler's input is t00's light in BT.2020 within 2 R16F steps, the output that input's
//     own light in BT.709 within 2 (3 from t00: the input's store cuts off, and the matrix grows that). At Square Root: t00 ^ 1 (HDR K), 0.5 (HDR L, M), 2.2 (SDR K), 1.1 (the rest) within 3.
// The picture before what is see-through (R-203, 12-22; bars set before their data), a battle's lit scene drawn as the game draws it
// (the order, blends and depth states of 469 frame traces), Ray Reconstruction on, the upscaler before the tone mapper:
// W1  the row or Ray Reconstruction off: not asked for, not written, no hook runs, nothing made; every other input as with it.
// W2  the picture before = the upscaler's colour, bit for bit, where no border, arc or particle was drawn (clouds, sun and
//     overlay included), in both of the scene's formats: both have the scene's own (R-2783), and the colour is the scene, bit for bit.
//     Mutants: those not drawn again, twice, a square root.
// W3  under the border, the arcs and the particles: the colour of the same frame drawn without them.
// W4  nothing see-through: equal everywhere and written, also after a frame that looked different.
// W5  no fog, the fog into another texture or into a multisampled one: not written, said once.
// W6  Particle Resolution Half and Quarter, with and without its edges: the same bytes as Full. From a camera that sees the layer
//     holds the card (its mean light in the scene within 2 % of Full's); from the battle's own, which has no size, every pixel is
//     an edge and the colour is Full's.
// W7  at 50 and 67 %: right in the drawn corner, nothing written outside it.
// W8  the game's picture, and what is bound after every hooked draw, are what they are without it.
// W9  draws into an 8-bit picture, a portrait, another texture and a corner of the scene change nothing.
// W10 preset D, DLSS Input at After, Linear and at After, Square Root: as W1. (Fog Shadows off: run.ps1's static bar.)
// W11 the engine's 3D UI layer drawn after the first reader: from the next frame on not asked for.
// W12 Ray Reconstruction refused by the helper: no copy, and the shared set is not made again.
// W13 another display size and back, and another device: as W2.
// W15 (R-2783, W15 to W17 set 12-25 before their data) the narrow format waits: one R11G11B10F frame and 100 RGBA16F ones: one set,
//     RGBA16F. 119 R11G11B10F frames: that set still; the 120th: a new one, R11G11B10F, behind the frame's guides, so that frame is
//     shown without an evaluation (S7), the next has one with its picture before; an RGBA16F scene again: a third set at once, the same way.
// W16 a new set between the fog and the scene's first reader: that frame is shown without an evaluation (S7) and its picture before is let
//     go at the present. The first set after a cold start: no picture before in that frame. The next frame has one.
// W17 a texel that is not a number and a negative one (RGBA16F): with nothing over them the picture before = the colour; under a
//     cloud both are finite and the picture before is the cloud over 0, blended by the card itself, within one step of the format;
//     that it differs from the colour there is reported.
// `before_tonemap.exe W` runs these alone.
// S1-S8: what the other Total War games need of the same header (12-24, bars set before any run); no game has it switched on:
// S1  a tone mapper that writes R11G11B10 (Rome II's), SceneReaders::tone_mapper_format set: it reads the result, the frame is tone
//     mapped from that draw on, the sharpener and the HUD-less image take the RGBA16 pass after it, once a frame. After the tone
//     mapper, SMAA, CMAA2, TAA, Off: that draw is skipped. S1b the format not set: it reads the game's scene and is skipped.
// S2  a reader behind the tone mapper gets the result; a portrait's tone mapper, the other readers and another texture behind it do
//     not; a frame without a result, or whose scene nobody read before, gives it the game's view, and it starts no evaluation.
// S3  its cb12: 0, 0, the frame's share below 100 %, untouched at 100 %; its view back after it, the next bind its own values.
// S4  a compute first reader: the result at its slot, cb12 1 in its stage; every view, UAV, constant and the shader back after it.
// S5  points the game writes with the CPU into the 1x1 texture its tone mapper reads: the exposure is last frame's, no line about
//     other points. S5b constants at `constant_points_slot` 2: b2's points, not b1's.
// S6  a Debug View with the R11G11B10 target: that target untouched, the view over the pass after it, once; the warp error still
//     against the frame before; no error of the D3D11 debug layer in all of S1-S8.
// S7  render_scale.hlsli SceneReaderShare in a luma pass that scales its uv by the camera's viewport, at 50 %: over the result the
//     same bytes as over a whole picture with the display's viewport. S7b at the place after the tone mapper the game's own bytes.
// S8  FSR, XeSS and FSR in a refused DLSS's place: with readers installed at the first reader, without after the tone mapper.
// `before_tonemap.exe S <the folder with src>` runs these alone, on the debug layer (run.ps1 always does).
// G1 (R-196; built with TW_FRAME_LIGHT, without Attila's table of readers, run.ps1 -Light): what the upscalers get after the tone
//     mapper with the frame's settings as that game's Update() states them (its own lines, cut from its addon.cpp) and its own built
//     passes: in the HDR modes t00's light for DLSS K, FSR and XeSS, its root for L and M; SMAA and CMAA2 told that it is light, in
//     Rendering Mode SDR too. The upscalers and SMAA T2x in SDR: light in Attila, Thrones and the Warhammers (TW_FRAME_SDR_LIGHT; a
//     game whose passes are compiled for light: light there too; its SMAA and CMAA2 read no gamma: tw_aa_frame_gamma has their
//     bits). Greys 0.001 to 4, ratio 1 within 1e-3, the picture back within 3e-3.
// D1 (the same build): an SDR screen's steps 0 to 40 of 255 through DLSS K, FSR and XeSS (an upscaler that changes nothing) come
//     back within 0.1 of a step. Told the light is an encoded picture (planted `hdr_alone`): the darkest are black.
//     DLSS at "After, Linear" (K, L): the light in every mode. SMAA T2x: told light where the upscalers are.
// R5 (the same build, a game whose Update() says encoded_frame: Rome II, bar set before any run): there the picture after the tone
//     mapper is t00's light ^ (1 / the frame's gamma): the upscalers get the light, its root at "After, Square Root" for L and M, in
//     every mode, Gamma Correction on and off, within G1's 1e-3; SMAA, CMAA2 and SMAA T2x are told the frame's gamma.
// G2 (the same build): SMAA and CMAA2 run once a frame, at the tone mapper's draw: the hdr_to_screen draw after it, the same
//     picture encoded at the frame's gamma, dispatches nothing (counted) and keeps its bits; the first one changes at its edge, every
//     frame. The bar was set before any run.
// R3, R4: Rome II (bars set 12-24 before any run): its add-on's own table (the hashes read from its addon.cpp) and exposure shader:
// R3  points {log10 b, b, log10 w, w}, in the two 1x1 textures' turns and as the constants of 32F67EF7 and 682B15ED: preset K's
//     exposure 1 / (w - b) within half a float16 step of the frame's own tone mapper; no line about other points.
// R4  a frame in the order of trace_10_175333 (AD818F92, the selection ring, the points, EE1DA45C into R11G11B10, the depth of field,
//     hdr_to_screen into RGBA16), at 50 and 100 %: one evaluation, at AD818F92, whose result AD818F92 and EE1DA45C read at the display's
//     viewport; with 8466C20C, or any other late draw of the table, behind AD818F92: from the next frame on one evaluation, at
//     EE1DA45C, and AD818F92 reads the game's scene. All of it with EE1DA45C's target as the game's and as the add-on's RGBA16F.
// R4b (bar set 12-24 before any run) EE1DA45C into RGBA16F, its draw hooked as the add-on's text says: with DLSS at After (50 and
//     100 %), SMAA and CMAA2 the method runs once a frame, at hdr_to_screen, and nothing at EE1DA45C (evaluations, compute threads).
// `before_tonemap.exe R <the folder with src>` runs these alone; a third word plants a fault: `ring`, `points`, `drawn` (EE1DA45C's
// draw hooked as hdr_to_screen's).
// F1-F6: FSR's masks for what is see-through (R-2671; bars set 12-23 before their data), the same battle under FSR:
// F1  both masks = a C++ port of AMD's Unreal plugin (PostProcessFFX_FSR3CreateReactiveMask.usf :96-97, :168-170, :180-181, :206-210, its
//     code's defaults 0.8, 1, 0.5) within 1/255 at every pixel, day and night light, 100 and 67 %; 0 where nothing see-through was
//     drawn (clouds, sun, overlay, ground) and where both pictures are above white; nothing written outside the drawn corner.
// F2  the particles' cover: three cards one over another leave (1 - a1)(1 - a2)(1 - a3), within 2/255; the log says that the first one drew.
// F3  Particle Resolution Half and Quarter: the cover as Full's within 2/255 (but for the layer's two texels at a card's rim), from a
//     camera that sees; and with W6's (its picture has no size: every pixel an edge) at every pixel.
// F4  the game's picture is byte for byte the one without the masks; what is bound after every draw too (W8).
// F5  DLSS, Ray Reconstruction, XeSS, TAA, and an FSR that takes no masks: no cover, none written, no hook runs (Ray Reconstruction's
//     own copy apart).
// F6  they start without a new set and without a history reset; DLSS Input at After: 1 - the cover left, and half of it.
// T1-T4 (built with TW_THRONES, run.ps1 -Thrones): Thrones of Britannia's own tables and its two Install lines, cut from its addon.cpp,
//     through command_action's registry in the order they are registered (bars set 12-24 before any run):
// T1  its readers, points pass and late draws have a hook each; the readers are its particle layer's first four.
// T2  Particle Resolution Half: the particles are in the picture the upscaler takes at the luma pass, that frame's; the luma pass and
//     t00 read the result.
// T3  points the game writes with the CPU, another pair every frame: the exposure is 1 / (white - black) of the frame before's.
// T4  the sun's rays (shaders/godrays00_0x6DF94874) over the whole half-size target, the sun in the picture, outside its right edge and
//     below its bottom edge: at 50 % the picture that 100 % gives (at most 0.1 % of the pixels apart; the game's own shader over 5 %),
//     at 100 % the game's picture bit for bit. No RENDER_SCALE_READS row beside it: the share would be taken twice.
//     `before_tonemap.exe W <shipped cso> <our hlsl> [<text> <its replacement>]`: with a fault in our shader.
// `before_tonemap.exe F` runs these alone (`F cost`: and reports what a frame costs); `F factor <shader folder>` and `F white <shader folder>`: the reactive mask at factor 1 and
// the pictures not cut at white, both of which F1 must refuse.
// B22 (R-2992, bars set before any run) the limit of Ray Reconstruction's picture, 4096 middle greys (anti_aliasing.hpp
//     RECONSTRUCTION_BRIGHTEST_GREYS), at 100 % and 50 %: a pixel whose brightest channel is at or under it bit for bit as it was;
//     over it, its light times limit / brightest channel within 1 half-float step; infinite: as 65504,
//     with every upscaler and without a grey too; not a number and below 0: 0. No pixel is cut to the limit while the grey is not
//     known, with DLSS, with Ray Reconstruction refused, with FSR, XeSS, and after the tone mapper.
//     `before_tonemap.exe L` runs it alone; `L luminance <shader folder>`, `L infinite <shader folder>`: cut by the luminance, and
//     without the clamp to 65504, which leaves an infinite channel infinite, not a number under a limit: both of which B22 must refuse.
// W14 the picture before what is see-through is cut as the colour is: the same bits beside the see-through layers under a limit that
//     cuts the battle's own light.
// 12-25 (OLBR's review; bars before their data):
// B28 a frame whose first interface draw finds no main camera (a loading screen's first) has the display's viewport from that draw
//     on; one with a 3D part keeps the render size's.
// B23 XeSS's Ultra Performance at 2560 x 1440: 864 x 486, at least a third [Intel: xess.h:265]; Custom at 25 % as picked.
// B24 after the tone mapper, no result at 50 %: the corner stretched over the display (within 2 half-float steps), the game's target
//     and viewport as it bound them, the next frame at 100 %.
// B25 an upscaler's copy of the frame: none where the frame has a view; where it has none, made, and its light is the upscaler's input.
// B26 storage that cannot be made: asked for again after a wait (ask_again.hpp) at one size and method, at once at another; the frame's viewport is the game's.
// B27 the game's device goes before anti-aliasing made anything (Off, the camera watched): nothing of it held; the shared set stays, and
//     what belongs to another device.
// B29 Direct3D destroys a shader the game let go of inside one of view_share.hpp's calls on the context, on the same thread: its destroy
//     event gets view_share's lock there, at a draw (Bind) and at a present that ends the render scale (Update).
// R1  Reflex's render submission starts at the frame's first call seen: a buffer map, update, copy or viewport; once a frame.
// tests.exe: the exit code is the failures' count (0: all passed).
#include <windows.h>

#include <DirectXPackedVector.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#if defined(TW_FRAME_LIGHT)
#define SI shader_injection
#include "src/games/twattila/frame_gamma.hlsli"
#else
#include "src/games/twattila/particle_layer.hpp"
#endif
#include <embed/shaders.h>
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Before tone mapping test";

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
#if defined(TW_THRONES)
// The registry's own events: none runs here.
extern "C" {
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}
#endif

namespace {

using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::HALF;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr float RESULT = 0.5f;  // the fake upscaler's one value
constexpr float SCENE = 2.f;    // the scene's
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

struct CommandList : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }  // no pipeline state
  void bind_viewports(uint32_t, uint32_t count, const reshade::api::viewport* viewports) override {
    native->RSSetViewports(count, reinterpret_cast<const D3D11_VIEWPORT*>(viewports));
  }
};

// OnPresent's queue: another API's device, so the samplers' tracking (tw_texture_lod_bias' part) stays out.
struct OtherDevice : mock::Device {
  reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d12; }
};
struct Queue : reshade::api::command_queue {
  OtherDevice* owner = nullptr;
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t*) const override {}
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return owner; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return nullptr; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
};

Target MakeTarget(UINT width, UINT height, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Target target;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, target.texture.GetAddressOf()))) return target;
  device->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf());
  device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf());
  return target;
}

void Clear(const Target& target, float value) {
  const std::array<float, 4> colour = {value, value, value, value};
  context->ClearRenderTargetView(target.rtv.Get(), colour.data());
}

// A texture's texels (`bytes` each), row after row.
std::vector<uint8_t> Read(ID3D11Texture2D* texture, UINT bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint8_t> texels(size_t{desc.Width} * desc.Height * bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width * bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch),
                size_t{desc.Width} * bytes);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// An RGBA16F texture W x H as floats.
struct Picture {
  std::vector<uint8_t> texels;
  float At(UINT x, UINT y, UINT channel) const {
    HALF value = 0;
    std::memcpy(&value, texels.data() + (((size_t{y} * W + x) * 4 + channel) * 2), 2);
    return XMConvertHalfToFloat(value);
  }
};

// A buffer's first bytes as a `Value`.
template <typename Value = float>
Value BufferValue(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Value value = {};
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(&value, mapped.pData, sizeof(value));
    context->Unmap(staging.Get(), 0);
  }
  return value;
}

// A half float's step at `value`.
float HalfStep(float value) {
  const float magnitude = std::max(std::abs(value), 6.103515625e-5f);
  return std::exp2(std::floor(std::log2(magnitude)) - 10.f);
}

// `value` (not negative) as a half float store keeps it, rounded toward zero (D3D11.3 spec 3.2.2; WARP and the RTX 5090 do).
float Stored(float value) { return std::floor(value / HalfStep(value)) * HalfStep(value); }

// What the fake helper was asked for, and how it answers.
enum class Result : uint8_t { VALUE, INPUT, NEGATIVE, NONE };
struct Evaluation {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t preset = 0;
  bool reset = false;
  bool ray_reconstruction = false;
  bool exposure_written = false;
  float exposure = 0.f;
  bool before_asked = false;    // the set has the picture before what is see-through
  bool before_written = false;  // and it is this frame's
  bool masks_asked = false;     // the set has FSR's masks
  bool masks_written = false;
  // The helper's feature: made again when any of these changes.
  auto Feature() const { return std::tuple(width, height, preset, ray_reconstruction, exposure_written); }
};
std::vector<Evaluation> evaluations;
// S8's card: CreateTexture2D refuses a shared texture past `shared_bytes_most` (0: no limit) in all since `shared_bytes` was last 0.
using CreateTexture2DFunction = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateTexture2DFunction create_texture_2d = nullptr;
uint64_t shared_bytes = 0;
uint64_t shared_bytes_most = 0;
HRESULT STDMETHODCALLTYPE CreateTexture2DOrRefuse(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if ((desc->MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE) != 0) {
    const uint64_t bytes = uint64_t{reshade::api::format_row_pitch(static_cast<reshade::api::format>(desc->Format), desc->Width)} * desc->Height * desc->ArraySize;
    if (shared_bytes_most != 0 && shared_bytes + bytes > shared_bytes_most) return E_OUTOFMEMORY;
    shared_bytes += bytes;
  }
  return create_texture_2d(self, desc, data, texture);
}

std::vector<uint32_t> empty_sets;  // each empty set's `set_exchange`
uint32_t size_requests = 0;
Result answer = Result::VALUE;

std::atomic<bool> opening = false;  // the helper does not answer yet
bool sizes_given = true;
bool refuses = false;  // Ray Reconstruction (W12)
uint32_t fsr_inputs = 0;  // what the helper's FSR says it takes (F1-F6)

constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> NGX_SIZES = {{
    {W, H}, {2560, 1440}, {2226, 1252}, {1920, 1080}, {1280, 720}}};
// A second display's (2560 x 1440: the real helper's answer, 12-19), and 4K's with an odd Balanced (B17).
constexpr UINT SMALL_W = 2560;
constexpr UINT SMALL_H = 1440;
constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> SMALL_NGX_SIZES = {{
    {SMALL_W, SMALL_H}, {1707, 960}, {1485, 835}, {1280, 720}, {853, 480}}};
constexpr std::array<std::array<uint32_t, 2>, bridge_ns::RENDER_SIZES_MODES> ODD_NGX_SIZES = {{
    {W, H}, {2560, 1440}, {2227, 1253}, {1920, 1080}, {1280, 720}}};
bool odd_sizes = false;
// Ultra Quality's: none, as NGX 310.9.16 answers, or this one (B9).
bridge_ns::RenderSizes ultra_quality = {};

void AnswerRequest(bridge_ns::Shared* shared) {
  // As the real helper (main.cpp, set_handles): a new set's first request closes the last set's handles. Left open, they keep
  // each set's shared 4K textures on the card to the program's end.
  static uint32_t opened_generation = 0;
  static std::vector<uint64_t> set_handles;
  if (shared->generation != opened_generation) {
    for (const uint64_t handle : set_handles) CloseHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)));
    const auto& bridge = bridge_ns::bridge;
    set_handles.assign(bridge.published_handles.begin(), bridge.published_handles.begin() + bridge.published_count);
    opened_generation = shared->generation;
  }
  shared->evaluated = 1;
  if (shared->color == 0) {
    empty_sets.push_back(shared->set_exchange);
    return;
  }
  if (shared->render_sizes_request != 0) {
    ++size_requests;
    const auto& sizes = (shared->output_width == SMALL_W) ? SMALL_NGX_SIZES : (odd_sizes ? ODD_NGX_SIZES : NGX_SIZES);
    for (auto& modes : shared->render_sizes) {
      for (size_t mode = 0; mode < std::size(modes); ++mode) modes[mode] = {.width = sizes[mode][0], .height = sizes[mode][1]};
    }
    for (auto& size : shared->render_sizes_ultra_quality) size = ultra_quality;
    if (shared->render_sizes_output_width != shared->output_width || shared->render_sizes_output_height != shared->output_height) {
      shared->render_sizes_known = 0;
    }
    shared->render_sizes_output_width = shared->output_width;
    shared->render_sizes_output_height = shared->output_height;
    shared->render_sizes_known |= (sizes_given ? shared->render_sizes_request : 0u);
  } else {
    auto& bridge = bridge_ns::bridge;
    Evaluation evaluation = {.width = shared->width, .height = shared->height, .preset = shared->preset, .reset = shared->reset != 0,
                             .ray_reconstruction = shared->ray_reconstruction != 0, .exposure_written = shared->dlss_exposure_written != 0,
                             .before_asked = shared->rr_extra[bridge_ns::RR_EXTRA_COLOR_BEFORE] != 0,
                             .before_written = (shared->rr_extra_written & (1u << bridge_ns::RR_EXTRA_COLOR_BEFORE)) != 0,
                             .masks_asked = shared->fsr_masks[0] != 0 && shared->fsr_masks[1] != 0,
                             .masks_written = shared->fsr_masks_written != 0};
    shared->fsr_inputs = (shared->upscaler == bridge_ns::UPSCALER_FSR ? fsr_inputs : 0u);
    shared->rr_refused = (refuses && evaluation.ray_reconstruction) ? 1u : 0u;
    // DLSS's sizes come with the refusal (main.cpp answer_reconstruction_refused).
    if (shared->rr_refused != 0) shared->render_sizes_known |= 1u << bridge_ns::RENDER_SIZES_DLSS;
    if (evaluation.exposure_written) {
      HALF value = 0;
      std::memcpy(&value, Read(bridge.dlss_exposure_texture.texture.Get(), 2).data(), 2);
      evaluation.exposure = XMConvertHalfToFloat(value);
    }
    evaluations.push_back(evaluation);
    const auto fill = [&](float value) {
      const std::array<float, 4> colour = {value, value, value, value};
      context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), colour.data());
    };
    switch (answer) {
      case Result::VALUE: fill(RESULT); break;
      case Result::INPUT: context->CopyResource(bridge.output.texture.Get(), bridge.color.texture.Get()); break;
      case Result::NEGATIVE: fill(-0.1f); break;
      case Result::NONE: shared->evaluated = 0; break;
    }
  }
  shared->done_value = shared->value;
}

// What a pass's draw can see of the context's state: its objects' addresses, the viewport and the scissor rectangles.
std::vector<uint64_t> State() {
  std::vector<uint64_t> state;
  const auto note = [&state](auto& objects) {
    for (auto* object : objects) {
      state.push_back(reinterpret_cast<uint64_t>(object));
      if (object != nullptr) object->Release();
    }
  };
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  std::array<ID3D11DepthStencilView*, 1> depth = {};
  context->OMGetRenderTargets(8, targets.data(), depth.data());
  note(targets);
  note(depth);
  std::array<ID3D11ShaderResourceView*, 32> views = {};
  context->PSGetShaderResources(0, 32, views.data());
  note(views);
  context->CSGetShaderResources(0, 32, views.data());
  note(views);
  std::array<ID3D11UnorderedAccessView*, 8> writes = {};
  context->CSGetUnorderedAccessViews(0, 8, writes.data());
  note(writes);
  std::array<ID3D11Buffer*, 12> constants = {};  // cb12 changes (B1)
  context->PSGetConstantBuffers(0, 12, constants.data());
  note(constants);
  context->CSGetConstantBuffers(0, 12, constants.data());
  note(constants);
  std::array<ID3D11SamplerState*, 16> samplers = {};
  context->PSGetSamplers(0, 16, samplers.data());
  note(samplers);
  context->CSGetSamplers(0, 16, samplers.data());
  note(samplers);
  std::array<ID3D11ComputeShader*, 1> shader = {};
  context->CSGetShader(shader.data(), nullptr, nullptr);
  note(shader);
  UINT count = 1;
  D3D11_RECT rect = {};
  context->RSGetScissorRects(&count, &rect);
  for (const LONG side : {rect.left, rect.top, rect.right, rect.bottom}) state.push_back(static_cast<uint64_t>(side));
  return state;
}

constexpr D3D11_VIEWPORT FULL = {.Width = W, .Height = H, .MaxDepth = 1.f};
D3D11_VIEWPORT BoundViewport() {
  UINT count = 1;
  D3D11_VIEWPORT viewport = {};
  context->RSGetViewports(&count, &viewport);
  return viewport;
}
bool Covers(const D3D11_VIEWPORT& viewport, UINT width, UINT height) {
  return viewport.TopLeftX == 0.f && viewport.TopLeftY == 0.f && viewport.Width == float(width) && viewport.Height == float(height);
}

// The addon's table (twattila\addon.cpp SCENE_READERS).
constexpr aa::SceneReader LUMA = {.shader_hash = 0x781681E4, .scene_slot = 0};
constexpr aa::SceneReader T00 = {.shader_hash = 0x8BF6B657, .scene_slot = 1, .tone_mapper = true, .points_slot = 0};
constexpr aa::SceneReader T09 = {.shader_hash = 0x95398068, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
constexpr aa::SceneReader T10 = {.shader_hash = 0x6E20B0EF, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
constexpr std::array<aa::SceneReader, 4> READERS = {LUMA, T00, T09, T10};
constexpr std::array<uint32_t, 1> POINTS_SHADERS = {0x00016F65};
constexpr uint32_t LATE_DRAW = 0x0124E91B;  // one of its SCENE_LATE_DRAWS

#if defined(TW_THRONES)
// Its tables' text as its addon.cpp has it (run.ps1 -Thrones).
namespace thrones {
#include "thrones_tables.inc"
constexpr std::array<uint32_t, 1> PARTICLE_VERTEX_SHADER_HASHES = {0x25839CC5};  // rt_scene.hpp's, one of them
}  // namespace thrones
#endif

std::vector<uint32_t> markers;  // Reflex's, as the add-on sends them
int __cdecl NoteMarker(IUnknown*, twattila::reflex::internal::LatencyMarkerParams* params) {
  markers.push_back(params->marker_type);
  return 0;
}

// A reader's draw: what its slot held during it and after it, cb12's share, the viewport, the evaluations before its draw.
struct Draw {
  ComPtr<ID3D11Resource> seen;
  ComPtr<ID3D11ShaderResourceView> after;
  float share = 0.f;
  std::array<float, 4> shares = {};  // all of cb12
  D3D11_VIEWPORT viewport = {};
  size_t evaluations = 0;
};

}  // namespace

int main(int count, char** arguments) {
  const bool masks_alone = count > 1 && std::string_view(arguments[1]) == "F";
  const bool sizes_alone = count > 1 && std::string_view(arguments[1]) == "SIZES";
  const bool before_alone = masks_alone || (count > 1 && std::string_view(arguments[1]) == "W");
  const bool limit_alone = count > 1 && std::string_view(arguments[1]) == "L";
  [[maybe_unused]] const bool other_games_alone = count > 2 && std::string_view(arguments[1]) == "S";
  [[maybe_unused]] const bool rome2_alone = count > 2 && std::string_view(arguments[1]) == "R";
  ComPtr<ID3DBlob> faulty;
#if !defined(TW_FRAME_LIGHT)
  aa::fsr_masks_shader = __aa_fsr_masks;
#endif
  if ((masks_alone || limit_alone) && count > 3) {
    // A planted fault: the shipped text with one value changed.
    struct Fault {
      std::string_view name;
      std::string_view file;
      std::string_view old_text;
      std::string_view new_text;
    };
    constexpr std::array<Fault, 4> FAULTS = {{
        {"factor", "aa_fsr_masks", "= 0.5f * (1.f - left);", "= 1.f * (1.f - left);"},
        {"white", "aa_fsr_masks", "abs(saturate(t_scene.Load(texel).rgb * exposure) - saturate(t_before.Load(texel).rgb * exposure))",
         "abs(t_scene.Load(texel).rgb * exposure - t_before.Load(texel).rgb * exposure)"},
        {"luminance", "aa_dlaa_prepare", "= max(light.r, max(light.g, light.b));", "= dot(light, float3(0.2126f, 0.7152f, 0.0722f));"},
        {"infinite", "aa_dlaa_prepare", "min(max(current.rgb, 0.f), 65504.f)", "max(current.rgb, 0.f)"},
    }};
    const auto fault = std::ranges::find(FAULTS, std::string_view(arguments[2]), &Fault::name);
    bool made = false;
    if (fault != FAULTS.end()) {
      const std::string path = std::format("{}\\{}.cs_5_0.hlsl", arguments[3], fault->file);
      std::ifstream file(path, std::ios::binary);
      std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      if (const size_t at = text.find(fault->old_text); at != std::string::npos) {
        text.replace(at, fault->old_text.size(), fault->new_text);
        made = SUCCEEDED(D3DCompile(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", 0, 0,
                                    faulty.GetAddressOf(), nullptr));
      }
    }
    if (!made) {
      std::printf("FAIL setup: the planted fault %s could not be made\n", arguments[2]);
      return 1;
    }
    if (masks_alone) aa::fsr_masks_shader = {static_cast<const uint8_t*>(faulty->GetBufferPointer()), faulty->GetBufferSize()};
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                               ((other_games_alone || rome2_alone) ? D3D11_CREATE_DEVICE_DEBUG : 0u), nullptr, 0, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  OtherDevice other_device;
  Queue queue;
  queue.owner = &other_device;

  auto& runtime = aa::internal::runtime;
  auto& bridge = bridge_ns::bridge;
#if !defined(TW_FRAME_LIGHT)
  aa::internal::scene_readers = {.readers = READERS, .points_shaders = POINTS_SHADERS, .exposure_shader = __exposure};
#endif

  // The fake helper: this process (its textures' handles duplicate into it), its answers given while the game waits.
  static bridge_ns::Shared shared = {};
  shared.ready = bridge_ns::READY_UP;
  bridge.started = true;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId());
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      while (opening.load() && !stop.load()) Sleep(1);
      AnswerRequest(&shared);
      SetEvent(bridge.done);
    }
  });

  const auto finish = [&] {
    stop.store(true);
    helper.join();
    for (const std::string& line : log_lines) {
      if ((line.find("DLAA:") != std::string::npos) || (line.find("failed") != std::string::npos)) std::printf("  log: %s\n", line.c_str());
    }
    std::printf(failures == 0 ? "BEFORE TONE MAPPING: ALL PASSED\n" : "BEFORE TONE MAPPING: %d FAILED\n", failures);
    std::fflush(stdout);
    // The bridge's session is this process's own: nothing of it to end.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(failures));
    return failures;
  };

  // The main view's camera and depth (a sun light draw's), as tw_trace_guides'.
  const std::array<float, 4 * 36> camera_values = {};
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(camera_values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA camera_data = {.pSysMem = camera_values.data()};
  ComPtr<ID3D11Buffer> camera;
  device->CreateBuffer(&camera_desc, &camera_data, camera.GetAddressOf());
  aa::internal::Camera main_camera = {.valid = true};
  for (size_t index = 0; index < 4; ++index) {
    main_camera.view_projection[index * 5] = 1.f;
    main_camera.inverse_view_projection[index * 5] = 1.f;
    main_camera.projection[index * 5] = 1.f;
    main_camera.inverse_projection[index * 5] = 1.f;
  }
  main_camera.position = {0.f, 0.f, -5.f};
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS,
                                           .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> dsv;
  device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf());
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  device->CreateDepthStencilView(depth.Get(), &dsv_desc, dsv.GetAddressOf());
  static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};

  const Target scene = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
  const Target wide_scene = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target other = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
  const Target output = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target portrait = MakeTarget(512, 512, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target downsample = MakeTarget(960, 540, DXGI_FORMAT_R11G11B10_FLOAT);
  const std::array<Target, 2> points = {MakeTarget(1, 1, DXGI_FORMAT_R32G32_FLOAT), MakeTarget(1, 1, DXGI_FORMAT_R32G32_FLOAT)};
  const auto constant_buffer = [&](const std::array<float, 4>& values) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
    return buffer;
  };
  const ComPtr<ID3D11Buffer> half_share = constant_buffer({0.5f, 0.5f, 0.5f, 0.5f});
  const ComPtr<ID3D11Buffer> constant_points = constant_buffer({0.25f, 4.25f, 0.f, 0.f});  // black, white
  if (!dsv || !scene.srv || !wide_scene.srv || !other.srv || !output.srv || !portrait.srv || !downsample.srv || !points[1].srv || !half_share) {
    std::printf("FAIL setup: the test's textures\n");
    return 1;
  }

  const auto present = [&](const aa::Settings& settings) {
    // As a real present: without it D3D11 keeps every released 4K texture to the program's end.
    context->Flush();
    aa::Update(&swapchain, settings);
    const std::unique_lock lock(runtime.mutex);
    runtime.uploads.clear();
    runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
  };
  const auto sun_draw = [&] {
    context->OMSetRenderTargets(0, nullptr, dsv.Get());
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
    aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  // The game binds the display's viewport (its 3D passes), as ReShade tells the addon of it.
  const auto game_viewport = [&](const D3D11_VIEWPORT& viewport) {
    context->RSSetViewports(1, &viewport);
    aa::internal::OnBindViewports(&commands, 0, 1, reinterpret_cast<const reshade::api::viewport*>(&viewport));
  };
  const auto read = [&](const aa::SceneReader& reader, ID3D11ShaderResourceView* view, ID3D11RenderTargetView* target) {
    context->PSSetShaderResources(reader.scene_slot, 1, &view);
    context->PSSetConstantBuffers(12, 1, half_share.GetAddressOf());  // view_share's callback ran before: a patched reader's share
    context->OMSetRenderTargets(1, &target, nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &reader};
    const auto result = aa::internal::OnSceneRead.template operator()<aa::SceneReader>(command);
    Draw draw = {.viewport = BoundViewport(), .evaluations = evaluations.size()};
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(reader.scene_slot, 1, bound.GetAddressOf());
    if (bound) bound->GetResource(draw.seen.GetAddressOf());
    ComPtr<ID3D11Buffer> share;
    context->PSGetConstantBuffers(12, 1, share.GetAddressOf());
    draw.shares = BufferValue<std::array<float, 4>>(share.Get());
    draw.share = draw.shares[0];
    if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
    context->PSGetShaderResources(reader.scene_slot, 1, draw.after.GetAddressOf());
    return draw;
  };
  // The points pass: this frame's `values` (black, white) into one of the two textures.
  const auto points_draw = [&](size_t index, const std::array<float, 2>& values) {
    context->UpdateSubresource(points[index].texture.Get(), 0, nullptr, values.data(), 8, 0);
    context->OMSetRenderTargets(1, points[index].rtv.GetAddressOf(), nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
    aa::internal::OnPointsDraw(command);
  };
  // A draw of the engine's 3D UI layer into `target`.
  const auto late_draw = [&](const Target& target) {
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
        .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &LATE_DRAW};
    aa::internal::OnLateSceneDraw.template operator()<uint32_t>(command);
    context->OMSetRenderTargets(0, nullptr, nullptr);  // the next pass reads it
  };
  const auto logged_since = [&](size_t from, const char* text) {
    return std::count_if(log_lines.begin() + from, log_lines.end(), [&](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  const auto is_result = [&](const Draw& draw) { return draw.seen.Get() == static_cast<ID3D11Resource*>(runtime.objects.result.Get()); };
  const auto is_game = [&](const Draw& draw, const Target& target) { return draw.seen.Get() == static_cast<ID3D11Resource*>(target.texture.Get()); };
  // A whole frame: the luma pass and t00 into the output.
  const auto frame = [&](const aa::Settings& settings, const Target& lit) {
    present(settings);
    sun_draw();
    game_viewport(FULL);
    const Draw luma = read(LUMA, lit.srv.Get(), downsample.rtv.Get());
    const Draw tone = read(T00, lit.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    return std::pair{luma, tone};
  };
  // As at the game's start: no set, no sizes, nothing seen.
  const auto cold = [&] {
    bridge_ns::Release();
    shared.render_sizes_known = 0;
    runtime.upscaled_frame = runtime.applied_frame = runtime.scene_seen_frame = UINT64_MAX;
    runtime.points = {};
    runtime.no_points = false;
    runtime.upscaler_input.reset();
    evaluations.clear();
    size_requests = 0;
    answer = Result::VALUE;
  };
  const auto features = [&] {
    std::set<decltype(Evaluation{}.Feature())> made;
    for (const auto& evaluation : evaluations) made.insert(evaluation.Feature());
    return made.size();
  };

  const aa::Settings half = {.method = aa::Method::DLAA, .dlaa_preset = 12, .render_scale = 0.5f, .before_tone_map = true,
                             .dlss_mode = bridge_ns::RENDER_SIZES_PERFORMANCE, .object_motion = false, .linear_frame = true};
  aa::Settings native = half;
  native.render_scale = 1.f;
  native.dlss_mode = bridge_ns::RENDER_SIZES_DLAA;
  Clear(scene, SCENE);
  Clear(other, SCENE);

#if defined(TW_FRAME_LIGHT)
  // G1; a game whose frame is encoded there: R5.
  {
    constexpr const char* BAR = (TW_FRAME_ENCODED ? "R5" : "G1");
    struct { float gamma_correction = 0.f; } shader_injection;
    bool hdr = false;
    [[maybe_unused]] const auto IsHDRMode = [&hdr] { return hdr; };
    constexpr float DENORMAL_STEP = 5.9604645e-8f;
    struct Case { const char* name; aa::Method method; uint32_t preset; bool root; bool after_linear = false; };
    for (const Case& one : {Case{"DLSS K", aa::Method::DLAA, 11, false}, Case{"DLSS L", aa::Method::DLAA, 12, true}, Case{"DLSS M", aa::Method::DLAA, 13, true},
                            Case{"FSR", aa::Method::FSR, 0, false}, Case{"XeSS", aa::Method::XESS, 0, false},
                            Case{"DLSS K, After Linear", aa::Method::DLAA, 11, false, true}, Case{"DLSS L, After Linear", aa::Method::DLAA, 12, false, true},
                            Case{"SMAA", aa::Method::SMAA, 0, false}, Case{"CMAA2", aa::Method::CMAA2, 0, false},
                            Case{"SMAA T2x", aa::Method::SMAA_T2X, 0, false}}) {
      for (const bool hdr_mode : {true, false}) {
        for (const float correction : {0.f, 1.f}) {
          hdr = hdr_mode;
          shader_injection.gamma_correction = correction;
          aa::Settings aa_settings = {.method = one.method, .dlaa_preset = one.preset, .tone_mapped_root = !one.after_linear, .object_motion = false};
#include "frame_light_lines.inc"
          const float encoding = TW_FRAME_GAMMA;
          // The greys, 0.001 to 4 of t00's light, as the frame holds them, each a value RGBA16F holds.
          const float written = (TW_FRAME_ENCODED ? encoding : 1.f);
          std::vector<HALF> texels(size_t{W} * H * 4);
          for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
            std::fill_n(&texels[texel * 4], 3, XMConvertFloatToHalf(std::pow(1e-3f * std::pow(4000.f, float(texel % 256) / 255.f), 1.f / written)));
            texels[(texel * 4) + 3] = XMConvertFloatToHalf(1.f);
          }
          cold();
          answer = Result::INPUT;
          for (int index = 0; index < 4; ++index) {
            present(aa_settings);
            sun_draw();
            context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
            context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
            aa::OnTonemapDrawn(&commands);
          }
          if (!aa::Upscales(one.method)) {
            const float told = runtime.objects.uploaded.frame_gamma;
            // A game's passes compiled for light read no gamma; SMAA T2x in SDR: as the upscalers.
            const bool told_light = !TW_FRAME_ENCODED && (hdr || !aa::Temporal(one.method) || TW_FRAME_SDR_LIGHT);
            const bool ran = !aa::Temporal(one.method) || runtime.applied_frame == runtime.frame;
            const bool right = ran && (TW_FRAME_LINEAR_PASSES || told == (told_light ? 1.f : encoding));
            if (!right) std::printf("  %s %s, %s, Gamma Correction %g: told gamma %g%s\n", BAR, one.name, hdr ? "HDR" : "SDR", correction, told, ran ? "" : ", not run");
            CHECK(BAR, right);
            continue;
          }
          const bool ran = !evaluations.empty() && runtime.upscaled_frame == runtime.frame;
          CHECK(BAR, ran);
          if (!ran) continue;
          const bool light = hdr || TW_FRAME_LINEAR_PASSES || TW_FRAME_SDR_LIGHT || TW_FRAME_ENCODED || one.after_linear;
          const float power = (light ? 1.f : encoding) * (one.root ? 0.5f : 1.f);
          const Picture input = {Read(bridge.color.texture.Get(), 8)};
          const Picture result = {Read(output.texture.Get(), 8)};
          float input_off = 0.f;
          float result_off = 0.f;
          for (UINT x = 0; x < 256; ++x) {
            const float grey = XMConvertHalfToFloat(texels[size_t{x} * 4]);
            const float expected = std::pow(std::pow(grey, written), power);
            for (UINT channel = 0; channel < 3; ++channel) {
              const float off = std::abs(input.At(x, 0, channel) - expected);
              if (expected >= 6.103515625e-5f || off > DENORMAL_STEP * 1.01f) input_off = std::max(input_off, off / expected);
              result_off = std::max(result_off, std::abs(result.At(x, 0, channel) - grey) / grey);
            }
          }
          const bool right = input_off <= 1e-3f && (!light || result_off <= 3e-3f);
          std::printf("  %s %s, %s, Gamma Correction %g: the input %.6f off t00's light ^ %.2f, the picture back %.6f off%s\n", BAR, one.name, hdr ? "HDR" : "SDR",
                      correction, input_off, power, result_off, right ? "" : " RED");
          CHECK(BAR, right);
        }
      }
    }
    // Rome II's hook marks one draw into RGBA16 a frame, the encoded one: no second run to look for.
    if (TW_FRAME_ENCODED) return finish();
    // D1: a row of the screen's darkest steps, for a picture too.
    {
      constexpr size_t STEPS = 41;
      hdr = false;
      shader_injection.gamma_correction = 1.f;
      std::vector<HALF> dark(size_t{W} * H * 4);
      for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
        std::fill_n(&dark[texel * 4], 3, XMConvertFloatToHalf(std::pow(float(texel % W % STEPS) / 255.f, float(TW_FRAME_GAMMA))));
        dark[(texel * 4) + 3] = XMConvertFloatToHalf(1.f);
      }
      for (const Case& one : {Case{"DLSS K", aa::Method::DLAA, 11, false}, Case{"FSR", aa::Method::FSR, 0, false}, Case{"XeSS", aa::Method::XESS, 0, false}}) {
        aa::Settings aa_settings = {.method = one.method, .dlaa_preset = one.preset, .object_motion = false};
#include "frame_light_lines.inc"
        cold();
        answer = Result::INPUT;
        for (int index = 0; index < 4; ++index) {
          present(aa_settings);
          sun_draw();
          context->UpdateSubresource(output.texture.Get(), 0, nullptr, dark.data(), W * 8, 0);
          context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
          aa::OnTonemapDrawn(&commands);
        }
        CHECK("D1", !evaluations.empty() && runtime.upscaled_frame == runtime.frame);
        const Picture result = {Read(output.texture.Get(), 8)};
        float off = 0.f;
        std::string shown;
        for (UINT step = 0; step < STEPS; ++step) {
          const float back = 255.f * std::pow(std::max(result.At(step, H / 2, 1), 0.f), 1.f / float(TW_FRAME_GAMMA));
          off = std::max(off, std::abs(back - float(step)));
          shown += std::format(" {:.2f}", back);
        }
        std::printf("  D1 %s, SDR, the screen's steps 0 to %zu come back as%s\n", one.name, STEPS - 1, shown.c_str());
        CHECK("D1", off <= 0.1f);
      }
    }
    // G2: a slanted edge between two greys, t00's light and then the same picture as hdr_to_screen writes it.
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const D3D11_QUERY_DESC count_desc = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
    ComPtr<ID3D11Query> counter;
    device->CreateQuery(&count_desc, counter.GetAddressOf());
    CHECK("G2", screen.rtv && counter);
    if (!screen.rtv || !counter) return finish();
    const auto edge_picture = [&](float power) {
      std::vector<uint8_t> bytes(size_t{W} * H * 8);
      for (UINT y = 0; y < H; ++y) {
        for (UINT x = 0; x < W; ++x) {
          const HALF grey = XMConvertFloatToHalf(std::pow((x < (W / 4) + (y / 3)) ? 0.02f : 0.5f, power));
          const std::array<HALF, 4> texel = {grey, grey, grey, XMConvertFloatToHalf(1.f)};
          std::memcpy(&bytes[(size_t{y} * W + x) * 8], texel.data(), 8);
        }
      }
      return bytes;
    };
    // The hook's draw of `picture` into `target`: the compute shader threads it started.
    const auto hooked_draw = [&](const Target& target, const std::vector<uint8_t>& picture) {
      context->UpdateSubresource(target.texture.Get(), 0, nullptr, picture.data(), W * 8, 0);
      context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
      context->Begin(counter.Get());
      aa::OnTonemapDrawn(&commands);
      context->End(counter.Get());
      D3D11_QUERY_DATA_PIPELINE_STATISTICS counted = {};
      while (context->GetData(counter.Get(), &counted, sizeof(counted), 0) == S_FALSE) Sleep(1);
      return counted.CSInvocations;
    };
    const std::vector<uint8_t> light = edge_picture(1.f);
    for (const Case& one : {Case{"SMAA", aa::Method::SMAA, 0, false}, Case{"CMAA2", aa::Method::CMAA2, 0, false}}) {
      for (const bool hdr_mode : {true, false}) {
        hdr = hdr_mode;
        shader_injection.gamma_correction = 1.f;
        const std::vector<uint8_t> encoded = edge_picture(1.f / TW_FRAME_GAMMA);
        aa::Settings aa_settings = {.method = one.method, .object_motion = false};
#include "frame_light_lines.inc"
        cold();
        present(aa_settings);  // the first frames make the textures
        hooked_draw(output, light);
        for (int index = 0; index < 2; ++index) {
          present(aa_settings);
          const UINT64 first_threads = hooked_draw(output, light);
          const UINT64 second_threads = hooked_draw(screen, encoded);
          const std::vector<uint8_t> first = Read(output.texture.Get(), 8);
          size_t changed = 0;
          for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
            if (std::memcmp(&first[texel * 8], &light[texel * 8], 8) != 0) ++changed;
          }
          const bool kept = Read(screen.texture.Get(), 8) == encoded;
          std::printf("  G2 %s, %s: %d run(s) in the frame; the tone mapper's picture: %zu pixels smoothed, hdr_to_screen's: %s\n", one.name,
                      hdr ? "HDR" : "SDR", int(first_threads != 0) + int(second_threads != 0), changed, kept ? "kept" : "CHANGED");
          CHECK("G2", first_threads != 0 && second_threads == 0);
          CHECK("G2", changed > 1000 && kept);
        }
      }
    }
  }
  return finish();
}
#else
  ComPtr<ID3D11InfoQueue> messages;
  if (other_games_alone || rome2_alone) {
    device.As(&messages);
    CHECK("S6", messages);
    if (!messages) return finish();
    messages->SetMessageCountLimit(~0ull);
  }
  const auto debug_errors = [&] {
    uint32_t errors = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<char> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      if (FAILED(messages->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
      if (++errors <= 5) std::printf("  debug layer: %s\n", message->pDescription);
    }
    return errors;
  };

  if (rome2_alone) {
    const std::string game = std::string(arguments[2]) + "\\src\\games\\twrome2\\";
    const std::string fault = (count > 3 ? arguments[3] : "");
    const auto text_of = [&](const char* name) {
      std::ifstream file(game + name, std::ios::binary);
      return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    };
    // The add-on's own tables: the hashes between `name` and the end of its initializer.
    const std::string addon = text_of("addon.cpp");
    const auto hashes_of = [&](const char* name) {
      std::vector<uint32_t> hashes;
      const size_t from = addon.find(name);
      const size_t to = addon.find(";\n", from) == std::string::npos ? addon.find(";\r\n", from) : addon.find(";\n", from);
      for (size_t at = addon.find("0x", from); at != std::string::npos && at < to; at = addon.find("0x", at + 2)) {
        hashes.push_back(static_cast<uint32_t>(std::stoul(addon.substr(at + 2, 8), nullptr, 16)));
      }
      return hashes;
    };
    std::vector<uint32_t> late_draws = hashes_of("SCENE_LATE_DRAWS = ");
    CHECK("R4", late_draws.size() == 10 && hashes_of("SCENE_READERS = ") == std::vector<uint32_t>({0xAD818F92, 0xEE1DA45C, 0x32F67EF7, 0x682B15ED}));
    CHECK("R3", hashes_of("SCENE_POINTS_SHADERS = ") == std::vector<uint32_t>{0x60373D72});
    constexpr uint32_t RING = 0x8466C20C;
    if (fault == "ring") std::erase(late_draws, RING);
    std::string exposure_text = text_of("exposure.cs_5_0.hlsl");
    constexpr std::string_view SWIZZLE = ": g_constant_points).yw;";
    const size_t swizzle = exposure_text.find(SWIZZLE);
    CHECK("R3", swizzle != std::string::npos);
    if (fault == "points" && swizzle != std::string::npos) exposure_text.replace(swizzle, SWIZZLE.size(), ": g_constant_points).xy;");
    ComPtr<ID3DBlob> exposure;
    CHECK("R3", SUCCEEDED(D3DCompile(exposure_text.data(), exposure_text.size(), "exposure", nullptr, nullptr, "main", "cs_5_0", 0, 0, exposure.GetAddressOf(), nullptr)));
    if (!exposure || late_draws.empty()) return finish();

    // As twrome2\addon.cpp's (run.ps1 of test\tw_rome2_before_tm holds its text to these).
    static constexpr aa::SceneReader ROME_LUMA = {.shader_hash = 0xAD818F92, .scene_slot = 0};
    static constexpr aa::SceneReader ROME_T00 = {.shader_hash = 0xEE1DA45C, .scene_slot = 1, .tone_mapper = true, .points_slot = 0};
    static constexpr aa::SceneReader ROME_T09 = {.shader_hash = 0x32F67EF7, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
    static constexpr aa::SceneReader ROME_T10 = {.shader_hash = 0x682B15ED, .scene_slot = 0, .tone_mapper = true, .constant_points = true};
    static constexpr std::array<aa::SceneReader, 4> ROME_READERS = {ROME_LUMA, ROME_T00, ROME_T09, ROME_T10};
    static constexpr std::array<uint32_t, 1> ROME_POINTS = {0x60373D72};
    aa::internal::scene_readers = {.readers = ROME_READERS,
                                   .points_shaders = ROME_POINTS,
                                   .exposure_shader = {static_cast<const uint8_t*>(exposure->GetBufferPointer()), exposure->GetBufferSize()},
                                   .late_draws = late_draws,
                                   .tone_mapper_format = DXGI_FORMAT_R11G11B10_FLOAT};
    const Target bright = MakeTarget(128, 128, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const Target toned = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
    const Target toned_fine = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const Target* tone_target = &toned;
    const Target blurred = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const std::array<Target, 2> rome_points = {MakeTarget(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT), MakeTarget(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    const D3D11_QUERY_DESC count_desc = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
    ComPtr<ID3D11Query> counter;
    device->CreateQuery(&count_desc, counter.GetAddressOf());
    CHECK("R4", bright.srv && toned.srv && toned_fine.srv && blurred.srv && screen.srv && rome_points[1].srv && counter);
    // The add-on's own rule for its tone mappers' draws (BuildRuntimeData): told to the anti-aliasing at the place before them alone.
    std::string rule = addon;
    std::erase(rule, '\r');
    const bool tone_told_before_alone = fault != "drawn"
                                        && rule.find("for (const uint32_t tone_mapper : {0xEE1DA45Cu, 0x32F67EF7u, 0x682B15EDu}) {\n"
                                                     "    custom_shaders[tone_mapper].on_drawn = [](auto* cmd_list) {\n"
                                                     "      if (twattila::anti_aliasing::internal::before_tone_map.load(std::memory_order_relaxed)) {\n"
                                                     "        twattila::anti_aliasing::OnTonemapDrawn(cmd_list);\n")
                                               != std::string::npos;
    if (failures != 0) return finish();
    // A draw of shader `hash` into the lit scene, hooked where the table has it, as InstallSceneReaders registers it.
    const auto engine_draw = [&](const uint32_t& hash) {
      if (std::ranges::find(late_draws, hash) == late_draws.end()) return;
      context->OMSetRenderTargets(1, scene.rtv.GetAddressOf(), nullptr);
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &hash};
      aa::internal::OnLateSceneDraw.template operator()<uint32_t>(command);
      context->OMSetRenderTargets(0, nullptr, nullptr);
    };
    // One frame; `late`: that shader's draw behind AD818F92 (0: none). `values`: what 60373D72 writes in it, black and white.
    uint32_t turn = 0;
    struct RomeFrame { Draw luma; Draw tone; size_t evaluations = 0; size_t evaluations_at_tone = 0; UINT64 threads_at_tone = 0; UINT64 threads_at_screen = 0; };
    // The hook at a draw: the compute shader threads it started.
    const auto told = [&] {
      context->Begin(counter.Get());
      aa::OnTonemapDrawn(&commands);
      context->End(counter.Get());
      D3D11_QUERY_DATA_PIPELINE_STATISTICS counted = {};
      while (context->GetData(counter.Get(), &counted, sizeof(counted), 0) == S_FALSE) Sleep(1);
      return counted.CSInvocations;
    };
    const auto rome_frame = [&](const aa::Settings& settings, uint32_t late, const std::array<float, 2>& values, const aa::SceneReader& tone_mapper) {
      RomeFrame result = {.evaluations = evaluations.size()};
      present(settings);
      sun_draw();
      game_viewport(FULL);
      result.luma = read(ROME_LUMA, scene.srv.Get(), bright.rtv.Get());
      if (late != 0) engine_draw(late);
      ++turn;
      const std::array<HALF, 4> written = {XMConvertFloatToHalf(std::log10(values[0])), XMConvertFloatToHalf(values[0]),
                                           XMConvertFloatToHalf(std::log10(values[1])), XMConvertFloatToHalf(values[1])};
      if (tone_mapper.points_slot) {
        const Target& points_target = rome_points[turn % 2];
        context->UpdateSubresource(points_target.texture.Get(), 0, nullptr, written.data(), 8, 0);
        context->OMSetRenderTargets(1, points_target.rtv.GetAddressOf(), nullptr);
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
            .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
        aa::internal::OnPointsDraw(command);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        context->PSSetShaderResources(0, 1, rome_points[(turn + 1) % 2].srv.GetAddressOf());
      } else {
        const ComPtr<ID3D11Buffer> constants = constant_buffer({std::log10(values[0]), values[0], std::log10(values[1]), values[1]});
        context->PSSetConstantBuffers(1, 1, constants.GetAddressOf());
      }
      result.tone = read(tone_mapper, scene.srv.Get(), tone_target->rtv.Get());
      if (!tone_told_before_alone || aa::internal::before_tone_map) {
        result.threads_at_tone = told();
      }
      result.evaluations_at_tone = evaluations.size() - result.tone.evaluations;
      context->OMSetRenderTargets(1, blurred.rtv.GetAddressOf(), nullptr);  // the depth of field: no hook of the frame's marks
      context->OMSetRenderTargets(1, screen.rtv.GetAddressOf(), nullptr);
      result.threads_at_screen = told();
      result.evaluations = evaluations.size() - result.evaluations;
      return result;
    };
    constexpr std::array<float, 2> POINTS = {0.25f, 4.25f};

    // R3.
    aa::Settings k = half;
    k.dlaa_preset = 11;
    k.linear_frame = false;
    k.encoded_frame = true;
    for (const aa::SceneReader& tone_mapper : {ROME_T00, ROME_T09, ROME_T10}) {
      cold();
      const size_t logged = log_lines.size();
      std::array<float, 2> last = POINTS;
      for (uint32_t index = 0; index < 8; ++index) {
        // The constants stay as they are: the upscaler takes the frame before's.
        const std::array<float, 2> values = (tone_mapper.points_slot ? std::array<float, 2>{0.125f * float(index + 1), 2.f + (1.5f * float(index))} : POINTS);
        const RomeFrame drawn = rome_frame(k, 0, values, tone_mapper);
        if (index != 0 && drawn.evaluations != 0) {
          const float expected = 1.f / (last[1] - last[0]);
          CHECK("R3", evaluations.back().exposure_written && std::abs(evaluations.back().exposure - expected) <= HalfStep(expected));
        }
        last = values;
      }
      CHECK("R3", evaluations.size() >= 4 && features() == 1 && logged_since(logged, "other black and white points") == 0);
      std::printf("  R3 0x%08X: %zu evaluations, the last exposure %.6f, 1 / (white - black) %.6f\n", tone_mapper.shader_hash, evaluations.size(),
                  evaluations.empty() ? 0.f : evaluations.back().exposure, 1.f / (last[1] - last[0]));
    }

    // R4.
    std::vector<uint32_t> drawn_late = {RING};
    for (const uint32_t hash : late_draws) {
      if (hash != RING) drawn_late.push_back(hash);
    }
    for (const auto& [scale, target] : {std::pair{0.5f, &toned}, std::pair{1.f, &toned}, std::pair{0.5f, &toned_fine}, std::pair{1.f, &toned_fine}}) {
      aa::Settings settings = (scale < 1.f ? half : native);
      settings.linear_frame = false;
      settings.encoded_frame = true;
      tone_target = target;
      for (const uint32_t late : drawn_late) {
        cold();
        runtime.objects.late_scene_draws = false;
        for (int index = 0; index < 5; ++index) rome_frame(settings, 0, POINTS, ROME_T00);
        const auto at_luma = [&](const RomeFrame& drawn) {
          return drawn.evaluations == 1 && drawn.luma.evaluations == evaluations.size() && is_result(drawn.luma) && is_result(drawn.tone)
                 && Covers(drawn.luma.viewport, W, H) && Covers(drawn.tone.viewport, W, H) && (scale == 1.f || (drawn.luma.share == 1.f && drawn.tone.share == 1.f));
        };
        CHECK("R4", at_luma(rome_frame(settings, 0, POINTS, ROME_T00)));
        CHECK("R4", at_luma(rome_frame(settings, late, POINTS, ROME_T00)));
        for (int index = 0; index < 2; ++index) {
          const size_t before = evaluations.size();
          const RomeFrame drawn = rome_frame(settings, late, POINTS, ROME_T00);
          const bool right = drawn.evaluations == 1 && drawn.luma.evaluations == before && is_game(drawn.luma, scene) && drawn.tone.evaluations == before + 1
                             && is_result(drawn.tone) && Covers(drawn.tone.viewport, W, H) && (scale == 1.f || drawn.tone.share == 1.f);
          if (!right) std::printf("  R4 0x%08X behind the first reader at %g: %zu evaluation(s), %zu of them at it\n", late, scale, drawn.evaluations, drawn.luma.evaluations - before);
          CHECK("R4", right);
        }
      }
    }
    // R4b.
    tone_target = &toned_fine;
    struct After { const char* name; aa::Settings settings; };
    std::array<After, 4> afters = {{{"DLSS at After, 50 %", half}, {"DLSS at After, 100 %", native},
                                    {"SMAA", {.method = aa::Method::SMAA, .object_motion = false}}, {"CMAA2", {.method = aa::Method::CMAA2, .object_motion = false}}}};
    for (auto& [name, settings] : afters) {
      settings.before_tone_map = false;
      settings.linear_frame = false;
      settings.encoded_frame = true;
      cold();
      for (int index = 0; index < 5; ++index) rome_frame(settings, 0, POINTS, ROME_T00);
      for (int index = 0; index < 2; ++index) {
        const RomeFrame drawn = rome_frame(settings, 0, POINTS, ROME_T00);
        std::printf("  R4b %s: at EE1DA45C %zu evaluation(s), %llu threads; in the frame %zu, at hdr_to_screen %llu threads\n", name, drawn.evaluations_at_tone,
                    drawn.threads_at_tone, drawn.evaluations, drawn.threads_at_screen);
        CHECK("R4b", drawn.evaluations_at_tone == 0 && drawn.threads_at_tone == 0 && drawn.threads_at_screen != 0);
        CHECK("R4b", drawn.evaluations == (settings.method == aa::Method::DLAA ? 1u : 0u));
      }
    }
    CHECK("R4", debug_errors() == 0);
    std::printf("  R3, R4: done on the debug layer, %zu late draws\n", drawn_late.size());
    return finish();
  }

  if (other_games_alone) {
    namespace command_action = renodx::utils::command_action;
    using Shares = std::array<float, 4>;
    constexpr aa::SceneReader GLOW = {.shader_hash = 0x075C096D, .scene_slot = 0, .behind_tone_mapper = true};
    constexpr aa::SceneReader COMPUTE_LUMA = {.shader_hash = 0x96BCFCBB, .scene_slot = 0, .compute = true};
    constexpr aa::SceneReader CONSTANTS_B2 = {.shader_hash = 0x7759B956, .scene_slot = 0, .tone_mapper = true, .constant_points = true,
                                              .constant_points_slot = 2};
    constexpr float EMPTY = 7.f;  // what no pass here writes
    const Target narrow = MakeTarget(W, H, DXGI_FORMAT_R11G11B10_FLOAT);
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const auto drawn_into = [&](const Target& target) {
      context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
      aa::OnTonemapDrawn(&commands);
    };
    const auto settled = [&](const aa::Settings& settings) {
      cold();
      for (int index = 0; index < 5; ++index) frame(settings, scene);
    };

    // S1, S1b: frame generation and the sharpener on, as in B16 and B19.
    {
      static std::vector<ID3D11Texture2D*> sharpened;
      aa::InstallSharpener([](ID3D11DeviceContext*, ID3D11Texture2D* target, float) { sharpened.push_back(target); });
      static std::array<float, 64> injection = {};
      auto& generation = twattila::frame_generation::internal::state;
      generation.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
      generation.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
      generation.hdr10_pixel_code = __fg_hdr10;
      generation.injection = injection.data();
      generation.injection_bytes = sizeof(injection);
      generation.format = DXGI_FORMAT_R10G10B10A2_UNORM;
      aa::Settings sharp = half;
      sharp.dlss_sharpness = 0.5f;
      sharp.frame_generation = 2;
      const auto tone_mapped = [] { return twattila::frame_history::tonemapped.load(); };
      for (const bool set : {true, false}) {
        const char* bar = (set ? "S1" : "S1b");
        aa::internal::scene_readers.tone_mapper_format = (set ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT);
        cold();
        size_t ran = 0;
        for (int index = 0; index < 6; ++index) {
          const size_t before = evaluations.size();
          sharpened.clear();
          present(sharp);
          sun_draw();
          game_viewport(FULL);
          const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
          const Draw tone = read(T00, scene.srv.Get(), narrow.rtv.Get());
          drawn_into(narrow);
          CHECK(bar, tone_mapped() == set && (runtime.tonemapped_frame == runtime.frame) == set);
          if (evaluations.size() == before) continue;
          ++ran;
          CHECK(bar, sharpened.empty() && !generation.output_drawn && generation.objects.target.Get() != narrow.texture.Get());
          CHECK(bar, is_result(luma) && (set ? is_result(tone) : is_game(tone, scene)));
          drawn_into(narrow);  // the same pass once more: nothing of the later pass's
          CHECK(bar, sharpened.empty() && !generation.output_drawn);
          drawn_into(screen);
          if (set) {
            CHECK("S1", sharpened == std::vector{screen.texture.Get()} && generation.output_drawn && generation.objects.target.Get() == screen.texture.Get());
            drawn_into(screen);
            CHECK("S1", sharpened.size() == 1);
          }
          CHECK(bar, tone_mapped() && evaluations.size() == before + 1);
        }
        CHECK(bar, ran >= 2);
      }
      aa::InstallSharpener(nullptr);
      generation.format = DXGI_FORMAT_UNKNOWN;
      generation.vertex_code = {};
      generation.objects = {};
      // The other methods, and the upscaler after the tone mapper: the draw into the narrow target is none of theirs.
      aa::internal::scene_readers.tone_mapper_format = DXGI_FORMAT_R11G11B10_FLOAT;
      for (const aa::Method method : {aa::Method::DLAA, aa::Method::SMAA, aa::Method::CMAA2, aa::Method::TAA, aa::Method::OFF}) {
        aa::Settings after = half;
        after.method = method;
        after.before_tone_map = false;
        after.dlss_mode = std::nullopt;
        after.camera_cut = true;  // under Off the display's size is read for a host that asks
        cold();
        for (int index = 0; index < 5; ++index) {
          present(after);
          sun_draw();
          game_viewport(FULL);
          const size_t before = evaluations.size();
          CHECK("S1", is_game(read(T00, scene.srv.Get(), narrow.rtv.Get()), scene));
          drawn_into(narrow);
          CHECK("S1", !tone_mapped() && runtime.tonemapped_frame != runtime.frame && runtime.applied_frame != runtime.frame && evaluations.size() == before);
          drawn_into(output);
          CHECK("S1", tone_mapped() && (method == aa::Method::OFF || runtime.tonemapped_frame == runtime.frame));
          if (index == 4) CHECK("S1", evaluations.size() == before + (method == aa::Method::DLAA ? 1 : 0));
        }
      }
    }
    CHECK("S1", debug_errors() == 0);

    // S6.
    {
      messages->ClearStoredMessages();
      aa::internal::scene_readers.tone_mapper_format = DXGI_FORMAT_R11G11B10_FLOAT;
      const auto debug_frame = [&](uint32_t view) {
        aa::Settings settings = half;
        settings.debug_view = view;
        present(settings);
        sun_draw();
        game_viewport(FULL);
        read(LUMA, scene.srv.Get(), downsample.rtv.Get());
        Clear(narrow, EMPTY);
        Clear(screen, EMPTY);
        read(T00, scene.srv.Get(), narrow.rtv.Get());
        const std::vector<uint8_t> untouched = Read(narrow.texture.Get(), 4);
        drawn_into(narrow);
        CHECK("S6", Read(narrow.texture.Get(), 4) == untouched);
        drawn_into(screen);
        const Picture picture = {Read(screen.texture.Get(), 8)};
        Clear(screen, EMPTY);
        drawn_into(screen);
        CHECK("S6", (Picture{Read(screen.texture.Get(), 8)}.At(W / 2, H / 2, 0) == EMPTY));
        return picture;
      };
      for (const uint32_t view : {0u, 1u, 2u, 4u}) {
        cold();
        for (int index = 0; index < 5; ++index) debug_frame(view);
        const Picture still = debug_frame(view);
        for (const auto& [x, y] : std::to_array<std::pair<UINT, UINT>>({{0, 0}, {W - 1, 0}, {0, H - 1}, {W - 1, H - 1}, {W / 2, H / 2}})) {
          CHECK("S6", (still.At(x, y, 0) == EMPTY) == (view == 0));
        }
        if (view != 4) continue;
        // Another light than the frame before's is an error; the same light is none.
        Clear(scene, SCENE * 2.f);
        const Picture changed = debug_frame(view);
        Clear(scene, SCENE);
        std::printf("  S6: warp error at the centre %.4f %.4f %.4f, after a change of light %.4f %.4f %.4f\n", still.At(W / 2, H / 2, 0), still.At(W / 2, H / 2, 1),
                    still.At(W / 2, H / 2, 2), changed.At(W / 2, H / 2, 0), changed.At(W / 2, H / 2, 1), changed.At(W / 2, H / 2, 2));
        bool same = true;
        for (UINT channel = 0; channel < 3; ++channel) same = same && still.At(W / 2, H / 2, channel) == changed.At(W / 2, H / 2, channel);
        CHECK("S6", !same);
      }
      CHECK("S6", debug_errors() == 0);
      aa::internal::scene_readers.tone_mapper_format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    }

    // S2, S3.
    for (const aa::Settings& settings : {half, native}) {
      settled(settings);
      const size_t before = evaluations.size();
      frame(settings, scene);
      CHECK("S2", is_game(read(T00, scene.srv.Get(), portrait.rtv.Get()), scene));
      CHECK("S2", is_game(read(LUMA, scene.srv.Get(), downsample.rtv.Get()), scene));
      CHECK("S2", is_game(read(GLOW, other.srv.Get(), downsample.rtv.Get()), other));
      const Draw glow = read(GLOW, scene.srv.Get(), downsample.rtv.Get());
      CHECK("S2", is_result(glow) && evaluations.size() == before + 1);
      const bool below = settings.render_scale < 1.f;
      ComPtr<ID3D11Buffer> bound;
      context->PSGetConstantBuffers(12, 1, bound.GetAddressOf());
      CHECK("S3", (glow.shares == (below ? Shares{0.f, 0.f, 0.5f, 0.5f} : Shares{0.5f, 0.5f, 0.5f, 0.5f})) && (bound == half_share) == !below);
      CHECK("S3", glow.after == scene.srv);
      twattila::view_share::internal::Bind(context.Get(), {1.f, 1.f, 0.5f, 0.5f}, reshade::api::pipeline_stage::pixel_shader);
      context->PSGetConstantBuffers(12, 1, bound.ReleaseAndGetAddressOf());
      CHECK("S3", (BufferValue<Shares>(bound.Get()) == Shares{1.f, 1.f, 0.5f, 0.5f}));
      // No reader before it in the frame: none of its own.
      present(settings);
      sun_draw();
      CHECK("S2", is_game(read(GLOW, scene.srv.Get(), downsample.rtv.Get()), scene) && evaluations.size() == before + 1 && runtime.scene_end_frame != runtime.frame);
    }
    {
      // At 100 % a frame without an answer has no result.
      settled(native);
      answer = Result::NONE;
      const auto [luma, tone] = frame(native, scene);
      CHECK("S2", is_game(luma, scene) && is_game(tone, scene) && is_game(read(GLOW, scene.srv.Get(), downsample.rtv.Get()), scene));
      answer = Result::VALUE;
    }

    // A dispatch of a compute reader: `during` runs where the game's shader does.
    ComPtr<ID3D11Texture2D> written;
    ComPtr<ID3D11UnorderedAccessView> written_view;
    constexpr D3D11_TEXTURE2D_DESC WRITTEN_DESC = {.Width = 512, .Height = 512, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                   .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    device->CreateTexture2D(&WRITTEN_DESC, nullptr, written.GetAddressOf());
    device->CreateUnorderedAccessView(written.Get(), nullptr, written_view.GetAddressOf());
    const auto dispatch = [&](const aa::SceneReader& reader, auto&& during) {
      command_action::CommandContext<command_action::DispatchArguments> command = {
          .cmd_list = &commands, .arguments = {.group_count_x = 64, .group_count_y = 64, .group_count_z = 1}, .callback_data = &reader};
      const auto result = aa::internal::OnSceneRead.template operator()<aa::SceneReader>(command);
      during();
      if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
    };

    // S4.
    for (const aa::Settings& settings : {half, native}) {
      settled(settings);
      const size_t before = evaluations.size();
      present(settings);
      sun_draw();
      game_viewport(FULL);
      context->CSSetShader(runtime.objects.exposure.Get(), nullptr, 0);
      context->CSSetConstantBuffers(0, 1, constant_points.GetAddressOf());
      context->CSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
      context->CSSetConstantBuffers(12, 1, half_share.GetAddressOf());
      context->CSSetShaderResources(COMPUTE_LUMA.scene_slot, 1, scene.srv.GetAddressOf());
      for (UINT slot : {1u, 7u}) context->CSSetShaderResources(slot, 1, points[1].srv.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, written_view.GetAddressOf(), nullptr);
      const std::vector<uint64_t> state = State();
      dispatch(COMPUTE_LUMA, [&] {
        ComPtr<ID3D11ShaderResourceView> view;
        context->CSGetShaderResources(COMPUTE_LUMA.scene_slot, 1, view.GetAddressOf());
        CHECK("S4", view == runtime.objects.result_srv && evaluations.size() == before + 1);
        ComPtr<ID3D11Buffer> bound;
        context->CSGetConstantBuffers(12, 1, bound.GetAddressOf());
        const float share = (settings.render_scale < 1.f ? 1.f : 0.5f);
        CHECK("S4", (BufferValue<Shares>(bound.Get()) == Shares{share, share, share, share}));
      });
      CHECK("S4", State() == state);
      twattila::view_share::internal::Bind(context.Get(), {0.5f, 0.5f, 0.5f, 0.5f}, reshade::api::pipeline_stage::compute_shader);
      ComPtr<ID3D11Buffer> bound;
      context->CSGetConstantBuffers(12, 1, bound.GetAddressOf());
      CHECK("S4", (BufferValue<Shares>(bound.Get()) == Shares{0.5f, 0.5f, 0.5f, 0.5f}));
      CHECK("S4", is_result(read(T00, scene.srv.Get(), output.rtv.Get())) && evaluations.size() == before + 1);
      aa::OnTonemapDrawn(&commands);
      context->ClearState();
    }

    // S5, S5b.
    {
      aa::Settings k = half;
      k.dlaa_preset = 11;
      cold();
      const size_t logged = log_lines.size();
      size_t exposed = 0;
      for (uint32_t index = 0; index < 8; ++index) {
        const auto white = [](uint32_t number) { return 2.f + (1.5f * float(number)); };
        present(k);
        sun_draw();
        game_viewport(FULL);
        const size_t before = evaluations.size();
        read(LUMA, scene.srv.Get(), downsample.rtv.Get());
        if (evaluations.size() != before && evaluations.back().exposure_written) {
          ++exposed;
          const float expected = 1.f / white(index - 1);
          CHECK("S5", std::abs(evaluations.back().exposure - expected) <= HalfStep(expected));
        }
        const std::array<float, 2> values = {0.f, white(index)};
        context->UpdateSubresource(points[0].texture.Get(), 0, nullptr, values.data(), 8, 0);
        context->PSSetShaderResources(0, 1, points[0].srv.GetAddressOf());
        read(T00, scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      CHECK("S5", exposed >= 3 && logged_since(logged, "other black and white points") == 0);
      cold();
      const ComPtr<ID3D11Buffer> bloom_constants = constant_buffer({8.f, 9.f, 0.f, 0.f});
      for (int index = 0; index < 6; ++index) {
        present(k);
        sun_draw();
        context->PSSetConstantBuffers(1, 1, bloom_constants.GetAddressOf());
        context->PSSetConstantBuffers(2, 1, constant_points.GetAddressOf());
        read(CONSTANTS_B2, scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      CHECK("S5b", !evaluations.empty() && evaluations.back().exposure_written && evaluations.back().exposure == 0.25f);
    }

    // S7, S7b: Warhammer's luma pass's read (nine taps, uv x c29.xy x c31.zw), with ours and with the game's share.
    {
      constexpr std::string_view LUMA_SHADER = R"(
#include "render_scale.hlsli"
cbuffer camera : register(b0) { float4 g_viewport_dimensions; float4 g_render_target_dimensions; }
SamplerState s_bilinear : register(s0);
Texture2D<float4> t_input : register(t0);
RWTexture2D<float4> t_rw_output : register(u0);
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
  const float2 uv = (float2(id.xy) + 0.5f) / 512.f * SHARE(g_viewport_dimensions.xy * g_render_target_dimensions.zw);
  float3 sum = 0.f;
  for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) sum += t_input.SampleLevel(s_bilinear, uv + (float2(x, y) / 1536.f), 0).rgb;
  t_rw_output[id.xy] = float4(sum / 9.f, 1.f);
})";
      const std::string source = std::string(arguments[2]) + "\\src\\games\\twattila\\luma_test.hlsl";
      const auto shader = [&](const char* share) {
        const std::array<D3D_SHADER_MACRO, 2> macros = {{{"SHARE", share}, {}}};
        ComPtr<ID3DBlob> code;
        ComPtr<ID3DBlob> errors;
        ComPtr<ID3D11ComputeShader> made;
        if (FAILED(D3DCompile(LUMA_SHADER.data(), LUMA_SHADER.size(), source.c_str(), macros.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", 0, 0,
                              code.GetAddressOf(), errors.GetAddressOf()))) {
          std::printf("  S7: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled");
          return made;
        }
        device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, made.GetAddressOf());
        return made;
      };
      const ComPtr<ID3D11ComputeShader> ours = shader("SceneReaderShare");
      const ComPtr<ID3D11ComputeShader> games = shader("");
      const auto camera_constants = [&](float width, float height) {
        const std::array<float, 8> values = {width, height, 1.f / width, 1.f / height, float(W), float(H), 1.f / float(W), 1.f / float(H)};
        const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
        ComPtr<ID3D11Buffer> buffer;
        device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
        return buffer;
      };
      const ComPtr<ID3D11Buffer> drawn_camera = camera_constants(float(W) / 2.f, float(H) / 2.f);
      const ComPtr<ID3D11Buffer> display_camera = camera_constants(float(W), float(H));
      constexpr D3D11_SAMPLER_DESC BILINEAR = {.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                               .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP};
      ComPtr<ID3D11SamplerState> bilinear;
      device->CreateSamplerState(&BILINEAR, bilinear.GetAddressOf());
      CHECK("S7", ours && games && bilinear);
      std::vector<HALF> texels(size_t{W} * H * 4);
      for (size_t index = 0; index < texels.size(); ++index) texels[index] = XMConvertFloatToHalf(float((index * 2654435761u) >> 8 & 0xFFFFu) / 16384.f);
      context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
      // `share`: cb12, null as at 100 %.
      const auto bind = [&](ID3D11ComputeShader* luma, ID3D11ShaderResourceView* picture, ID3D11Buffer* camera_buffer, ID3D11Buffer* share) {
        context->CSSetShader(luma, nullptr, 0);
        context->CSSetSamplers(0, 1, bilinear.GetAddressOf());
        context->CSSetConstantBuffers(0, 1, &camera_buffer);
        context->CSSetConstantBuffers(12, 1, &share);
        context->CSSetShaderResources(0, 1, &picture);
        context->CSSetUnorderedAccessViews(0, 1, written_view.GetAddressOf(), nullptr);
      };
      const auto image = [&](ID3D11ComputeShader* luma, ID3D11ShaderResourceView* picture, ID3D11Buffer* camera_buffer, ID3D11Buffer* share) {
        bind(luma, picture, camera_buffer, share);
        context->Dispatch(64, 64, 1);
        return Read(written.Get(), 8);
      };
      cold();
      for (int index = 0; index < 5; ++index) frame(half, wide_scene);
      answer = Result::INPUT;
      const size_t before = evaluations.size();
      present(half);
      sun_draw();
      game_viewport(FULL);
      bind(ours.Get(), wide_scene.srv.Get(), drawn_camera.Get(), half_share.Get());
      std::vector<uint8_t> replaced;
      dispatch(COMPUTE_LUMA, [&] {
        context->Dispatch(64, 64, 1);
        replaced = Read(written.Get(), 8);
      });
      CHECK("S7", evaluations.size() == before + 1);
      context->CSSetShaderResources(0, 1, points[1].srv.GetAddressOf());  // the result is read as a view of its own below
      const std::vector<uint8_t> whole = image(games.Get(), runtime.objects.result_srv.Get(), display_camera.Get(), nullptr);
      const std::vector<uint8_t> corner = image(games.Get(), runtime.objects.result_srv.Get(), drawn_camera.Get(), nullptr);
      CHECK("S7", replaced == whole && replaced != corner);
      for (ID3D11Buffer* share : {half_share.Get(), static_cast<ID3D11Buffer*>(nullptr)}) {
        const std::vector<uint8_t> unchanged = image(games.Get(), wide_scene.srv.Get(), drawn_camera.Get(), share);
        CHECK("S7b", image(ours.Get(), wide_scene.srv.Get(), drawn_camera.Get(), share) == unchanged && unchanged != whole);
      }
      answer = Result::VALUE;
      context->ClearState();
    }

    // S8: the settings as feature_settings.hpp gives them for these three (tw_dlss_rows D7).
    for (const aa::Method method : {aa::Method::FSR, aa::Method::XESS}) {
      aa::Settings settings = half;
      settings.method = method;
      settings.dlss_mode = std::nullopt;
      for (const bool installed : {true, false}) {
        aa::internal::scene_readers.readers = (installed ? std::span<const aa::SceneReader>(READERS) : std::span<const aa::SceneReader>());
        settled(settings);
        const size_t before = evaluations.size();
        present(settings);
        sun_draw();
        game_viewport(FULL);
        const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
        const Draw tone = read(T00, scene.srv.Get(), output.rtv.Get());
        CHECK("S8", luma.evaluations == before + (installed ? 1 : 0) && tone.evaluations == luma.evaluations);
        CHECK("S8", installed ? (is_result(luma) && is_result(tone)) : (is_game(luma, scene) && is_game(tone, scene)));
        aa::OnTonemapDrawn(&commands);
        CHECK("S8", evaluations.size() == before + 1 && shared.upscaler == aa::UpscalerOf(method));
      }
      aa::internal::scene_readers.readers = READERS;
    }
    CHECK("S6", debug_errors() == 0);
    std::printf("  S1-S8: done on the debug layer\n");
    return finish();
  }

  // B22: alone (`L`), or after every other bar.
  const auto limit_bars = [&] {
    context->ClearState();
    runtime.objects = {};
    constexpr float INFINITE_LIGHT = std::numeric_limits<float>::infinity();
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr std::array<float, 2> POINTS = {0.18f, 1.18f};  // black, white
    constexpr float LIMIT = 4096.f * (POINTS[0] + (0.18f * (POINTS[1] - POINTS[0])));  // 1474.56; half of it without the black
    // The scene's light and what Ray Reconstruction gets of it; `cut`: in limits.
    struct Texel {
      std::array<float, 3> light;
      std::array<float, 3> kept;
      bool cut = false;
    };
    constexpr std::array<Texel, 18> TEXELS = {{
        {{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f}},
        {{1e-5f, 3e-4f, 0.02f}, {1e-5f, 3e-4f, 0.02f}},
        {{1.f, 2.f, 3.f}, {1.f, 2.f, 3.f}},
        {{1474.f, 1474.f, 1474.f}, {1474.f, 1474.f, 1474.f}},
        {{1474.f, 1.f, 0.5f}, {1474.f, 1.f, 0.5f}},
        {{1480.f, 1480.f, 1480.f}, {1.f, 1.f, 1.f}, true},
        {{6000.f, 6000.f, 6000.f}, {1.f, 1.f, 1.f}, true},
        {{5896.f, 1474.f, 737.f}, {1.f, 0.25f, 0.125f}, true},
        {{100.f, 200.f, 6000.f}, {1.f / 60.f, 1.f / 30.f, 1.f}, true},
        {{3.f, 6000.f, 1.5f}, {0.0005f, 1.f, 0.00025f}, true},
        {{65504.f, 65504.f, 65504.f}, {1.f, 1.f, 1.f}, true},
        {{INFINITE_LIGHT, 5.f, 7.f}, {1.f, 5.f / 65504.f, 7.f / 65504.f}, true},
        {{INFINITE_LIGHT, INFINITE_LIGHT, 0.f}, {1.f, 1.f, 0.f}, true},
        {{INFINITE_LIGHT, 60000.f, 50000.f}, {1.f, 60000.f / 65504.f, 50000.f / 65504.f}, true},
        {{NOT_A_NUMBER, 5.f, 7.f}, {0.f, 5.f, 7.f}},
        {{NOT_A_NUMBER, 6000.f, 3000.f}, {0.f, 1.f, 0.5f}, true},
        {{-3.f, 5.f, 7.f}, {0.f, 5.f, 7.f}},
        {{-INFINITE_LIGHT, 1.f, 1.f}, {0.f, 1.f, 1.f}},
    }};
    constexpr size_t GREY = 6;  // 6000 in every channel
    std::vector<HALF> texels(size_t{W} * H * 4);
    for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
      const auto& light = TEXELS[(texel % W) % TEXELS.size()].light;
      for (size_t channel = 0; channel < 3; ++channel) texels[(texel * 4) + channel] = XMConvertFloatToHalf(light[channel]);
      texels[(texel * 4) + 3] = XMConvertFloatToHalf(0.25f);
    }
    context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
    const ComPtr<ID3D11Buffer> known = constant_buffer({POINTS[0], POINTS[1], 0.f, 0.f});
    // Eight frames, as the grey comes three late; then the upscaler's colour.
    const auto run = [&](const aa::Settings& settings, const ComPtr<ID3D11Buffer>& points_buffer) {
      cold();
      for (uint32_t index = 0; index < 8; ++index) {
        present(settings);
        if (limit_alone && faulty) {  // each frame: the first one makes the shipped one
          runtime.objects.dlaa_prepare.Reset();
          device->CreateComputeShader(faulty->GetBufferPointer(), faulty->GetBufferSize(), nullptr, runtime.objects.dlaa_prepare.GetAddressOf());
        }
        sun_draw();
        if (settings.ray_reconstruction) runtime.objects.guides_frame = runtime.frame;  // its guides, of no matter here
        game_viewport(FULL);
        context->PSSetConstantBuffers(1, 1, points_buffer.GetAddressOf());
        read(T10, wide_scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      CHECK("B22", !evaluations.empty() && runtime.upscaled_frame == runtime.frame && evaluations.back().ray_reconstruction == settings.ray_reconstruction);
      return Picture{Read(bridge.color.texture.Get(), 8)};
    };
    // The drawn corner's texels, in its first and last row, that are not what they should be.
    const auto wrong = [&](const Picture& picture, bool limited) {
      size_t wrong_texels = 0;
      for (const UINT y : {0u, runtime.render_height - 1}) {
        for (UINT x = 0; x < runtime.render_width; ++x) {
          const Texel& texel = TEXELS[x % TEXELS.size()];
          bool right = picture.At(x, y, 3) == 0.25f;
          for (UINT channel = 0; channel < 3; ++channel) {
            const float value = picture.At(x, y, channel);
            if (limited && texel.cut) {
              const float kept = texel.kept[channel] * LIMIT;
              right = right && std::abs(value - kept) <= HalfStep(kept);  // false for a value that is not a number
            } else {
              const float light = texel.light[channel];
              right = right && value == (light > 0.f ? std::min(XMConvertHalfToFloat(XMConvertFloatToHalf(light)), 65504.f) : 0.f);
            }
          }
          wrong_texels += (right ? 0 : 1);
        }
      }
      return wrong_texels;
    };
    aa::Settings reconstructed = native;
    reconstructed.ray_reconstruction = true;
    aa::Settings reconstructed_half = half;
    reconstructed_half.ray_reconstruction = true;
    CHECK("B22", wrong(run(reconstructed, nullptr), false) == 0 && twattila::middle_grey::latest.load() == 0.f);
    for (const auto& [name, settings] : {std::pair{"100 %", reconstructed}, std::pair{"50 %", reconstructed_half}}) {
      const size_t limited = wrong(run(settings, known), true);
      std::printf("  B22: %s, %u x %u: %zu texels off, the grey %.6f\n", name, runtime.render_width, runtime.render_height, limited, twattila::middle_grey::latest.load());
      CHECK("B22", limited == 0 && runtime.render_width == (settings.render_scale < 1.f ? W / 2 : W)
                       && std::abs(twattila::middle_grey::latest.load() - 0.36f) < 1e-6f);
    }
    // Uncut, the grey known: rays bring light (rt_scene.hpp Configure), whose firefly filter asks for it without Ray Reconstruction too.
    aa::Settings dlss = native;
    dlss.middle_grey = true;
    aa::Settings fsr = dlss;
    fsr.method = aa::Method::FSR;
    aa::Settings xess = dlss;
    xess.method = aa::Method::XESS;
    aa::Settings refused = reconstructed;
    refused.middle_grey = true;
    for (const auto& [name, settings] : {std::pair{"DLSS", dlss}, std::pair{"FSR", fsr}, std::pair{"XeSS", xess}, std::pair{"Ray Reconstruction refused", refused}}) {
      refuses = settings.ray_reconstruction;
      const size_t cut = wrong(run(settings, known), false);
      std::printf("  B22: %s: %zu texels off\n", name, cut);
      CHECK("B22", cut == 0 && twattila::middle_grey::latest.load() > 0.f && bridge.rr_refused == refuses);
      refuses = false;
    }
    // After the tone mapper: its output is not in the scene's light, so no limit, whatever the grey.
    aa::Settings after = reconstructed;
    after.before_tone_map = false;
    after.tone_mapped_root = false;
    cold();
    for (int index = 0; index < 4; ++index) {
      present(after);
      sun_draw();
      runtime.objects.guides_frame = runtime.frame;
      twattila::middle_grey::latest.store(0.36f);
      context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
      context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B22", !evaluations.empty() && evaluations.back().ray_reconstruction);
    if (!evaluations.empty()) {
      const float grey = Picture{Read(bridge.color.texture.Get(), 8)}.At(GREY, 0, 0);
      CHECK("B22", std::abs(grey - 6000.f) <= 2.f * HalfStep(6000.f));  // BT.2020's matrix: its rows sum to 1
    }
  };
  if (limit_alone) {
    limit_bars();
    return finish();
  }

  // S.
  if (!before_alone) {
    aa::Settings balanced = half;
    balanced.render_size_inputs = true;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    balanced.ray_tracing = true;
    balanced.ray_traced_guides = true;
    balanced.late_light = true;
    aa::Settings performance = balanced;
    performance.render_scale = 0.5f;
    performance.dlss_mode = bridge_ns::RENDER_SIZES_PERFORMANCE;
    aa::Settings whole = balanced;
    whole.render_scale = 1.f;
    whole.dlss_mode = bridge_ns::RENDER_SIZES_DLAA;
    odd_sizes = true;
    using Size = std::array<UINT, 2>;
    constexpr Size DISPLAY = {W, H};
    constexpr Size ODD = {2227, 1253};
    constexpr Size HALF = {1920, 1080};
    // A frame as the addon drives it: the set's exchange announced behind Update and made at the present's end.
    const auto present_sized = [&](const aa::Settings& settings) {
      context->Flush();
      aa::Update(&swapchain, settings);
      aa::SetWillChange(&swapchain);
      aa::OnReshadePresent(nullptr);
      const std::unique_lock lock(runtime.mutex);
      runtime.uploads.clear();
      runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
    };
    const auto battle = [&](const aa::Settings& settings, int frames = 1) {
      Draw tone;
      for (int index = 0; index < frames; ++index) {
        present_sized(settings);
        sun_draw();
        game_viewport(FULL);
        read(LUMA, scene.srv.Get(), downsample.rtv.Get());
        tone = read(T00, scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      return tone;
    };
    const auto sets_since = [&](size_t from) { return logged_since(from, "DLAA: a new shared set for"); };
    const auto drawn_size = [&] { return Size{runtime.render_width, runtime.render_height}; };
    const auto input_size = [&] { return Size{bridge.input_width, bridge.input_height}; };
    const auto size_of = [](ID3D11Texture2D* texture) {
      D3D11_TEXTURE2D_DESC desc = {};
      if (texture != nullptr) texture->GetDesc(&desc);
      return Size{desc.Width, desc.Height};
    };
    const auto sized_as = [&](const Size& input) {
      const Size fog = {(input[0] + 3) / 4, (input[1] + 3) / 4};
      const Size mask = {input[0], input[1] + bridge_ns::LightTileRows(input[1])};
      bool right = input_size() == input && bridge.rt_light_tile_row == input[1] && shared.rt_light_tile_row == input[1];
      for (const auto& [texture, size] : std::initializer_list<std::pair<ID3D11Texture2D*, Size>>{
               {bridge.color.texture.Get(), input}, {bridge.depth.texture.Get(), input}, {bridge.motion.texture.Get(), input},
               {bridge.diffuse_albedo.texture.Get(), input}, {bridge.normals.texture.Get(), input}, {bridge.roughness.texture.Get(), input},
               {bridge.rt_positions.texture.Get(), input}, {bridge.rt_geo_normal.texture.Get(), (bridge.options.geo_normal ? input : Size{})}, {bridge.rt_visibility.texture.Get(), input},
               {bridge.rt_ambient.texture.Get(), input}, {bridge.rt_light.texture.Get(), input}, {bridge.rt_bounce.texture.Get(), input},
               {bridge.rt_tint.texture.Get(), input}, {bridge.rt_light_mask.texture.Get(), mask}, {bridge.rt_fog.texture.Get(), fog},
               {bridge.rt_fog_lights.texture.Get(), fog}, {bridge.rt_late_visibility.texture.Get(), input}, {bridge.rt_late_tint.texture.Get(), input},
               {bridge.rt_late_depth.texture.Get(), DISPLAY}, {bridge.rt_late_surface.texture.Get(), DISPLAY}, {bridge.output.texture.Get(), DISPLAY}}) {
        right = right && size_of(texture) == size;
      }
      return right;
    };

    // S1, S2: a cold start with the sizes unknown (the share first, then NGX's), then from mode to mode.
    cold();
    size_t logged = log_lines.size();
    battle(balanced, 8);
    CHECK("S1", sized_as(ODD) && drawn_size() == ODD && !evaluations.empty() && evaluations.back().width == ODD[0]);
    std::printf("  S: %u x %u from a cold start, %td sets, %zu evaluations\n", bridge.input_width, bridge.input_height, sets_since(logged), evaluations.size());
    CHECK("S2", sets_since(logged) == 2);
    logged = log_lines.size();
    battle(balanced, 4);
    for (int index = 0; index < 4; ++index) present_sized(balanced);
    battle(balanced, 4);
    main_camera.position = {500.f, 0.f, -5.f};
    battle(balanced, 2);
    main_camera.position = {0.f, 0.f, -5.f};
    battle(balanced, 2);
    CHECK("S2", sets_since(logged) == 0);
    // The mode changed in a menu.
    present_sized(balanced);
    for (int index = 0; index < 3; ++index) present_sized(performance);
    CHECK("S2", sets_since(logged) == 0 && input_size() == ODD);
    battle(performance);
    CHECK("S2", sets_since(logged) == 0 && input_size() == ODD && drawn_size() == DISPLAY);
    battle(performance, 3);
    CHECK("S1", sized_as(HALF) && drawn_size() == HALF);
    CHECK("S2", sets_since(logged) == 1);
    battle(whole, 3);
    CHECK("S1", sized_as(DISPLAY) && drawn_size() == DISPLAY);
    CHECK("S2", sets_since(logged) == 2);
    // Two changes in two frames.
    battle(performance);
    battle(balanced, 3);
    CHECK("S1", sized_as(ODD) && drawn_size() == ODD);
    CHECK("S2", sets_since(logged) == 4);
    aa::Settings off = performance;
    off.render_size_inputs = false;
    battle(off, 3);
    CHECK("S1", sized_as(DISPLAY) && drawn_size() == HALF);
    cold();
    logged = log_lines.size();
    battle(performance, 8);
    CHECK("S2", sets_since(logged) == 1 && sized_as(HALF));
    // The triangles' own normals are asked for by the motion shader that knows last frame's places, which this test does not load.
    twattila::object_motion::internal::by_past.store(true);
    battle(performance, 3);
    CHECK("S1", bridge.options.geo_normal && sized_as(HALF));
    twattila::object_motion::internal::by_past.store(false);

    // S3 to S5.
    {
      const auto zero = [](ID3D11Texture2D* texture, UINT texel_bytes) {
        const auto texels = Read(texture, texel_bytes);
        return !texels.empty() && std::ranges::all_of(texels, [](auto byte) { return byte == 0; });
      };
      battle(performance, 2);
      const ComPtr<ID3D11Texture2D> last_output = bridge.output.texture;
      const ComPtr<ID3D11Texture2D> last_late_depth = bridge.rt_late_depth.texture;
      const ComPtr<ID3D11Texture2D> last_color = bridge.color.texture;
      const uint64_t last_handle = shared.output;
      bridge.reconstructing = true;
      bridge.reconstruction_answered = true;
      bridge.reset_next = {};
      context->PSSetShaderResources(50, 1, bridge.rt_ambient.srv.GetAddressOf());
      context->PSSetShaderResources(51, 1, other.srv.GetAddressOf());
      empty_sets.clear();
      present_sized(balanced);
      CHECK("S3", bridge.output.texture == last_output && bridge.rt_late_depth.texture == last_late_depth && bridge.color.texture != last_color && sized_as(ODD));
      CHECK("S3", shared.output != 0 && shared.output != last_handle && empty_sets == std::vector<uint32_t>{1} && shared.set_exchange == 0);
      CHECK("S3", bridge.reset_next[bridge_ns::PRESENT_FRAME] && !bridge.reset_next[bridge_ns::EVALUATE]);
      CHECK("S3", zero(bridge.color.texture.Get(), 8) && zero(bridge.rt_bounce.texture.Get(), 8) && zero(bridge.rt_light_mask.texture.Get(), 4));
      CHECK("S4", bridge.reconstructing && bridge.reconstruction_answered);
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> bound;
      context->PSGetShaderResources(50, 1, bound[0].GetAddressOf());
      context->PSGetShaderResources(51, 1, bound[1].GetAddressOf());
      CHECK("S5", bound[0] == nullptr && bound[1] == other.srv);
      battle(balanced, 2);
      bridge.reconstructing = true;
      bridge.reconstruction_answered = true;
      aa::Settings without_late = balanced;
      without_late.late_light = false;
      present_sized(without_late);
      CHECK("S4", !bridge.reconstructing && !bridge.reconstruction_answered && bridge.output.texture != last_output && !bridge.rt_late_depth.texture);
      battle(performance, 3);
    }

    // S6.
    {
      logged = log_lines.size();
      for (int index = 0; index < 3; ++index) present_sized(performance);
      size_t before = evaluations.size();
      battle(performance);
      CHECK("S6", drawn_size() == DISPLAY && evaluations.size() == before && input_size() == HALF);
      battle(performance);
      CHECK("S6", drawn_size() == HALF && evaluations.size() == before + 1);
      shared.ready = 0;
      before = evaluations.size();
      uint32_t held = 0;
      bool stretched = true;
      while (held < 200) {
        const Draw tone = battle(performance);
        if (drawn_size() != HALF) break;
        stretched = stretched && is_result(tone);
        ++held;
      }
      std::printf("  S6: the helper silent: %u frames at the size before\n", held);
      CHECK("S6", held == 120 && stretched && drawn_size() == DISPLAY && evaluations.size() == before && sets_since(logged) == 0);
      shared.ready = bridge_ns::READY_UP;
      battle(performance, 4);
      CHECK("S6", drawn_size() == HALF && evaluations.size() > before && sets_since(logged) == 0);
    }

    // S7: late light goes off between the guides and the first reader.
    for (const bool before_tone_map : {true, false}) {
      aa::Settings settings = performance;
      settings.before_tone_map = before_tone_map;
      battle(settings, 5);
      const size_t before = evaluations.size();
      const uint32_t sets = bridge.sets;
      present_sized(settings);
      sun_draw();
      game_viewport(FULL);
      runtime.settings.late_light = false;
      runtime.objects.guides_frame = runtime.frame;
      const Draw tone = read(T00, scene.srv.Get(), output.rtv.Get());
      context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
      aa::OnTonemapDrawn(&commands);
      CHECK("S7", bridge.sets == sets + 1 && runtime.objects.guides_frame != runtime.frame);
      CHECK("S7", before_tone_map ? (evaluations.size() == before && is_result(tone)) : evaluations.size() == before + 1);
    }

    // S8, S9.
    {
      renodx::utils::vtable::Slot<CreateTexture2DFunction> refusing = {
          .object = device.Get(), .index = 5, .original = &create_texture_2d, .replacement = &CreateTexture2DOrRefuse};
      renodx::utils::vtable::Install(&refusing);
      cold();
      battle(whole, 8);
      shared_bytes = 0;
      battle(performance, 2);
      const uint64_t half_bytes = shared_bytes;
      shared_bytes = 0;
      battle(whole, 2);
      const uint64_t whole_bytes = shared_bytes;
      battle(performance, 2);
      CHECK("S8", sized_as(HALF) && half_bytes != 0 && whole_bytes > 2 * half_bytes);
      // Room for a whole set of half the size and half of what the display's needs more. An exchange keeps some textures; after a refusal
      // they are made anew too.
      cold();
      shared_bytes = 0;
      battle(performance, 8);
      CHECK("S8", sets_since(logged) != 0 && sized_as(HALF));
      const uint64_t cold_bytes = shared_bytes;
      shared_bytes_most = cold_bytes + (whole_bytes - half_bytes) / 2;
      shared_bytes = cold_bytes - half_bytes;
      const size_t refused = log_lines.size();
      present_sized(whole);
      CHECK("S8", bridge.width == 0 && bridge.status.find("not enough video memory at 3840 x 2160: pick a lower Upscaling Mode. It comes on by itself when there is room.") != std::string::npos);
      CHECK("S8", logged_since(refused, "pick a lower Upscaling Mode") == 1);
      battle(whole, 2);
      CHECK("S8", bridge.width == 0);
      shared_bytes = 0;
      battle(performance);
      CHECK("S8", sized_as(HALF));
      battle(performance, 3);
      CHECK("S8", drawn_size() == HALF && evaluations.back().width == HALF[0]);
      std::printf("  S8: %llu MiB an exchange to the display's size, %llu to half of it\n", whole_bytes >> 20, half_bytes >> 20);
      // After the tone mapper the inputs have the display's size in every mode: no mode is named.
      aa::Settings after = performance;
      after.before_tone_map = false;
      shared_bytes_most = 1;
      bridge.set_again = {};
      present_sized(after);
      CHECK("S8", bridge.width == 0 && bridge.status.find("not enough video memory at 3840 x 2160. It comes on by itself when there is room.") != std::string::npos);
      shared_bytes_most = 0;
      bridge.set_again = {};
      renodx::utils::vtable::Uninstall(&refusing);
    }
    cold();
    battle(whole, 3);
    bridge.refused_set = {.width = bridge.width,
                          .height = bridge.height,
                          .input_size = {bridge.input_width, bridge.input_height},
                          .guides = bridge.guides,
                          .ray_tracing = bridge.ray_tracing,
                          .fg_format = bridge.fg_format,
                          .reflections = bridge.reflections,
                          .upscaler = bridge.upscaler,
                          .fg_backend = bridge.fg_backend,
                          .rr_extra = bridge.rr_extra,
                          .hit_distance_fill = bridge.hit_distance_fill,
                          .options = bridge.options};
    bridge_ns::Release();
    bridge.device = nullptr;
    device.As(&bridge.device);
    bridge.set_again = {.at = UINT64_MAX, .failures = 1};
    battle(whole, 2);
    CHECK("S8", bridge.width == 0);
    battle(performance, 2);
    CHECK("S8", sized_as(HALF));
    bridge.set_again = {};
    battle(performance, 3);
    logged = log_lines.size();
    const size_t before = evaluations.size();
    CHECK("S9", !bridge_ns::Evaluate(context.Get(), 1921, 1080, 0.f, 0.f, false, 12) && !bridge_ns::Evaluate(context.Get(), 1920, 1081, 0.f, 0.f, false, 12)
                    && evaluations.size() == before && logged_since(logged, "does not fit the inputs") == 1);
    // S9b: NGX's sizes gone with the set's fence (a GPU reset ended the helper's device), or with another device of the game: a new set
    // in that very frame, no request through the old one.
    ComPtr<ID3D11Device> another;
    D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, another.GetAddressOf(), nullptr, nullptr);
    for (const bool fence_gone : {true, false}) {
      battle(performance, 4);
      const uint32_t sets = bridge.sets;
      const size_t evaluated = evaluations.size();
      if (fence_gone) {
        ComPtr<ID3D11DeviceContext4> context4;
        context.As(&context4);
        context4->Signal(bridge.fence.Get(), UINT64_MAX);
        context->Flush();
        for (int wait = 0; wait < 2000 && bridge.fence->GetCompletedValue() != UINT64_MAX; ++wait) Sleep(1);
        CHECK("S9b", bridge.fence->GetCompletedValue() == UINT64_MAX);
      } else {
        another.As(&bridge.device);
      }
      shared.render_sizes_known = 0;
      battle(performance);
      CHECK("S9b", bridge.sets == sets + 1 && bridge.fence && bridge.fence->GetCompletedValue() != UINT64_MAX && drawn_size() == HALF);
      battle(performance, 5);
      CHECK("S9b", bridge.sets == sets + 1 && !bridge.failed && sized_as(HALF) && drawn_size() == HALF && evaluations.size() > evaluated);
    }
    cold();
    odd_sizes = false;
    if (sizes_alone) return finish();
  }

  // W1-W14: the picture before what is see-through, drawn as the game draws a battle's lit scene.
  {
    namespace layer = twattila::particle_layer;
    using DrawContext = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments>;
    using IndexedContext = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments>;
    // A rectangle of the drawn picture (0-1, y down) at one depth; each pixel its own light, another one each `seed`.
    constexpr std::string_view SHADERS = R"(
cbuffer rect : register(b1) { float4 g_rect; float4 g_colour; float g_depth; uint g_seed; }
void vs(uint id : SV_VertexID, out float4 position : SV_Position) {
  const float2 uv = lerp(g_rect.xy, g_rect.zw, float2(id & 1, id >> 1));
  position = float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), g_depth, 1.f);
}
float4 ps(float4 position : SV_Position) : SV_Target {
  const uint2 pixel = uint2(position.xy);
  const uint3 hash = (pixel.x * uint3(73856093u, 19349663u, 83492791u)) ^ (pixel.y * uint3(83492791u, 73856093u, 19349663u)) ^ (g_seed * 2654435761u);
  return float4(g_colour.rgb * (0.25f + float3((hash >> 7) & 1023u) / 512.f), g_colour.a);
}
void ps_particle(float4 position : SV_Position, out float4 colour : SV_Target0, out float cover : SV_Target1) {
  colour = ps(position);
  cover = g_colour.a;
})";
    const auto compiled = [&](const char* entry, const char* target) {
      ComPtr<ID3DBlob> code;
      D3DCompile(SHADERS.data(), SHADERS.size(), nullptr, nullptr, nullptr, entry, target, 0, 0, code.GetAddressOf(), nullptr);
      return code;
    };
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    const ComPtr<ID3DBlob> vertex_code = compiled("vs", "vs_5_0");
    const ComPtr<ID3DBlob> pixel_code = compiled("ps", "ps_5_0");
    device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex.GetAddressOf());
    device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, pixel.GetAddressOf());
    // The add-on's particles: their cover at the second target.
    ComPtr<ID3D11PixelShader> particle_pixel;
    const ComPtr<ID3DBlob> particle_code = compiled("ps_particle", "ps_5_0");
    device->CreatePixelShader(particle_code->GetBufferPointer(), particle_code->GetBufferSize(), nullptr, particle_pixel.GetAddressOf());
    struct Quad {
      std::array<float, 4> rect = {0.f, 0.f, 1.f, 1.f};
      std::array<float, 4> colour = {};
      float depth = 0.f;
      uint32_t seed = 0;
      std::array<float, 2> padding = {};
    };
    const D3D11_BUFFER_DESC quad_desc = {.ByteWidth = sizeof(Quad), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> quad_buffer;
    device->CreateBuffer(&quad_desc, nullptr, quad_buffer.GetAddressOf());
    constexpr std::array<uint16_t, 4> INDICES = {0, 1, 2, 3};
    const D3D11_BUFFER_DESC index_desc = {.ByteWidth = sizeof(INDICES), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA index_data = {.pSysMem = INDICES.data()};
    ComPtr<ID3D11Buffer> indices;
    device->CreateBuffer(&index_desc, &index_data, indices.GetAddressOf());
    // The game's blends (over, added) and its depth states: written, tested alone (z4 of the traces), none.
    const auto blend_state = [&](D3D11_BLEND destination) {
      D3D11_BLEND_DESC desc = {};
      desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = destination, .BlendOp = D3D11_BLEND_OP_ADD,
                              .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                              .RenderTargetWriteMask = 0x7};
      ComPtr<ID3D11BlendState> state;
      device->CreateBlendState(&desc, state.GetAddressOf());
      return state;
    };
    const auto depth_state = [&](bool tested, bool written) {
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = tested, .DepthWriteMask = (written ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO),
                                             .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
      ComPtr<ID3D11DepthStencilState> state;
      device->CreateDepthStencilState(&desc, state.GetAddressOf());
      return state;
    };
    const ComPtr<ID3D11BlendState> over = blend_state(D3D11_BLEND_INV_SRC_ALPHA);
    const ComPtr<ID3D11BlendState> added = blend_state(D3D11_BLEND_ONE);
    const ComPtr<ID3D11DepthStencilState> written_depth = depth_state(true, true);
    const ComPtr<ID3D11DepthStencilState> tested_depth = depth_state(true, false);
    const ComPtr<ID3D11DepthStencilState> no_depth = depth_state(false, false);
    ComPtr<ID3D11RasterizerState> rasterizer;
    const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf());

    // The display the frames are drawn for, the scene's depth with its read-only view, the tone mapper's output.
    struct Display {
      std::array<UINT, 2> size = {};
      ComPtr<ID3D11DepthStencilView> depth;
      ComPtr<ID3D11DepthStencilView> read_only;
      Target output;
    };
    const auto make_display = [&](UINT width, UINT height) {
      Display display = {.size = {width, height}, .output = MakeTarget(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT)};
      D3D11_TEXTURE2D_DESC desc = depth_desc;
      desc.Width = width;
      desc.Height = height;
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
      D3D11_DEPTH_STENCIL_VIEW_DESC view = dsv_desc;
      device->CreateDepthStencilView(texture.Get(), &view, display.depth.GetAddressOf());
      view.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
      device->CreateDepthStencilView(texture.Get(), &view, display.read_only.GetAddressOf());
      return display;
    };
    const Display full_display = make_display(W, H);
    const Display half_display = make_display(SMALL_W, SMALL_H);
    const Display* display = &full_display;
    const Target eight_bit = MakeTarget(W, H, DXGI_FORMAT_R8G8B8A8_UNORM);
    ComPtr<ID3D11RenderTargetView> multisampled;
    {
      const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R11G11B10_FLOAT,
                                         .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
      device->CreateRenderTargetView(texture.Get(), nullptr, multisampled.GetAddressOf());
    }
    CHECK("W0", vertex && pixel && particle_pixel && quad_buffer && indices && over && added && tested_depth && rasterizer && full_display.read_only && half_display.read_only
                    && eight_bit.rtv && multisampled);

    // The context's state with the output merger's, the rasterizer's and the draw's own.
    const auto draw_state = [&] {
      std::vector<uint64_t> state = State();
      const auto note = [&state](IUnknown* object) {
        state.push_back(reinterpret_cast<uint64_t>(object));
        if (object != nullptr) object->Release();
      };
      ComPtr<ID3D11BlendState> blend;
      std::array<float, 4> factor = {};
      UINT mask = 0;
      context->OMGetBlendState(blend.GetAddressOf(), factor.data(), &mask);
      note(blend.Detach());
      ComPtr<ID3D11DepthStencilState> tested;
      UINT reference = 0;
      context->OMGetDepthStencilState(tested.GetAddressOf(), &reference);
      note(tested.Detach());
      ComPtr<ID3D11RasterizerState> raster;
      context->RSGetState(raster.GetAddressOf());
      note(raster.Detach());
      ComPtr<ID3D11VertexShader> bound_vertex;
      context->VSGetShader(bound_vertex.GetAddressOf(), nullptr, nullptr);
      note(bound_vertex.Detach());
      ComPtr<ID3D11PixelShader> bound_pixel;
      context->PSGetShader(bound_pixel.GetAddressOf(), nullptr, nullptr);
      note(bound_pixel.Detach());
      std::array<ID3D11Buffer*, 2> constants = {};
      context->VSGetConstantBuffers(0, 2, constants.data());
      for (auto* buffer : constants) note(buffer);
      const D3D11_VIEWPORT viewport = BoundViewport();
      for (const float value : {viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height, factor[0]}) state.push_back(std::bit_cast<uint32_t>(value));
      state.push_back(mask);
      state.push_back(reference);
      return state;
    };

    enum class Hook : uint8_t { NONE, FOG, AGAIN, PARTICLES };
    bool hooks_quiet = true;  // no hook asked for a callback since it was set
    ID3D11Buffer* particle_camera = camera.Get();
    const auto draw = [&](Hook hook, const Quad& quad, ID3D11RenderTargetView* target, ID3D11DepthStencilView* depth_view,
                          ID3D11BlendState* blend, ID3D11DepthStencilState* tested, bool indexed = false) {
      context->UpdateSubresource(quad_buffer.Get(), 0, nullptr, &quad, 0, 0);
      context->IASetInputLayout(nullptr);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
      context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
      context->VSSetShader(vertex.Get(), nullptr, 0);
      context->PSSetShader((hook == Hook::PARTICLES ? particle_pixel : pixel).Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, (hook == Hook::PARTICLES ? &particle_camera : camera.GetAddressOf()));
      context->VSSetConstantBuffers(1, 1, quad_buffer.GetAddressOf());
      context->PSSetConstantBuffers(1, 1, quad_buffer.GetAddressOf());
      context->OMSetRenderTargets(1, &target, depth_view);
      context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
      context->OMSetDepthStencilState(tested, 0);
      context->RSSetState(rasterizer.Get());
      const std::vector<uint64_t> before = draw_state();
      // As command_action runs a hook: it, the draw, its callbacks after it.
      const auto run = [&](auto command, const auto& callback, const auto& draw_it) {
        const auto result = callback(command);
        draw_it();
        if (result.post_callback != nullptr || result.finalize_callback != nullptr) hooks_quiet = false;
        if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
        if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
      };
      const auto run_kind = [&](const auto& callback) {
        if (indexed) {
          run(IndexedContext{.cmd_list = &commands, .arguments = {.index_count = 4, .instance_count = 1}}, callback, [&] { context->DrawIndexed(4, 0, 0); });
        } else {
          run(DrawContext{.cmd_list = &commands, .arguments = {.vertex_count = 4, .instance_count = 1}}, callback, [&] { context->Draw(4, 0); });
        }
      };
      switch (hook) {
        case Hook::NONE:      context->Draw(4, 0); break;
        case Hook::FOG:       run_kind(aa::internal::OnFogDrawn); break;
        case Hook::AGAIN:     run_kind(aa::internal::OnDrawnBeforeTransparency); break;
        case Hook::PARTICLES: {
          // The vertex shader's hook, then the pixel shader's; put back in reverse (command_action.hpp).
          DrawContext command = {.cmd_list = &commands, .arguments = {.vertex_count = 4, .instance_count = 1}, .matched_shader_hash = 0xACE33D5D};
          const auto layered = layer::internal::OnParticleDraw(command);
          const auto masked = aa::internal::OnMaskedParticleDraw(command);
          context->Draw(4, 0);
          for (const auto& result : {layered, masked}) {
            if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
          }
          for (const auto& result : {masked, layered}) {
            if (result.finalize_callback == nullptr) continue;
            hooks_quiet = false;
            result.finalize_callback(command, result.post_data);
          }
          break;
        }
      }
      CHECK("W8", draw_state() == before);
    };

    // One frame of a battle, in the order of the 469 traces; what is drawn of it.
    enum class Fog : uint8_t { SCENE, NONE, OTHER, MULTISAMPLED };
    struct Layers {
      Fog fog = Fog::SCENE;
      bool sky = true;           // the overlay, the clouds and the sun
      bool see_through = true;   // the border, the arcs and the particles
      bool broken = false;       // W17's two texels in the solid things' light
      const aa::Settings* switched = nullptr;  // the settings from the fog on
      bool other_targets = false;
      bool late = false;
      uint32_t seed = 0;
      float light = 1.f;                 // every solid thing's light and the sky's x this
      bool points = false;               // the tone mapper's points are bound for it
      std::span<const Quad> cards = {};  // more particles: over, or added light where the colour's alpha is below 0
    };
    constexpr std::array<std::array<float, 4>, 3> SEE_THROUGH = {{{0.1f, 0.55f, 0.9f, 0.6f}, {0.2f, 0.2f, 0.3f, 0.8f}, {0.4f, 0.3f, 0.8f, 0.7f}}};
    constexpr std::array<UINT, 2> BROKEN = {1000, 40};  // in the sky, under the fog and the cloud alone at 50 %
    const auto draw_battle = [&](const aa::Settings& settings, const Target& lit, const Layers& layers) {
      const D3D11_VIEWPORT whole = {.Width = float(display->size[0]), .Height = float(display->size[1]), .MaxDepth = 1.f};
      present(settings);
      layer::Update(&swapchain);
      sun_draw();
      if (settings.ray_reconstruction) runtime.objects.guides_frame = runtime.frame;  // its guides, of no matter here
      game_viewport(whole);
      context->ClearDepthStencilView(display->depth.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      ID3D11RenderTargetView* const target = lit.rtv.Get();
      ID3D11DepthStencilView* const read_only = display->read_only.Get();
      const uint32_t seed = layers.seed * 16;
      draw(Hook::NONE, {.colour = {3.f * layers.light, 5.f * layers.light, 9.f * layers.light, 1.f}, .depth = 1.f, .seed = seed}, target, display->depth.Get(), nullptr, written_depth.Get());
      draw(Hook::NONE, {.rect = {0.f, 0.5f, 1.f, 1.f}, .colour = {0.9f * layers.light, 0.6f * layers.light, 0.2f * layers.light, 1.f}, .depth = 0.5f, .seed = seed + 1}, target,
           display->depth.Get(), nullptr, written_depth.Get());
      if (layers.other_targets) {
        // B7F72E2D: the frame's first particle draw, into an 8-bit picture.
        draw(Hook::PARTICLES, {.colour = {1.f, 1.f, 1.f, 0.5f}, .seed = seed + 2}, eight_bit.rtv.Get(), nullptr, over.Get(), no_depth.Get());
      }
      if (layers.broken) {
        const D3D11_BOX box = {.left = BROKEN[0], .top = BROKEN[1], .right = BROKEN[0] + 2, .bottom = BROKEN[1] + 1, .back = 1};
        constexpr HALF NOT_A_NUMBER = 0x7E00;
        const HALF negative = XMConvertFloatToHalf(-1000.f);
        const std::array<HALF, 8> texels = {NOT_A_NUMBER, NOT_A_NUMBER, NOT_A_NUMBER, 0x3C00, negative, negative, negative, 0x3C00};
        context->OMSetRenderTargets(0, nullptr, nullptr);
        context->UpdateSubresource(lit.texture.Get(), 0, &box, texels.data(), sizeof(texels), 0);
      }
      const Quad fog = {.colour = {0.8f, 0.9f, 1.f, 0.35f}, .seed = seed + 3};
      switch (layers.fog) {
        case Fog::SCENE:        draw(Hook::FOG, fog, target, nullptr, over.Get(), no_depth.Get()); break;
        case Fog::NONE:         break;
        case Fog::OTHER:        draw(Hook::FOG, fog, other.rtv.Get(), nullptr, over.Get(), no_depth.Get()); break;
        case Fog::MULTISAMPLED: draw(Hook::FOG, fog, multisampled.Get(), nullptr, over.Get(), no_depth.Get()); break;
      }
      if (layers.switched != nullptr) runtime.settings = *layers.switched;
      const Quad cloud = {.rect = {0.f, 0.f, 1.f, 0.7f}, .colour = {4.f, 4.f, 4.f, 0.4f}, .depth = 1.f, .seed = seed + 4};
      if (layers.other_targets) {
        // A unit's portrait with a fog of its own, and drawn-again shaders into other targets.
        const D3D11_VIEWPORT small_view = {.Width = 512.f, .Height = 512.f, .MaxDepth = 1.f};
        game_viewport(small_view);
        draw(Hook::FOG, fog, portrait.rtv.Get(), nullptr, over.Get(), no_depth.Get());
        draw(Hook::AGAIN, cloud, portrait.rtv.Get(), nullptr, over.Get(), no_depth.Get(), true);
        draw(Hook::AGAIN, cloud, target, nullptr, over.Get(), no_depth.Get(), true);  // a corner of the scene alone: not the main view
        game_viewport(whole);
        draw(Hook::AGAIN, cloud, other.rtv.Get(), read_only, over.Get(), tested_depth.Get(), true);
      }
      if (layers.sky) {
        draw(Hook::AGAIN, {.rect = {0.3f, 0.45f, 0.7f, 0.65f}, .colour = {0.3f, 0.2f, 0.1f, 0.8f}, .seed = seed + 5}, target, nullptr, over.Get(), no_depth.Get());
      }
      if (layers.see_through) {
        draw(Hook::NONE, {.rect = SEE_THROUGH[0], .colour = {6.f, 0.5f, 0.2f, 0.6f}, .depth = 0.4f, .seed = seed + 6}, target, read_only, over.Get(), tested_depth.Get());
        draw(Hook::NONE, {.rect = SEE_THROUGH[1], .colour = {2.f, 1.f, 0.1f, 0.5f}, .depth = 0.4f, .seed = seed + 7}, target, read_only, over.Get(), tested_depth.Get());
      }
      if (layers.sky) {
        draw(Hook::AGAIN, cloud, target, read_only, over.Get(), tested_depth.Get(), true);
        draw(Hook::AGAIN, {.rect = {0.2f, 0.1f, 0.9f, 0.6f}, .colour = {5.f, 4.f, 3.f, 0.3f}, .depth = 1.f, .seed = seed + 8}, target, read_only, over.Get(), tested_depth.Get(), true);
        draw(Hook::AGAIN, {.rect = {0.6f, 0.2f, 0.7f, 0.55f}, .colour = {40.f, 30.f, 9.f, 1.f}, .depth = 1.f, .seed = seed + 9}, target, read_only, added.Get(), tested_depth.Get(), true);
      }
      if (layers.see_through) {
        draw(Hook::PARTICLES, {.rect = SEE_THROUGH[2], .colour = {0.5f, 0.4f, 0.3f, 0.7f}, .depth = 0.3f, .seed = seed + 10}, target, read_only, over.Get(), tested_depth.Get());
      }
      for (Quad card : layers.cards) {
        const bool glow = card.colour[3] < 0.f;
        card.colour[3] = std::abs(card.colour[3]);
        draw(Hook::PARTICLES, card, target, read_only, (glow ? added : over).Get(), tested_depth.Get());
      }
      if (layers.other_targets) {
        // DAE0CBD9: a last draw against the scene's depth, into another target.
        draw(Hook::NONE, cloud, other.rtv.Get(), read_only, over.Get(), tested_depth.Get());
      }
      // The first reader: the particles' layer goes in, then the upscaler runs.
      context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
      DrawContext reader = {.cmd_list = &commands, .arguments = {.vertex_count = 4, .instance_count = 1}};
      layer::internal::OnLayerReader(reader);
      read(LUMA, lit.srv.Get(), downsample.rtv.Get());
      if (layers.late) late_draw(lit);
      if (layers.points) context->PSSetShaderResources(0, 1, points[1].srv.GetAddressOf());
      const Draw tone = read(T00, lit.srv.Get(), display->output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      context->PSSetShaderResources(0, 2, std::array<ID3D11ShaderResourceView*, 2>{}.data());
      return tone;
    };

    const auto format_of = [](ID3D11Texture2D* texture) {
      D3D11_TEXTURE2D_DESC desc = {};
      if (texture != nullptr) texture->GetDesc(&desc);
      return desc.Format;
    };
    // A picture's texels as RGBA16F: R11G11B10F's exactly (a half float has its exponents and more digits), its alpha 1.
    const auto half_plane = [&](ID3D11Texture2D* texture) {
      if (format_of(texture) != DXGI_FORMAT_R11G11B10_FLOAT) return Read(texture, 8);
      const std::vector<uint8_t> packed = Read(texture, 4);
      std::vector<uint8_t> texels(packed.size() * 2);
      for (size_t at = 0; at < packed.size(); at += 4) {
        uint32_t word = 0;
        std::memcpy(&word, packed.data() + at, 4);
        const std::array<HALF, 4> halves = {static_cast<HALF>((word & 0x7FFu) << 4), static_cast<HALF>(((word >> 11) & 0x7FFu) << 4),
                                            static_cast<HALF>((word >> 22) << 5), HALF{0x3C00}};
        std::memcpy(texels.data() + (at * 2), halves.data(), 8);
      }
      return texels;
    };
    // The upscaler's colour, and the picture before (empty: the set has none).
    const auto colour_plane = [&] { return half_plane(bridge.color.texture.Get()); };
    const auto before_plane = [&] {
      const auto& texture = bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE].texture;
      return texture ? half_plane(texture.Get()) : std::vector<uint8_t>{};
    };
    // How many of the drawn corner's pixels differ in any bit, those in one of `left_out` (0-1) not counted.
    const auto differing = [&](const std::vector<uint8_t>& first, const std::vector<uint8_t>& second, std::span<const std::array<float, 4>> left_out = {}) {
      const size_t width = display->size[0];
      if (first.size() != width * display->size[1] * 8 || second.size() != first.size()) return SIZE_MAX;
      size_t count = 0;
      for (UINT y = 0; y < runtime.render_height; ++y) {
        for (UINT x = 0; x < runtime.render_width; ++x) {
          const size_t at = ((y * width) + x) * 8;
          if (std::memcmp(first.data() + at, second.data() + at, 8) == 0) continue;
          const float u = (float(x) + 0.5f) / float(runtime.render_width);
          const float v = (float(y) + 0.5f) / float(runtime.render_height);
          count += std::ranges::none_of(left_out, [&](const auto& rect) { return u > rect[0] && u < rect[2] && v > rect[1] && v < rect[3]; }) ? 1 : 0;
        }
      }
      return count;
    };
    // Every texel right of and below the drawn corner is `value`.
    const auto outside_is = [&](ID3D11Texture2D* texture, float value) {
      constexpr UINT bytes = 8;
      const std::vector<uint8_t> texels = half_plane(texture);
      const std::vector<uint8_t> expected(texels.end() - bytes, texels.end());  // the last texel is outside; its value below
      std::array<HALF, 3> last = {};
      std::memcpy(last.data(), expected.data(), sizeof(last));
      if (std::ranges::any_of(last, [&](HALF channel) { return XMConvertHalfToFloat(channel) != value; })) return false;
      for (UINT y = 0; y < display->size[1]; ++y) {
        for (UINT x = (y < runtime.render_height ? runtime.render_width : 0); x < display->size[0]; ++x) {
          if (std::memcmp(texels.data() + (((size_t{y} * display->size[0]) + x) * bytes), expected.data(), bytes) != 0) return false;
        }
      }
      return true;
    };
    const auto written = [&] { return !evaluations.empty() && evaluations.back().before_written; };
    const auto asked = [&] { return !evaluations.empty() && evaluations.back().before_asked; };

    aa::Settings with_before = native;
    with_before.ray_reconstruction = true;
    with_before.color_before_transparency = true;
    aa::Settings two_thirds = with_before;
    two_thirds.render_scale = 0.667f;
    two_thirds.dlss_mode = bridge_ns::RENDER_SIZES_QUALITY;
    aa::Settings performance = with_before;
    performance.render_scale = 0.5f;
    performance.dlss_mode = bridge_ns::RENDER_SIZES_PERFORMANCE;
    const auto settle = [&](const aa::Settings& settings, const Target& lit, const Layers& layers = {}) {
      cold();
      for (uint32_t index = 0; index < 6; ++index) draw_battle(settings, lit, layers);
    };
    // The particles' camera: one that sees, 1 + 3 x the depth in front of the eye at the drawn size (c17-c20, c29: light_bounce.hlsli's
    // camera), or the battle's, which has no size (every pixel an edge, nothing right in the particles' layer).
    ComPtr<ID3D11Buffer> seeing_camera;
    device->CreateBuffer(&camera_desc, nullptr, seeing_camera.GetAddressOf());
    const auto look = [&](bool sees) {
      std::array<float, 4 * 36> seeing = {};
      seeing[17 * 4] = seeing[(18 * 4) + 1] = seeing[(19 * 4) + 3] = seeing[(20 * 4) + 3] = 1.f;
      seeing[(19 * 4) + 2] = 3.f;
      const std::array<float, 2> drawn = {float(runtime.render_width), float(runtime.render_height)};
      std::ranges::copy(std::array{drawn[0], drawn[1], 1.f / drawn[0], 1.f / drawn[1]}, seeing.begin() + (29 * 4));
      context->UpdateSubresource(seeing_camera.Get(), 0, nullptr, seeing.data(), 0, 0);
      particle_camera = (sees ? seeing_camera : camera).Get();
    };
#if defined(TW_THRONES)
    // T1-T4.
    {
      using namespace thrones;
      namespace action = renodx::utils::command_action;
      context->ClearState();
#include "thrones_install.inc"
      const auto hooks_of = [](uint32_t shader) {
        std::vector<action::internal::CallbackRegistration> hooks;
        if (action::internal::shared.data != nullptr) {
          action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(shader, [&](const auto& entry) {
            for (const auto& hook : entry.second) {
              if (hook.command_types == action::COMMAND_TYPE_DRAW) hooks.push_back(hook);
            }
          });
        }
        return hooks;
      };
      // A draw of `shader` through its hooks, in their order, as command_action.hpp RunCallbacks; `during` is the draw.
      const auto hooked = [&](uint32_t shader, const auto& during) {
        DrawContext command = {.cmd_list = &commands, .arguments = {.vertex_count = 4, .instance_count = 1}, .matched_shader_hash = shader};
        std::vector<action::CallbackResult<DrawContext>> results;
        for (const auto& hook : hooks_of(shader)) {
          hook.invoke(&command, hook.callback_data, &results.emplace_back());
        }
        during();
        for (size_t index = results.size(); index-- > 0;) {
          if (results[index].finalize_callback != nullptr) results[index].finalize_callback(command, results[index].post_data);
        }
      };
      const auto seen_at = [&](UINT slot) {
        ComPtr<ID3D11ShaderResourceView> view;
        ComPtr<ID3D11Resource> resource;
        context->PSGetShaderResources(slot, 1, view.GetAddressOf());
        if (view) view->GetResource(resource.GetAddressOf());
        return resource;
      };

      for (size_t index = 0; index < SCENE_READERS.size(); ++index) {
        CHECK("T1", hooks_of(SCENE_READERS[index].shader_hash).size() == 2 && PARTICLE_LAYER_READERS[index] == SCENE_READERS[index].shader_hash);
      }
      for (const uint32_t shader : SCENE_POINTS_SHADERS) CHECK("T1", hooks_of(shader).size() == 1);
      for (const uint32_t shader : SCENE_LATE_DRAWS) CHECK("T1", hooks_of(shader).size() == 1);

      constexpr std::array<float, 4> CARD = {0.4f, 0.3f, 0.8f, 0.7f};
      aa::Settings preset_k = native;
      preset_k.dlaa_preset = 11;
      std::array<float, 2> written_points = {0.25f, 4.25f};
      // A frame in the game's order: the ground, a particle or none, the luma pass, the CPU's points, t00.
      const auto thrones_frame = [&](bool particle) {
        present(preset_k);
        layer::Update(&swapchain);
        sun_draw();
        game_viewport(FULL);
        context->ClearDepthStencilView(display->depth.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
        draw(Hook::NONE, {.colour = {0.9f, 0.6f, 0.2f, 1.f}, .depth = 0.5f, .seed = 1}, scene.rtv.Get(), display->depth.Get(), nullptr, written_depth.Get());
        if (particle) {
          draw(Hook::PARTICLES, {.rect = CARD, .colour = {6.f, 5.f, 4.f, 0.7f}, .depth = 0.3f, .seed = 2}, scene.rtv.Get(), display->read_only.Get(),
               over.Get(), tested_depth.Get());
        }
        const size_t before = evaluations.size();
        context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
        context->PSSetShaderResources(0, 1, scene.srv.GetAddressOf());
        bool right = false;
        hooked(0x781681E4, [&] { right = evaluations.size() == before + 1 && seen_at(0).Get() == static_cast<ID3D11Resource*>(runtime.objects.result.Get()); });
        context->UpdateSubresource(points[0].texture.Get(), 0, nullptr, written_points.data(), 8, 0);
        context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
        context->PSSetShaderResources(0, 2, std::array{points[0].srv.Get(), scene.srv.Get()}.data());
        hooked(0x8BF6B657, [&] { right = right && seen_at(1).Get() == static_cast<ID3D11Resource*>(runtime.objects.result.Get()); });
        right = right && seen_at(1).Get() == static_cast<ID3D11Resource*>(scene.texture.Get());
        aa::OnTonemapDrawn(&commands);
        context->PSSetShaderResources(0, 2, std::array<ID3D11ShaderResourceView*, 2>{}.data());
        return right && evaluations.size() == before + 1;
      };

      // T2.
      layer::half_resolution_row = 1.f;
      cold();
      for (int index = 0; index < 6; ++index) thrones_frame(false);
      look(true);
      thrones_frame(true);  // the layer's textures
      CHECK("T2", thrones_frame(false));
      const std::vector<uint8_t> bare = colour_plane();
      CHECK("T2", thrones_frame(true));
      CHECK("T2", layer::internal::runtime.closed_frame == layer::internal::runtime.frame);
      const std::vector<uint8_t> with_particle = colour_plane();
      const size_t changed = differing(bare, with_particle);
      const size_t changed_elsewhere = differing(bare, with_particle, std::to_array<std::array<float, 4>>({{CARD[0] - 0.01f, CARD[1] - 0.01f, CARD[2] + 0.01f, CARD[3] + 0.01f}}));
      std::printf("  T2 the particle changed %zu pixels of the upscaler's input, %zu of them outside its card\n", changed, changed_elsewhere);
      CHECK("T2", changed != SIZE_MAX && float(changed) > 0.9f * (CARD[2] - CARD[0]) * (CARD[3] - CARD[1]) * float(W) * float(H) && changed_elsewhere == 0);
      layer::half_resolution_row = 0.f;
      look(false);

      // T3.
      cold();
      const size_t log_from = log_lines.size();
      for (int index = 0; index < 6; ++index) thrones_frame(false);
      for (const auto& pair : std::to_array<std::array<float, 2>>({{0.25f, 2.25f}, {0.5f, 8.5f}, {0.125f, 1.125f}, {0.f, 4.f}})) {
        const float expected = 1.f / (written_points[1] - written_points[0]);
        written_points = pair;
        CHECK("T3", thrones_frame(false));
        CHECK("T3", !evaluations.empty() && evaluations.back().exposure_written && std::abs(evaluations.back().exposure - expected) <= 1e-3f * expected);
      }
      CHECK("T3", logged_since(log_from, "other black and white points") == 0);

      // T4: the depth is ground in blocks of 64 texels of the 50 % picture, or sky (1).
      if (count > 3) {
        std::ifstream file(arguments[2], std::ios::binary);
        const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        std::ifstream our_file(arguments[3], std::ios::binary);
        std::string our_text((std::istreambuf_iterator<char>(our_file)), std::istreambuf_iterator<char>());
        if (count > 5) {
          const size_t at = our_text.find(arguments[4]);
          CHECK("T4 fault", at != std::string::npos);
          if (at != std::string::npos) our_text.replace(at, std::string_view(arguments[4]).size(), arguments[5]);
        }
        CHECK("T4", std::ranges::find(RENDER_SCALE_READS, 0x6DF94874u, &twattila::view_share::RegionRead::shader_hash) == RENDER_SCALE_READS.end());
        ComPtr<ID3DBlob> our_code;
        ComPtr<ID3DBlob> errors;
        D3DCompile(our_text.data(), our_text.size(), arguments[3], nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "ps_4_0",
                   D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, our_code.GetAddressOf(), errors.GetAddressOf());
        if (!our_code && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
        ComPtr<ID3D11PixelShader> game_shader;
        ComPtr<ID3D11PixelShader> our_shader;
        device->CreatePixelShader(code.data(), code.size(), nullptr, game_shader.GetAddressOf());
        if (our_code) device->CreatePixelShader(our_code->GetBufferPointer(), our_code->GetBufferSize(), nullptr, our_shader.GetAddressOf());
        CHECK("T4", game_shader && our_shader);
        if (!game_shader || !our_shader) return finish();
        const Target whole_depth = MakeTarget(W, H, DXGI_FORMAT_R32_FLOAT);
        const Target corner_depth = MakeTarget(W, H, DXGI_FORMAT_R32_FLOAT);
        const Target rays = MakeTarget(W / 2, H / 2, DXGI_FORMAT_R16_FLOAT);
        const auto depth_at = [](UINT x, UINT y) { return ((((x / 64) * 73856093u) ^ ((y / 64) * 19349663u)) & 4u) != 0 ? 1.f : 0.5f; };
        std::vector<float> texels(size_t{W} * H);
        for (UINT y = 0; y < H; ++y) {
          for (UINT x = 0; x < W; ++x) texels[(size_t{y} * W) + x] = depth_at(x / 2, y / 2);
        }
        context->UpdateSubresource(whole_depth.texture.Get(), 0, nullptr, texels.data(), W * 4, 0);
        for (UINT y = 0; y < H; ++y) {
          for (UINT x = 0; x < W; ++x) texels[(size_t{y} * W) + x] = (x < W / 2 && y < H / 2) ? depth_at(x, y) : 1.f;
        }
        context->UpdateSubresource(corner_depth.texture.Get(), 0, nullptr, texels.data(), W * 4, 0);
        // The pass after the tone mapper: g_screen_size (c27) and the viewport (c29) the display's.
        std::array<float, 4 * 36> screen_camera = {};
        for (const size_t at : {27, 29, 30}) std::ranges::copy(std::array{float(W), float(H), 1.f / float(W), 1.f / float(H)}, screen_camera.begin() + (at * 4));
        const D3D11_SUBRESOURCE_DATA screen_data = {.pSysMem = screen_camera.data()};
        ComPtr<ID3D11Buffer> screen_constants;
        device->CreateBuffer(&camera_desc, &screen_data, screen_constants.GetAddressOf());
        ComPtr<ID3D11Buffer> sun_position;
        const ComPtr<ID3D11Buffer> behind_share = constant_buffer({1.f, 1.f, 0.5f, 0.5f});
        constexpr D3D11_SAMPLER_DESC POINT = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP};
        ComPtr<ID3D11SamplerState> point_sampler;
        device->CreateSamplerState(&POINT, point_sampler.GetAddressOf());
        const Quad full_screen = {};
        const auto rays_of = [&](ID3D11PixelShader* shader, const Target& depth_picture, ID3D11Buffer* share) {
          context->ClearState();
          context->UpdateSubresource(quad_buffer.Get(), 0, nullptr, &full_screen, 0, 0);
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
          context->VSSetShader(vertex.Get(), nullptr, 0);
          context->VSSetConstantBuffers(1, 1, quad_buffer.GetAddressOf());
          context->PSSetShader(shader, nullptr, 0);
          context->PSSetConstantBuffers(0, 1, screen_constants.GetAddressOf());
          context->PSSetConstantBuffers(1, 1, sun_position.GetAddressOf());
          context->PSSetConstantBuffers(twattila::view_share::internal::SLOT, 1, &share);
          context->PSSetSamplers(0, 1, point_sampler.GetAddressOf());
          context->PSSetShaderResources(0, 1, depth_picture.srv.GetAddressOf());
          context->RSSetState(rasterizer.Get());
          const D3D11_VIEWPORT viewport = {.Width = float(W / 2), .Height = float(H / 2), .MaxDepth = 1.f};
          context->RSSetViewports(1, &viewport);
          context->OMSetRenderTargets(1, rays.rtv.GetAddressOf(), nullptr);
          context->Draw(4, 0);
          return Read(rays.texture.Get(), 2);
        };
        const auto apart = [](const std::vector<uint8_t>& first, const std::vector<uint8_t>& second) {
          size_t pixels = 0;
          for (size_t at = 0; at + 1 < first.size(); at += 2) {
            if (std::memcmp(&first[at], &second[at], 2) != 0) ++pixels;
          }
          return float(pixels) / float(first.size() / 2);
        };
        for (const auto& sun : std::to_array<std::array<float, 2>>({{0.55f, 0.4f}, {1.12f, 0.3f}, {0.5f, 1.12f}})) {
          sun_position = constant_buffer({sun[0], sun[1], 0.f, 0.f});
          const std::vector<uint8_t> at_full = rays_of(game_shader.Get(), whole_depth, nullptr);
          const float ours = apart(rays_of(our_shader.Get(), corner_depth, behind_share.Get()), at_full);
          const float games = apart(rays_of(game_shader.Get(), corner_depth, behind_share.Get()), at_full);
          std::printf("  T4 the sun at %.2f, %.2f, 50 %%: %.4f %% of the pixels off 100 %%'s with our shader, %.2f %% with the game's\n", sun[0], sun[1],
                      100.f * ours, 100.f * games);
          CHECK("T4", ours <= 1e-3f && games > 0.05f);
          CHECK("T4", rays_of(our_shader.Get(), whole_depth, nullptr) == at_full);
        }
      } else {
        CHECK("T4", !"the sun's rays' shipped bytes and our shader are the second and third argument");
      }
      return finish();
    }
#endif
    layer::half_resolution_row = 0.f;

    if (!before_alone || masks_alone) {
      layer::cover_source = {.target = aa::LayerCover,
                             .blend = [](ID3D11DeviceContext* native_context, ID3D11BlendState* game, uint32_t) {
                               return aa::LayerCoverBlend(native_context, game, 0xACE33D5D);  // no pipeline state in this mock
                             }};
      static constexpr std::array<uint32_t, 1> PARTICLES = {0xACE33D5D};
      aa::masked_particle_shaders = PARTICLES;
      fsr_inputs = bridge_ns::FSR_INPUT_REACTIVE | bridge_ns::FSR_INPUT_COMPOSITION;
      constexpr std::array<float, 2> POINTS = {0.25f, 4.25f};  // black, white: exposure 0.25
      context->UpdateSubresource(points[1].texture.Get(), 0, nullptr, POINTS.data(), 8, 0);
      aa::Settings fsr = native;
      fsr.method = aa::Method::FSR;
      aa::Settings fsr_quality = fsr;
      fsr_quality.render_scale = 0.667f;
      const auto mask = [&](bridge_ns::FsrMask index) {
        const auto& texture = bridge.fsr_masks[index].texture;
        return texture ? Read(texture.Get(), 1) : std::vector<uint8_t>{};
      };
      const auto cover_plane = [&] {
        ComPtr<ID3D11Resource> texture;
        if (const auto& cover = runtime.objects.particle_cover; cover.srv) cover.srv->GetResource(texture.GetAddressOf());
        ComPtr<ID3D11Texture2D> plane;
        return (texture && SUCCEEDED(texture.As(&plane))) ? Read(plane.Get(), 1) : std::vector<uint8_t>{};
      };
      const auto masks_written = [&] { return !evaluations.empty() && evaluations.back().masks_written; };
      const auto inside_rect = [&](const std::array<float, 4>& rect, UINT x, UINT y, float grow = 0.f) {
        const float u = float(x) + 0.5f;
        const float v = float(y) + 0.5f;
        const float w = float(runtime.render_width);
        const float h = float(runtime.render_height);
        return u > (rect[0] * w) - grow && u < (rect[2] * w) + grow && v > (rect[1] * h) - grow && v < (rect[3] * h) + grow;
      };
      // Three cards one over another, a glow (added light) on the ground, and one on a ground above white.
      constexpr std::array<float, 4> OVERLAP = {0.45f, 0.62f, 0.55f, 0.72f};
      constexpr std::array<float, 4> GLOW = {0.02f, 0.75f, 0.12f, 0.95f};
      constexpr std::array<float, 4> WHITE = {0.05f, 0.02f, 0.18f, 0.12f};
      const std::array<Quad, 6> CARDS = {{{.rect = {0.44f, 0.6f, 0.55f, 0.72f}, .colour = {0.2f, 0.2f, 0.2f, 0.3f}, .depth = 0.3f, .seed = 21},
                                          {.rect = {0.45f, 0.61f, 0.56f, 0.72f}, .colour = {0.6f, 0.5f, 0.4f, 0.5f}, .depth = 0.3f, .seed = 22},
                                          {.rect = {0.45f, 0.62f, 0.57f, 0.73f}, .colour = {0.1f, 0.1f, 0.1f, 0.6f}, .depth = 0.3f, .seed = 23},
                                          {.rect = GLOW, .colour = {1.5f, 0.6f, 0.1f, -1.f}, .depth = 0.3f, .seed = 24},
                                          {.rect = WHITE, .colour = {0.02f, 0.02f, 0.02f, -1.f}, .depth = 0.3f, .seed = 25},
                                          {.rect = {0.85f, 0.75f, 0.95f, 0.95f}, .colour = {0.f, 0.f, 0.f, 0.5f}, .depth = 0.3f, .seed = 26}}};
      layer::half_resolution_row = 0.f;

      for (const auto& [name, settings, light] : {std::tuple{"day, 100 %", fsr, 1.f}, std::tuple{"day, 67 %", fsr_quality, 1.f},
                                                  std::tuple{"night, 100 %", fsr, 0.02f}}) {
        // The white square's sky: its light x 1.5 and more at every pixel is above white there in the day alone.
        settle(settings, wide_scene, {.points = true, .cards = CARDS});
        constexpr std::array<float, 4> MASK_MARK = {0.2f, 0.2f, 0.2f, 0.2f};  // 51 exactly
        for (const auto& texture : bridge.fsr_masks) {
          if (texture.uav) context->ClearUnorderedAccessViewFloat(texture.uav.Get(), MASK_MARK.data());
        }
        draw_battle(settings, wide_scene, {.seed = 7, .light = light, .points = true, .cards = CARDS});
        const std::vector<uint8_t> composition = mask(bridge_ns::FSR_MASK_COMPOSITION);
        const std::vector<uint8_t> reactive = mask(bridge_ns::FSR_MASK_REACTIVE);
        const std::vector<uint8_t> cover = cover_plane();
        const std::vector<uint8_t> with = Read(wide_scene.texture.Get(), 8);
        const std::vector<uint8_t> before = runtime.objects.color_before.texture ? Read(runtime.objects.color_before.texture.Get(), 8) : std::vector<uint8_t>{};
        CHECK("F1", masks_written() && evaluations.back().masks_asked && evaluations.back().width == runtime.render_width);
        CHECK("F1", composition.size() == size_t{W} * H && reactive.size() == composition.size() && cover.size() == composition.size() && before.size() == with.size());
        if (composition.size() != size_t{W} * H || reactive.size() != composition.size() || cover.size() != composition.size() || before.size() != with.size()) continue;
        const float exposure = 1.f / (POINTS[1] - POINTS[0]);
        size_t wrong = 0;
        size_t marked_elsewhere = 0;
        size_t outside = 0;
        size_t cover_wrong = 0;
        size_t glow_marked = 0;
        size_t glow_pixels = 0;
        size_t white_marked = 0;
        size_t white_pixels = 0;
        float worst = 0.f;
        for (UINT y = 0; y < H; ++y) {
          for (UINT x = 0; x < W; ++x) {
            const size_t at = (size_t{y} * W) + x;
            if (x >= runtime.render_width || y >= runtime.render_height) {
              outside += (composition[at] != composition.back() || reactive[at] != reactive.back() || composition[at] != 51) ? 1 : 0;
              continue;
            }
            std::array<HALF, 4> now = {};
            std::array<HALF, 4> then = {};
            std::memcpy(now.data(), with.data() + (at * 8), 8);
            std::memcpy(then.data(), before.data() + (at * 8), 8);
            float squares = 0.f;
            bool both_white = true;
            for (size_t channel = 0; channel < 3; ++channel) {
              const float a = std::clamp(XMConvertHalfToFloat(now[channel]) * exposure, 0.f, 1.f);
              const float b = std::clamp(XMConvertHalfToFloat(then[channel]) * exposure, 0.f, 1.f);
              both_white = both_white && a == 1.f && b == 1.f;
              squares += (a - b) * (a - b);
            }
            const float left = std::min(float(cover[at]) / 255.f, 1.f - (0.8f * std::min(std::sqrt(squares), 1.f)));
            const float error = std::max(std::abs((float(composition[at]) / 255.f) - (1.f - left)), std::abs((float(reactive[at]) / 255.f) - (0.5f * (1.f - left))));
            worst = std::max(worst, error);
            wrong += (error > 1.f / 255.f) ? 1 : 0;
            const auto within = [&](const auto& rect) { return inside_rect(rect, x, y); };
            const bool see_through = std::ranges::any_of(SEE_THROUGH, within) || std::ranges::any_of(CARDS, [&](const Quad& card) { return within(card.rect); });
            marked_elsewhere += (!see_through && (composition[at] != 0 || reactive[at] != 0)) ? 1 : 0;
            if (within(GLOW)) {
              ++glow_pixels;
              glow_marked += (composition[at] != 0 && cover[at] == 255) ? 1 : 0;
            }
            if (within(WHITE) && both_white) {
              ++white_pixels;
              white_marked += (composition[at] != 0) ? 1 : 0;
            }
            if (within(OVERLAP)) {
              cover_wrong += (std::abs((float(cover[at]) / 255.f) - (0.7f * 0.5f * 0.4f * (within(SEE_THROUGH[2]) ? 0.3f : 1.f))) > 2.f / 255.f) ? 1 : 0;
            }
          }
        }
        std::printf("  F1 %s: %zu pixels off the port (worst %.5f), %zu marked beside the see-through things, %zu changed outside, glow %zu of %zu marked, "
                    "above white %zu of %zu marked; F2: %zu cover pixels off\n",
                    name, wrong, worst, marked_elsewhere, outside, glow_marked, glow_pixels, white_marked, white_pixels, cover_wrong);
        CHECK("F1", wrong == 0);
        CHECK("F1", marked_elsewhere == 0);
        CHECK("F1", outside == 0);
        CHECK("F1", glow_pixels != 0 && glow_marked * 2 > glow_pixels);
        CHECK("F1", white_marked == 0 && (light < 1.f || white_pixels > 1000));
        CHECK("F2", cover_wrong == 0);
      }
      CHECK("F2", std::ranges::any_of(log_lines, [](const std::string& line) { return line.find("drew its cover (shader ACE33D5D)") != std::string::npos; }));

      // F3, F4: the cover out of the particles' layer; the game's picture.
      {
        std::vector<uint8_t> full;
        for (const auto& [resolution, edges, sees] : {std::tuple{0.f, 0.f, true}, std::tuple{1.f, 0.f, true}, std::tuple{1.f, 1.f, true}, std::tuple{1.f, 1.f, false},
                                                      std::tuple{2.f, 0.f, true}, std::tuple{2.f, 1.f, true}, std::tuple{2.f, 1.f, false}}) {
          layer::half_resolution_row = resolution;
          layer::edges_row = edges;
          fsr_inputs = 0;
          settle(fsr_quality, scene, {.points = true, .cards = CARDS});
          look(sees);
          settle(fsr_quality, scene, {.points = true, .cards = CARDS});  // the layer's smoothing: both pictures' frames from this camera
          draw_battle(fsr_quality, scene, {.seed = 5, .points = true, .cards = CARDS});
          CHECK("F4", !masks_written());
          const std::vector<uint8_t> plain = Read(scene.texture.Get(), 4);
          fsr_inputs = bridge_ns::FSR_INPUT_REACTIVE | bridge_ns::FSR_INPUT_COMPOSITION;
          settle(fsr_quality, scene, {.points = true, .cards = CARDS});
          draw_battle(fsr_quality, scene, {.seed = 5, .points = true, .cards = CARDS});
          CHECK("F4", masks_written() && Read(scene.texture.Get(), 4) == plain);
          const std::vector<uint8_t> cover = cover_plane();
          if (resolution == 0.f) {
            full = cover;
            continue;
          }
          CHECK("F3", cover.size() == size_t{W} * H && full.size() == cover.size());
          if (cover.size() != size_t{W} * H || full.size() != cover.size()) continue;
          const float rim = (sees ? 4.f * resolution : 0.f);  // two texels of the layer
          size_t wrong = 0;
          size_t covered = 0;
          for (UINT y = 0; y < runtime.render_height; ++y) {
            for (UINT x = 0; x < runtime.render_width; ++x) {
              const size_t at = (size_t{y} * W) + x;
              const auto at_rim = [&](const std::array<float, 4>& rect) { return rim != 0.f && inside_rect(rect, x, y, rim) && !inside_rect(rect, x, y, -rim); };
              if (at_rim(SEE_THROUGH[2]) || std::ranges::any_of(CARDS, [&](const Quad& card) { return at_rim(card.rect); })) continue;
              covered += (cover[at] != 255) ? 1 : 0;
              wrong += (std::abs(int{cover[at]} - int{full[at]}) > 2) ? 1 : 0;
            }
          }
          std::printf("  F3: Particle Resolution %.0f, edges %.0f%s: %zu of %zu covered pixels off Full's cover\n", resolution, edges, (sees ? "" : ", every pixel an edge"), wrong, covered);
          CHECK("F3", wrong == 0 && covered > 1000);
        }
        look(false);
        layer::half_resolution_row = 0.f;
        layer::edges_row = 1.f;
      }

      // F5: where there are none.
      {
        aa::Settings dlss = performance;
        dlss.ray_reconstruction = false;
        aa::Settings xess = fsr;
        xess.method = aa::Method::XESS;
        aa::Settings taa = fsr;
        taa.method = aa::Method::TAA;
        for (const auto& [name, settings, inputs] : {std::tuple{"DLSS", dlss, 48u}, std::tuple{"Ray Reconstruction", performance, 48u}, std::tuple{"XeSS", xess, 48u},
                                                     std::tuple{"TAA", taa, 48u}, std::tuple{"FSR without masks", fsr, 7u}}) {
          fsr_inputs = inputs;
          settle(settings, scene, {.points = true, .cards = CARDS});
          hooks_quiet = true;
          draw_battle(settings, scene, {.points = true, .cards = CARDS});
          const bool copies = settings.ray_reconstruction;
          std::printf("  F5 %s: written %d, no hook %d\n", name, masks_written(), hooks_quiet);
          CHECK("F5", !masks_written() && !runtime.objects.particle_cover.rtv && !runtime.objects.mask_exposure.uav && hooks_quiet == !copies);
          CHECK("F5", static_cast<bool>(bridge.fsr_masks[0].texture) == (settings.method == aa::Method::FSR) || settings.method == aa::Method::TAA);
        }
      }

      // F6: the start, and DLSS Input at After.
      {
        fsr_inputs = 0;
        settle(fsr, scene, {.points = true, .cards = CARDS});
        const ComPtr<ID3D11Texture2D> set = bridge.color.texture;
        fsr_inputs = bridge_ns::FSR_INPUT_REACTIVE;
        bool started = false;
        for (uint32_t index = 0; index < 4; ++index) {
          draw_battle(fsr, scene, {.points = true, .cards = CARDS});
          CHECK("F6", !evaluations.back().reset && bridge.color.texture == set);
          started = started || masks_written();
        }
        CHECK("F6", started);
        aa::Settings after = fsr;
        after.before_tone_map = false;
        settle(after, scene, {.points = true, .cards = CARDS});
        draw_battle(after, scene, {.points = true, .cards = CARDS});
        const std::vector<uint8_t> composition = mask(bridge_ns::FSR_MASK_COMPOSITION);
        const std::vector<uint8_t> reactive = mask(bridge_ns::FSR_MASK_REACTIVE);
        const std::vector<uint8_t> cover = cover_plane();
        CHECK("F6", masks_written() && !composition.empty() && cover.size() == composition.size());
        size_t wrong = 0;
        for (size_t at = 0; at < std::min(cover.size(), composition.size()); ++at) {
          wrong += (std::abs(int{composition[at]} - (255 - int{cover[at]})) > 1 || std::abs((2 * int{reactive[at]}) - (255 - int{cover[at]})) > 2) ? 1 : 0;
        }
        CHECK("F6", wrong == 0 && !runtime.objects.color_before.texture);
        std::printf("  F6: started %d; After: %zu pixels off the cover alone\n", started, wrong);
      }
      if (count == 3 && std::string_view(arguments[2]) == "cost") {
        // A report, no bar: a whole battle's frame on the card with and without the masks (the upscaler is a stand-in), 100 %.
        const auto median_ms = [&](uint32_t inputs) {
          fsr_inputs = inputs;
          settle(fsr, scene, {.points = true, .cards = CARDS});
          std::array<ComPtr<ID3D11Query>, 3> queries;
          for (size_t index = 0; index < 3; ++index) {
            const D3D11_QUERY_DESC query = {.Query = (index == 0 ? D3D11_QUERY_TIMESTAMP_DISJOINT : D3D11_QUERY_TIMESTAMP)};
            device->CreateQuery(&query, queries[index].GetAddressOf());
          }
          std::vector<double> frames;
          for (uint32_t index = 0; index < 101; ++index) {
            context->Begin(queries[0].Get());
            context->End(queries[1].Get());
            draw_battle(fsr, scene, {.seed = index, .points = true, .cards = CARDS});
            context->End(queries[2].Get());
            context->End(queries[0].Get());
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint = {};
            std::array<UINT64, 2> times = {};
            while (context->GetData(queries[0].Get(), &disjoint, sizeof(disjoint), 0) == S_FALSE) std::this_thread::yield();
            for (size_t end = 0; end < 2; ++end) {
              while (context->GetData(queries[end + 1].Get(), &times[end], sizeof(UINT64), 0) == S_FALSE) std::this_thread::yield();
            }
            if (!disjoint.Disjoint) frames.push_back(double(times[1] - times[0]) * 1000. / double(disjoint.Frequency));
          }
          if (frames.empty()) return -1.;
          std::ranges::nth_element(frames, frames.begin() + (frames.size() / 2));
          return frames[frames.size() / 2];
        };
        for (int round = 0; round < 5; ++round) {
          const double without = median_ms(0);
          const double with = median_ms(bridge_ns::FSR_INPUT_REACTIVE | bridge_ns::FSR_INPUT_COMPOSITION);
          std::printf("  REPORT cost at 3840 x 2160: %.4f ms without the masks, %.4f with: %.4f\n", without, with, with - without);
        }
      }
      layer::cover_source = {};
      fsr_inputs = 0;
      layer::half_resolution_row = 0.f;
    }
    if (!masks_alone) {
    constexpr std::array<float, 4> PLANE_MARK = {5.f, 5.f, 5.f, 5.f};  // both formats hold it
    // W2, W3, W7 at the three scales, W4, both of the scene's formats; F as Default.
    for (const auto& [name, settings, lit] : {std::tuple{"100 %", with_before, &scene}, std::tuple{"67 %", two_thirds, &scene},
                                              std::tuple{"50 %", performance, &scene}, std::tuple{"50 %, RGBA16F, preset F", performance, &wide_scene}}) {
      aa::Settings used = settings;
      used.ray_reconstruction_preset = (lit == &wide_scene) ? 6u : 0u;
      settle(used, *lit);
      const bool scaled = runtime.render_width != W;
      const auto& plane = bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE];
      // The shared picture itself is drawn into: no copy of the add-on's own.
      CHECK("W7", scaled == (used.render_scale != 1.f) && runtime.objects.color_before.texture == plane.texture);
      CHECK("W2", plane.uav && format_of(plane.texture.Get()) == format_of(lit->texture.Get())
                      && format_of(bridge.color.texture.Get()) == format_of(lit->texture.Get()));
      if (plane.uav) context->ClearUnorderedAccessViewFloat(plane.uav.Get(), PLANE_MARK.data());
      draw_battle(used, *lit, {.seed = 7});
      const std::vector<uint8_t> colour = colour_plane();
      const std::vector<uint8_t> before = before_plane();
      const size_t rest = differing(colour, before, SEE_THROUGH);
      const size_t inside = differing(colour, before);
      CHECK("W2", asked() && written() && rest == 0 && differing(colour, half_plane(lit->texture.Get())) == 0);
      if (scaled && plane.texture) CHECK("W7", outside_is(plane.texture.Get(), PLANE_MARK[0]));
      draw_battle(used, *lit, {.see_through = false, .seed = 7});
      const std::vector<uint8_t> without = colour_plane();
      const size_t under = differing(before, without);
      CHECK("W3", under == 0 && inside != 0 && inside != SIZE_MAX);
      const size_t empty_1 = differing(without, before_plane());
      CHECK("W4", written() && empty_1 == 0);
      draw_battle(used, *lit, {.sky = false, .see_through = false, .seed = 8});
      const std::vector<uint8_t> next = colour_plane();
      const size_t empty_2 = differing(next, before_plane());
      CHECK("W4", written() && empty_2 == 0 && differing(next, without) > size_t{runtime.render_width} * runtime.render_height / 2);
      std::printf("  W2-W4, W7 %s, %u x %u: beside the see-through layers %zu pixels differ, under them %zu of %zu, nothing see-through %zu and %zu\n",
                  name, runtime.render_width, runtime.render_height, rest, under, inside, empty_1, empty_2);
    }

    // W9: draws into other targets.
    {
      settle(performance, scene, {.other_targets = true});
      draw_battle(performance, scene, {.other_targets = true, .seed = 3});
      const std::vector<uint8_t> before = before_plane();
      // The corner's cloud is in the colour and not in the copy: it was no draw of the whole view.
      const std::array<std::array<float, 4>, 4> left_out = {SEE_THROUGH[0], SEE_THROUGH[1], SEE_THROUGH[2],
                                                            {0.f, 0.f, 512.f / float(runtime.render_width), 512.f / float(runtime.render_height)}};
      const size_t rest = differing(colour_plane(), before, left_out);
      draw_battle(performance, scene, {.seed = 3});
      const size_t same = differing(before, before_plane());
      CHECK("W9", rest == 0 && same == 0);
      std::printf("  W9: %zu pixels differ beside the see-through layers, %zu from the frame without the other targets\n", rest, same);
    }

    // W5: no fog over this scene.
    for (const Fog fog : {Fog::NONE, Fog::OTHER, Fog::MULTISAMPLED}) {
      settle(performance, scene);
      CHECK("W5", written());
      const size_t logged = log_lines.size();
      for (uint32_t index = 0; index < 3; ++index) {
        draw_battle(performance, scene, {.fog = fog, .seed = index});
        CHECK("W5", asked() && !written());
      }
      CHECK("W5", logged_since(logged, "no picture before particles") == 1);
      draw_battle(performance, scene, {});
      CHECK("W5", written());
    }

    // W6: the particles in a layer of their own.
    {
      std::vector<uint8_t> full;
      std::vector<uint8_t> full_colour;
      // The card's mean light (green), without the layer's two texels at its rim.
      const auto card_mean = [&](const std::vector<uint8_t>& colour, float rim) {
        const auto& card = SEE_THROUGH[2];
        const auto pixel = [rim](float share, UINT size, float inwards) { return static_cast<UINT>((share * float(size)) + (inwards * rim)); };
        double sum = 0.;
        size_t count = 0;
        for (UINT y = pixel(card[1], runtime.render_height, 1.f); y < pixel(card[3], runtime.render_height, -1.f); ++y) {
          for (UINT x = pixel(card[0], runtime.render_width, 1.f); x < pixel(card[2], runtime.render_width, -1.f); ++x) {
            HALF green = 0;
            std::memcpy(&green, colour.data() + (((size_t{y} * W) + x) * 8) + 2, 2);
            sum += double{XMConvertHalfToFloat(green)};
            ++count;
          }
        }
        return sum / double(std::max<size_t>(count, 1));
      };
      for (const auto& [resolution, edges, sees] : {std::tuple{0.f, 0.f, true}, std::tuple{1.f, 0.f, true}, std::tuple{1.f, 1.f, true}, std::tuple{1.f, 1.f, false},
                                                    std::tuple{2.f, 0.f, true}, std::tuple{2.f, 1.f, true}, std::tuple{2.f, 1.f, false}}) {
        layer::half_resolution_row = resolution;
        layer::edges_row = edges;
        settle(performance, scene);
        look(sees);
        settle(performance, scene);  // every frame of the picture from this camera
        draw_battle(performance, scene, {.seed = 5});
        CHECK("W6", (layer::internal::runtime.closed_frame == layer::internal::runtime.frame) == (resolution != 0.f) && written());
        const std::vector<uint8_t> before = before_plane();
        const std::vector<uint8_t> colour = colour_plane();
        if (resolution == 0.f) {
          full = before;
          full_colour = colour;
          continue;
        }
        const size_t same = differing(before, full);
        const size_t particles = differing(colour, full_colour);
        const float rim = 4.f * resolution;  // two texels of the layer
        const double light = card_mean(colour, rim) / card_mean(full_colour, rim);
        CHECK("W6", same == 0 && (particles != 0) == sees && std::abs(light - 1.) < 0.02);
        std::printf("  W6: Particle Resolution %.0f, edges %.0f%s: %zu pixels of the picture before differ from Full's, %zu of the colour; the card's light x %.4f\n",
                    resolution, edges, (sees ? "" : ", every pixel an edge"), same, particles, light);
      }
      look(false);
      layer::half_resolution_row = 0.f;
    }

    // W1, W8, W10: where it is not asked for: nothing of it is made or sent, and the other inputs are what they are with it.
    {
      const auto inputs = [&] {
        return std::array{colour_plane(), Read(bridge.depth.texture.Get(), 4), Read(bridge.motion.texture.Get(), 4), Read(scene.texture.Get(), 4)};
      };
      settle(performance, scene);
      draw_battle(performance, scene, {.seed = 9});
      const auto with = inputs();
      aa::Settings row_off = performance;
      row_off.color_before_transparency = false;
      aa::Settings reconstruction_off = performance;
      reconstruction_off.ray_reconstruction = false;
      aa::Settings preset_d = performance;
      preset_d.ray_reconstruction_preset = 4;
      aa::Settings after_linear = performance;
      after_linear.before_tone_map = false;
      after_linear.tone_mapped_root = false;
      aa::Settings after_root = after_linear;
      after_root.tone_mapped_root = true;
      for (const auto& [bar, name, settings] : {std::tuple{"W1", "row off", row_off}, std::tuple{"W1", "Ray Reconstruction off", reconstruction_off},
                                                std::tuple{"W10", "preset D", preset_d}, std::tuple{"W10", "After, Linear", after_linear},
                                                std::tuple{"W10", "After, Square Root", after_root}}) {
        settle(settings, scene);
        hooks_quiet = true;
        draw_battle(settings, scene, {.seed = 9});
        CHECK(bar, !evaluations.empty() && !asked() && !written() && hooks_quiet);
        CHECK(bar, !bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE].texture && !runtime.objects.color_before.texture);
        const auto now = inputs();
        CHECK("W8", now[3] == with[3]);  // the game's own picture
        // The drawn corner bit for bit; right of and below it the RGBA16F colour has never been written, its alpha with it.
        if (settings.before_tone_map) CHECK(bar, differing(now[0], with[0]) == 0 && std::equal(now.begin() + 1, now.end(), with.begin() + 1));
        if (written()) CHECK("W2", differing(now[0], before_plane(), SEE_THROUGH) == 0);  // sent anyway: a copy of the light is not this input's
        std::printf("  %s %s: asked %d, written %d, no hook %d\n", bar, name, asked(), written(), hooks_quiet);
      }
    }

    // W12: Ray Reconstruction refused by the helper: no copy for nothing, and the set stays the one it is.
    {
      settle(performance, scene);
      CHECK("W12", written());
      const ComPtr<ID3D11Texture2D> set = bridge.color.texture;
      refuses = true;
      draw_battle(performance, scene, {});
      for (uint32_t index = 0; index < 4; ++index) {
        const size_t evaluated = evaluations.size();
        hooks_quiet = true;
        draw_battle(performance, scene, {.seed = index});
        CHECK("W12", evaluations.size() == evaluated + 1 && asked() && !written() && hooks_quiet && !runtime.objects.color_before.texture
                         && bridge.color.texture == set);
      }
      refuses = false;
      for (uint32_t index = 0; index < 2; ++index) draw_battle(performance, scene, {});
      CHECK("W12", written() && bridge.color.texture == set);
    }

    // W13: another display size, back, and another device.
    {
      const Target small_scene = MakeTarget(SMALL_W, SMALL_H, DXGI_FORMAT_R11G11B10_FLOAT);
      const auto exact = [&](const Target& lit) {
        settle(performance, lit);
        draw_battle(performance, lit, {.seed = 2});
        const size_t rest = differing(colour_plane(), before_plane(), SEE_THROUGH);
        std::printf("  W13: %u x %u for %u x %u: %zu pixels differ\n", runtime.render_width, runtime.render_height, display->size[0], display->size[1], rest);
        return written() && rest == 0;
      };
      ComPtr<ID3D11DepthStencilView> kept = dsv;
      display = &half_display;
      mock_device.back_buffer.texture.width = SMALL_W;
      mock_device.back_buffer.texture.height = SMALL_H;
      dsv = half_display.depth;
      CHECK("W13", exact(small_scene) && runtime.render_width == 1280);
      display = &full_display;
      mock_device.back_buffer.texture.width = W;
      mock_device.back_buffer.texture.height = H;
      dsv = kept;
      CHECK("W13", exact(scene) && runtime.render_width == 1920);
      ComPtr<ID3D11Device> second;
      D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, second.GetAddressOf(), nullptr, nullptr);
      CHECK("W13", second && aa::internal::PrepareDevice(second.Get()) && !runtime.objects.color_before.texture);
      CHECK("W13", exact(scene));
    }

    const uint64_t first_frame = runtime.frame;
    // W14: points so close that the limit cuts the battle's light.
    for (const Target* lit : {&scene, &wide_scene}) {
      constexpr std::array<float, 2> POINTS = {0.f, 0.005f};
      constexpr float LIMIT = 4096.f * (POINTS[0] + (0.18f * (POINTS[1] - POINTS[0])));  // 3.686
      const float step = (lit == &scene ? 0.0625f : HalfStep(LIMIT));  // R11G11B10F's coarsest there: blue's
      context->UpdateSubresource(points[1].texture.Get(), 0, nullptr, POINTS.data(), 8, 0);
      settle(performance, *lit, {.points = true});
      const auto& plane = bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE];
      CHECK("W14", plane.uav);
      if (plane.uav) context->ClearUnorderedAccessViewFloat(plane.uav.Get(), PLANE_MARK.data());
      draw_battle(performance, *lit, {.seed = 7, .points = true});
      if (plane.texture) CHECK("W7", outside_is(plane.texture.Get(), PLANE_MARK[0]));
      const Picture colour = {colour_plane()};
      const size_t rest = differing(colour.texels, before_plane(), SEE_THROUGH);
      size_t over = 0;
      size_t at_limit = 0;
      for (UINT y = 0; y < runtime.render_height; ++y) {
        for (UINT x = 0; x < runtime.render_width; ++x) {
          const float brightest = std::max({colour.At(x, y, 0), colour.At(x, y, 1), colour.At(x, y, 2)});
          over += (brightest > LIMIT * 1.001f) ? 1 : 0;
          at_limit += (std::abs(brightest - LIMIT) <= step) ? 1 : 0;
        }
      }
      std::printf("  W14 %s: %zu pixels cut to %.3f, %zu over it; beside the see-through layers %zu pixels differ\n",
                  (lit == &scene ? "R11G11B10F" : "RGBA16F"), at_limit, LIMIT, over, rest);
      CHECK("W14", written() && rest == 0 && over == 0 && at_limit > 1000);
    }

    // W15: how long the scene's format is waited for. A new set shows as another texture, held here so that no address comes twice.
    {
      aa::Settings waits = with_before;  // the path-traced torches' own twin may still come
      waits.torch_di = true;
      uint32_t frames = 0;
      std::vector<ComPtr<ID3D11Texture2D>> sets;
      const auto drawn = [&](const Target& lit) {
        draw_battle(waits, lit, {});
        ++frames;
        if (bridge.color.texture && (sets.empty() || sets.back() != bridge.color.texture)) sets.push_back(bridge.color.texture);
      };
      const auto narrow = [&](size_t set) { return format_of(sets[set].Get()) == DXGI_FORMAT_R11G11B10_FLOAT; };
      cold();
      runtime.narrow_scene_frames = 0;
      drawn(scene);
      for (uint32_t index = 0; index < 100; ++index) drawn(wide_scene);
      CHECK("W15", sets.size() == 1 && !narrow(0) && written());
      for (uint32_t index = 0; index < 119; ++index) drawn(scene);
      CHECK("W15", sets.size() == 1 && asked() && !written());
      size_t evaluated = evaluations.size();
      drawn(scene);
      CHECK("W15", sets.size() == 2 && narrow(sets.size() - 1) && evaluations.size() == evaluated);
      drawn(scene);
      CHECK("W15", sets.size() == 2 && evaluations.size() == evaluated + 1 && written());
      evaluated = evaluations.size();
      drawn(wide_scene);
      CHECK("W15", sets.size() == 3 && !narrow(sets.size() - 1) && evaluations.size() == evaluated);
      drawn(wide_scene);
      CHECK("W15", sets.size() == 3 && evaluations.size() == evaluated + 1 && written());
      std::printf("  W15: %zu sets in %u frames\n", sets.size(), frames);
      // Light Bounce's twin comes at the next present: waited for. Refused, or none asked for: the scene's own format at once, for good.
      waits.torch_di = false;
      auto& twin_coming = twattila::light_bounce::internal::twin_coming;
      sets.clear();
      cold();
      runtime.narrow_scene_frames = 0;
      twin_coming = true;
      for (uint32_t index = 0; index < 6; ++index) drawn(scene);
      CHECK("W15", sets.size() == 1 && !narrow(0) && asked() && !written());
      twin_coming = false;
      drawn(scene);
      CHECK("W15", sets.size() == 2 && narrow(sets.size() - 1));
      sets.clear();
      cold();
      runtime.narrow_scene_frames = 0;
      frames = 0;
      while (frames < 200) {
        const bool had_set = bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE].texture != nullptr;
        const size_t before = evaluations.size();
        drawn(scene);
        if (evaluations.size() != before) CHECK("W15", written() == had_set);
      }
      CHECK("W15", sets.size() == 1 && narrow(0) && written());
      std::printf("  W15: no twin to come: %zu set in %u frames\n", sets.size(), frames);
    }

    // W16: a set that the fog did not draw into.
    {
      cold();
      uint32_t without_set = 0;
      for (uint32_t index = 0; index < 6; ++index) {
        const bool had_set = bridge.rr_extra_textures[bridge_ns::RR_EXTRA_COLOR_BEFORE].texture != nullptr;
        const size_t evaluated = evaluations.size();
        draw_battle(with_before, wide_scene, {.seed = index});
        without_set += (had_set ? 0 : 1);
        if (evaluations.size() != evaluated) CHECK("W16", written() == had_set);
      }
      CHECK("W16", without_set != 0 && written());
      aa::Settings precise = with_before;
      precise.motion_format = DXGI_FORMAT_R32G32_FLOAT;
      const ComPtr<ID3D11Texture2D> set = bridge.color.texture;
      const size_t evaluated = evaluations.size();
      draw_battle(with_before, wide_scene, {.switched = &precise, .seed = 1});
      CHECK("W16", bridge.color.texture != set && evaluations.size() == evaluated);
      draw_battle(precise, wide_scene, {.fog = Fog::NONE, .seed = 1});
      CHECK("W16", evaluations.size() == evaluated + 1 && asked() && !written() && !runtime.objects.color_before.texture);  // the old set's picture let go at the present
      draw_battle(precise, wide_scene, {.seed = 2});
      CHECK("W16", written() && differing(colour_plane(), before_plane(), SEE_THROUGH) == 0);
    }

    // W17: what is not a number, and what is below 0.
    {
      settle(performance, wide_scene);
      draw_battle(performance, wide_scene, {.sky = false, .see_through = false, .broken = true, .seed = 4});
      const size_t bare = differing(colour_plane(), before_plane());
      CHECK("W17", written() && bare == 0);
      draw_battle(performance, wide_scene, {.see_through = false, .broken = true, .seed = 4});
      const Picture colour = {colour_plane()};
      const Picture before = {before_plane()};
      CHECK("W17", written());
      // That frame's cloud over 0.
      const Target black = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
      context->ClearRenderTargetView(black.rtv.Get(), std::array<float, 4>{}.data());
      const D3D11_VIEWPORT drawn_size = {.Width = float(runtime.render_width), .Height = float(runtime.render_height), .MaxDepth = 1.f};
      context->RSSetViewports(1, &drawn_size);
      draw(Hook::NONE, {.rect = {0.f, 0.f, 1.f, 0.7f}, .colour = {4.f, 4.f, 4.f, 0.4f}, .depth = 1.f, .seed = (4 * 16) + 4}, black.rtv.Get(), nullptr, over.Get(), no_depth.Get());
      const Picture alone = {Read(black.texture.Get(), 8)};
      for (UINT index = 0; index < 2; ++index) {
        for (UINT channel = 0; channel < 3; ++channel) {
          const float shown = colour.At(BROKEN[0] + index, BROKEN[1], channel);
          const float kept = before.At(BROKEN[0] + index, BROKEN[1], channel);
          const float cloud = alone.At(BROKEN[0] + index, BROKEN[1], channel);
          CHECK("W17", std::isfinite(shown) && std::isfinite(kept) && cloud > 0.f && std::abs(kept - cloud) <= HalfStep(cloud));
          std::printf("  W17 %s, channel %u: the colour %.4f, the picture before %.4f, the cloud over 0 %.4f\n",
                      (index == 0 ? "not a number" : "negative"), channel, shown, kept, cloud);
        }
      }
    }
    // Whole turns of every jitter (8, 18 and 32 phases), so the bars below keep theirs (B18).
    while ((runtime.frame - first_frame) % 288 != 0) present(native);

    }  // !masks_alone

    // W11: the engine's 3D UI layer after the first reader: from the next frame on none is sent (last: this device keeps it).
    {
      settle(performance, scene);
      CHECK("W11", written());
      const size_t logged = log_lines.size();
      draw_battle(performance, scene, {.late = true});
      CHECK("W11", written());
      for (uint32_t index = 0; index < 3; ++index) {
        hooks_quiet = true;
        const size_t evaluated = evaluations.size();
        draw_battle(performance, scene, {.late = true, .seed = index});
        // The first of them: without `render_size_inputs` the set without the copy is made in the frame, behind its guides, so that frame
        // is shown without an evaluation (EvaluateScene; S7 and its planted faults hold that rule).
        const bool shown_as_drawn = index == 0;
        std::printf("  W11, frame %u behind the late draw: %zu evaluations, asked %d, written %d, no hook %d, the copy %s\n", index, evaluations.size() - evaluated, asked(),
                    written(), hooks_quiet, runtime.objects.color_before.texture ? "kept" : "gone");
        CHECK("W11", hooks_quiet && !runtime.objects.color_before.texture
                         && (shown_as_drawn ? evaluations.size() == evaluated : (evaluations.size() == evaluated + 1 && !asked() && !written())));
      }
      CHECK("W11", logged_since(logged, "would lack that draw") == 1);
    }

    // As the bars below find it.
    context->ClearState();
    runtime.objects = {};
    layer::internal::runtime.objects = {};
    game_viewport(FULL);
    Clear(scene, SCENE);
    Clear(other, SCENE);
    cold();
    if (before_alone) return finish();
  }

  // B15.
  for (int index = 0; index < 6; ++index) frame(half, scene);
  CHECK("B15", evaluations.size() >= 3 && features() == 1 && size_requests == 1);
  CHECK("B15", !evaluations.empty() && evaluations[0].width == 1920 && evaluations[0].height == 1080);
  std::printf("  B15: %zu evaluations in 6 frames from a cold start, %zu feature(s), %u size request(s)\n", evaluations.size(), features(), size_requests);

  // B15c.
  aa::Settings reconstructed = half;
  reconstructed.ray_reconstruction = true;
  {
    cold();
    for (int index = 0; index < 6; ++index) frame(half, scene);
    CHECK("B15c", size_requests == 1 && shared.render_sizes_known == (1u << bridge_ns::RENDER_SIZES_DLSS));
    for (int index = 0; index < 6; ++index) frame(reconstructed, scene);
    CHECK("B15c", size_requests == 2 && shared.render_sizes_known == 3u);
    for (int index = 0; index < 6; ++index) frame(half, scene);
    CHECK("B15c", size_requests == 2 && runtime.upscaled_frame == runtime.frame);
    CHECK("B15c", std::ranges::all_of(evaluations, [](const Evaluation& evaluation) { return evaluation.width == 1920 && evaluation.height == 1080; }));
  }

  // B15d: a Balanced of 2226 x 1252, which the picked share does not give.
  {
    aa::Settings balanced = reconstructed;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    cold();
    sizes_given = false;
    for (int index = 0; index < 130; ++index) frame(balanced, scene);
    CHECK("B15d", size_requests == 120);
    sizes_given = true;
    for (int index = 0; index < 6; ++index) {
      bridge_ns::bridge.rr_refused = true;  // the helper's word; an evaluation without the G-buffer's guides (here) takes it back
      frame(balanced, scene);
    }
    CHECK("B15d", size_requests == 121 && evaluations.back().width == 2226 && evaluations.back().height == 1252);
    cold();
    for (int index = 0; index < 6; ++index) frame(half, scene);
  }

  // B1, B1d.
  {
    const size_t before = evaluations.size();
    present(half);
    sun_draw();
    game_viewport(FULL);
    CHECK("B1", Covers(BoundViewport(), 1920, 1080));
    const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B1", luma.evaluations == before + 1 && is_result(luma) && luma.after == scene.srv && luma.share == 1.f);
    CHECK("B1", Covers(luma.viewport, W, H));
    const std::vector<uint64_t> untouched = State();
    points_draw(0, {0.f, 1.f});
    context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
    CHECK("B1", State() == untouched);
    const Draw picture = read(T10, other.srv.Get(), output.rtv.Get());
    CHECK("B1d", is_game(picture, other));
    const Draw bust = read(T00, scene.srv.Get(), portrait.rtv.Get());
    CHECK("B1d", is_game(bust, scene) && bust.share == 0.5f);
    const Draw tone = read(T00, scene.srv.Get(), output.rtv.Get());
    CHECK("B1", tone.evaluations == before + 1 && is_result(tone) && tone.after == scene.srv && tone.share == 1.f);
    aa::OnTonemapDrawn(&commands);
    const Picture result = {Read(runtime.objects.result.Get(), 8)};
    CHECK("B1", result.At(0, 0, 0) == RESULT && result.At(W - 1, H - 1, 2) == RESULT);
  }

  // B3.
  for (const aa::SceneReader& reader : {T10, T09, T00}) {
    present(half);
    sun_draw();
    const size_t before = evaluations.size();
    context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
    const Draw tone = read(reader, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    CHECK("B3", evaluations.size() == before + 1 && is_result(tone) && tone.after == scene.srv);
  }
  {
    // Without a reader in the table its draw is none of the addon's: only the tone mapper's own hook runs.
    present(half);
    sun_draw();
    const size_t before = evaluations.size();
    context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
    aa::OnTonemapDrawn(&commands);
    CHECK("B3", evaluations.size() == before);
  }

  // B5.
  for (const aa::Settings& settings : {half, native}) {
    for (int index = 0; index < 3; ++index) frame(settings, scene);
    present(settings);
    sun_draw();
    game_viewport(FULL);
    const D3D11_RECT scissor = {.right = LONG(W), .bottom = LONG(H)};
    context->RSSetScissorRects(1, &scissor);
    // The game's compute state: anything of its own.
    context->CSSetShader(runtime.objects.exposure.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, half_share.GetAddressOf());
    context->CSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
    for (UINT slot : {0u, 1u, 7u}) context->CSSetShaderResources(slot, 1, points[1].srv.GetAddressOf());
    context->PSSetShaderResources(LUMA.scene_slot, 1, scene.srv.GetAddressOf());
    context->OMSetRenderTargets(1, downsample.rtv.GetAddressOf(), nullptr);
    const std::vector<uint64_t> before = State();
    const Draw luma = read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B5", State() == before && is_result(luma));
    CHECK("B5", Covers(luma.viewport, W, H) && Covers(BoundViewport(), W, H));
    read(T00, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    context->CSSetShader(nullptr, nullptr, 0);
  }

  // B4. The scene is 1 + sin / 2 of the place, drawn where the jitter moves it (x right, y down: the camera's y up turned).
  {
    const auto wave = [](float x, float y) { return 1.f + (0.25f * std::sin(x * 0.5f)) + (0.25f * std::sin(y * 0.4f)); };
    std::vector<HALF> texels(size_t{W} * H * 4);
    const auto draw_scene = [&](float jitter_x, float jitter_y) {
      for (UINT y = 0; y < 1080; ++y) {
        for (UINT x = 0; x < 1920; ++x) {
          const HALF value = XMConvertFloatToHalf(wave(float(x) + 0.5f - jitter_x, float(y) + 0.5f - jitter_y));
          std::fill_n(&texels[(size_t{y} * W + x) * 4], 4, value);
        }
      }
      context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
    };
    const auto texel = [&](UINT x, UINT y) { return XMConvertHalfToFloat(texels[(size_t{y} * W + x) * 4]); };
    std::array<Picture, 2> pictures;
    std::array<std::array<float, 2>, 2> jitters = {};
    for (size_t index = 0; index < 2; ++index) {
      answer = Result::VALUE;
      for (int steady = 0; steady < 3; ++steady) frame(half, wide_scene);
      answer = Result::NONE;
      present(half);
      jitters[index] = {runtime.jitter[0], -runtime.jitter[1]};
      draw_scene(jitters[index][0], jitters[index][1]);
      sun_draw();
      game_viewport(FULL);
      const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      CHECK("B4", is_result(luma) && Covers(luma.viewport, W, H) && luma.share == 1.f);
      pictures[index] = {Read(runtime.objects.result.Get(), 8)};
      const Draw tone = read(T00, wide_scene.srv.Get(), output.rtv.Get());
      CHECK("B4", is_result(tone));
      aa::OnTonemapDrawn(&commands);
      float worst = 0.f;
      float worst_exact = 0.f;
      for (UINT y = 3; y < H; y += 97) {
        for (UINT x = 5; x < W; x += 61) {
          const float at_x = std::clamp(((float(x) + 0.5f) * 0.5f) + jitters[index][0], 0.5f, 1919.5f) - 0.5f;
          const float at_y = std::clamp(((float(y) + 0.5f) * 0.5f) + jitters[index][1], 0.5f, 1079.5f) - 0.5f;
          const UINT low_x = UINT(at_x);
          const UINT low_y = UINT(at_y);
          const UINT high_x = std::min(low_x + 1, 1919u);
          const UINT high_y = std::min(low_y + 1, 1079u);
          const float top = std::lerp(texel(low_x, low_y), texel(high_x, low_y), at_x - float(low_x));
          const float bottom = std::lerp(texel(low_x, high_y), texel(high_x, high_y), at_x - float(low_x));
          const float truth = std::lerp(top, bottom, at_y - float(low_y));
          const float expected = Stored(truth);
          worst = std::max(worst, std::abs(pictures[index].At(x, y, 1) - expected) / expected);
          worst_exact = std::max(worst_exact, std::abs(pictures[index].At(x, y, 1) - truth) / truth);
        }
      }
      std::printf("  B4: jitter %.3f %.3f: the stretch's worst relative error %.6f (bar %.6f), against the unrounded truth %.6f\n",
                  jitters[index][0], jitters[index][1], worst, 1.f / 1024.f, worst_exact);
      CHECK("B4", worst <= 1.f / 1024.f);
      // The next frame: the size as it was, no jitter.
      present(half);
      CHECK("B4", runtime.render_width == 1920 && runtime.render_height == 1080 && runtime.jitter[0] == 0.f && runtime.jitter[1] == 0.f);
      sun_draw();
      read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    float moved = 0.f;
    float control = 0.f;
    for (UINT y = 103; y < H - 100; y += 37) {
      for (UINT x = 101; x < W - 100; x += 29) {
        moved = std::max(moved, std::abs(pictures[0].At(x, y, 0) - pictures[1].At(x, y, 0)));
        // As if each were read at the place the other way round the jitter.
        const auto wrong = [&](const std::array<float, 2>& jitter) {
          return wave(((float(x) + 0.5f) * 0.5f) - (2.f * jitter[0]), ((float(y) + 0.5f) * 0.5f) - (2.f * jitter[1]));
        };
        control = std::max(control, std::abs(wrong(jitters[0]) - wrong(jitters[1])));
      }
    }
    std::printf("  B4: two jittered pictures differ by %.4f (bar 0.02), read the other way round by %.4f\n", moved, control);
    CHECK("B4", jitters[0] != jitters[1] && moved <= 0.02f && control > 0.04f);
    // The helper gone.
    bridge.failed = true;
    present(half);
    CHECK("B4", runtime.render_width == W && runtime.render_height == H && !aa::internal::scaling.load());
    sun_draw();
    const size_t before = evaluations.size();
    const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    CHECK("B4", is_game(luma, wide_scene) && evaluations.size() == before);
    aa::OnTonemapDrawn(&commands);
    bridge.failed = false;
    answer = Result::VALUE;
  }

  // B6.
  {
    std::vector<HALF> texels(size_t{W} * H * 4);
    std::vector<float> greys = {0.f};
    for (float value = 1e-5f; value < 1.2e4f; value *= 1.13f) greys.push_back(value);
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const HALF grey = XMConvertFloatToHalf(greys[x % greys.size()]);
        std::fill_n(&texels[(size_t{y} * W + x) * 4], 3, grey);
        texels[(size_t{y} * W + x) * 4 + 3] = XMConvertFloatToHalf(float(y % 256) / 255.f);
      }
    }
    // Each channel its own value: grey passes every matrix whose rows sum to 1.
    std::vector<HALF> coloured = texels;
    for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
      const size_t grey = (texel % W) % greys.size();
      coloured[(texel * 4) + 1] = XMConvertFloatToHalf(greys[((grey * 7) + 3) % greys.size()]);
      coloured[(texel * 4) + 2] = XMConvertFloatToHalf(greys[((grey * 13) + 5) % greys.size()]);
    }
    const auto worst_steps = [&](const Picture& picture, bool root, std::span<const HALF> texels) {
      float worst = 0.f;
      for (UINT y = 0; y < H; y += 41) {
        for (UINT x = 0; x < greys.size(); ++x) {
          for (UINT channel = 0; channel < 4; ++channel) {
            const float truth = XMConvertHalfToFloat(texels[(size_t{y} * W + x) * 4 + channel]);
            const float expected = (root && channel != 3) ? Stored(Stored(std::sqrt(truth)) * Stored(std::sqrt(truth))) : truth;
            worst = std::max(worst, std::abs(picture.At(x, y, channel) - expected) / HalfStep(expected));
          }
        }
      }
      return worst;
    };
    context->UpdateSubresource(wide_scene.texture.Get(), 0, nullptr, coloured.data(), W * 8, 0);
    answer = Result::INPUT;
    for (int index = 0; index < 3; ++index) frame(native, wide_scene);
    const float input_steps = worst_steps({Read(bridge.color.texture.Get(), 8)}, false, coloured);
    const float scene_steps = worst_steps({Read(runtime.objects.result.Get(), 8)}, false, coloured);
    CHECK("B6", input_steps == 0.f);
    answer = Result::NEGATIVE;
    frame(native, wide_scene);
    const Picture negative = {Read(runtime.objects.result.Get(), 8)};
    CHECK("B6", negative.At(7, 9, 0) == 0.f && negative.At(7, 9, 2) == 0.f);
    answer = Result::INPUT;
    aa::Settings after = native;
    after.before_tone_map = false;
    for (int index = 0; index < 3; ++index) {
      present(after);
      sun_draw();
      context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
      context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B6", bridge.color_square_root);
    const Picture rooted = {Read(output.texture.Get(), 8)};
    const float root_steps = worst_steps(rooted, true, texels);
    std::printf("  B6: worst half-float steps: the upscaler's input %.2f (bar 0), the scene %.2f, the square root %.2f (bar 2), against the unrounded truth %.2f\n",
                input_steps, scene_steps, root_steps, worst_steps(rooted, false, texels));
    CHECK("B6", scene_steps <= 2.f && root_steps <= 2.f);
    answer = Result::VALUE;
  }

  // B8: the points take turns, each frame's tone mapper reading last frame's.
  {
    aa::Settings k = half;
    k.dlaa_preset = 11;
    cold();
    const size_t logged = log_lines.size();
    for (uint32_t index = 0; index < 8; ++index) {
      const std::array<float, 2> values = {0.125f * float(index), 2.f + (1.5f * float(index))};
      present(k);
      sun_draw();
      game_viewport(FULL);
      read(LUMA, scene.srv.Get(), downsample.rtv.Get());
      points_draw(index % 2, values);
      context->PSSetShaderResources(0, 1, points[(index + 1) % 2].srv.GetAddressOf());
      read(T00, scene.srv.Get(), output.rtv.Get());
      if (index != 0 && !evaluations.empty() && runtime.upscaled_frame == runtime.frame) {
        const float expected = 1.f / ((2.f + (1.5f * float(index - 1))) - (0.125f * float(index - 1)));
        CHECK("B8", evaluations.back().exposure_written && std::abs(evaluations.back().exposure - expected) <= HalfStep(expected));
      }
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B8", evaluations.size() >= 4 && features() == 1);
    CHECK("B8", !std::ranges::any_of(log_lines.begin() + logged, log_lines.end(), [](const std::string& line) { return (line.find("other black and white points") != std::string::npos); }));
    std::printf("  B8: preset K: %zu evaluations, %zu feature(s), the last exposure %.6f\n", evaluations.size(), features(), evaluations.empty() ? 0.f : evaluations.back().exposure);
    // The constant tone mapper: its own b1.
    cold();
    for (int index = 0; index < 6; ++index) {
      present(k);
      sun_draw();
      context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
      read(T10, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B8", !evaluations.empty() && features() == 1 && evaluations.back().exposure_written && evaluations.back().exposure == 0.25f);
    // A tone mapper without points (none were ever noted): NVIDIA's automatic exposure, one feature more at the most.
    cold();
    for (int index = 0; index < 6; ++index) frame(k, scene);
    CHECK("B8", !evaluations.empty() && !evaluations.back().exposure_written);
    for (const bool reconstruct : {false, true}) {
      aa::Settings none = reconstruct ? k : half;
      none.ray_reconstruction = reconstruct;
      CHECK("B8", !aa::internal::WantsExposure(none));
    }
    // B8c.
    for (const auto& [mode, share, exposed] : {std::tuple{bridge_ns::RENDER_SIZES_DLAA, 1.f, true}, std::tuple{bridge_ns::RENDER_SIZES_QUALITY, 2.f / 3.f, true},
                                               std::tuple{bridge_ns::RENDER_SIZES_PERFORMANCE, 0.5f, false}}) {
      aa::Settings unnamed = half;
      unnamed.dlaa_preset = 0;
      unnamed.dlss_mode = mode;
      unnamed.render_scale = share;
      cold();
      for (int index = 0; index < 6; ++index) {
        present(unnamed);
        sun_draw();
        context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
        read(T10, scene.srv.Get(), output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      CHECK("B8c", !evaluations.empty() && evaluations.back().preset == 0 && evaluations.back().exposure_written == exposed
                       && (!exposed || evaluations.back().exposure == 0.25f));
    }
    cold();
  }

  // B9.
  {
    const auto settled = [&](aa::Settings settings) {
      cold();
      for (int index = 0; index < 4; ++index) frame(settings, scene);
      return evaluations.empty() ? std::array<uint32_t, 2>{} : std::array<uint32_t, 2>{evaluations.back().width, evaluations.back().height};
    };
    constexpr std::array<float, bridge_ns::RENDER_SIZES_MODES> SHARES = {1.f, 2.f / 3.f, 0.58f, 0.5f, 1.f / 3.f};
    // Ultra Quality: its row's 77 % without a size of NGX's, silent; else NGX's.
    {
      aa::Settings settings = half;
      settings.render_scale = 0.77f;
      settings.dlss_mode = bridge_ns::RENDER_SIZES_ULTRA_QUALITY;
      const size_t logged = log_lines.size();
      CHECK("B9", settled(settings) == twattila::frame_history::AspectSize(W, H, 0.77f) && logged_since(logged, "NVIDIA has no size") == 0);
      ultra_quality = {.width = 2954, .height = 1662};
      CHECK("B9", (settled(settings) == std::array<uint32_t, 2>{2954, 1662}));
      ultra_quality = {};
    }
    for (uint32_t mode = 0; mode < bridge_ns::RENDER_SIZES_V36_MODES; ++mode) {
      aa::Settings settings = half;
      settings.render_scale = SHARES[mode];
      settings.dlss_mode = static_cast<bridge_ns::RenderSizesMode>(mode);
      CHECK("B9", settled(settings) == NGX_SIZES[mode]);
    }
    CHECK("B9", twattila::frame_history::AspectSize(W, H, 0.58f) != NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED]);
    for (const float share : {0.77f, 0.01f, 0.25f, 0.99f}) {
      aa::Settings settings = half;
      settings.render_scale = share;
      settings.dlss_mode = std::nullopt;
      CHECK("B9", settled(settings) == twattila::frame_history::AspectSize(W, H, std::max(share, 0.010000945f)));
    }
  }

  // B11.
  {
    const auto bias = [&](const aa::Settings& settings) {
      cold();
      for (int index = 0; index < 5; ++index) frame(settings, scene);
      present(settings);
      aa::internal::OnPresent(&queue, &swapchain, nullptr, nullptr, 0, nullptr);
      return twattila::texture_lod_bias::Bias();
    };
    aa::Settings xess = native;
    xess.method = aa::Method::XESS;
    xess.dlss_mode = std::nullopt;
    aa::Settings xess_half = xess;
    xess_half.render_scale = 0.5f;
    CHECK("B11", bias(xess) == 0.f && bias(xess_half) == -1.f && bias(half) == -2.f && bias(native) == -1.f);
    CHECK("B11", bias({}) == 0.f);
    bias(native);
    sun_draw();
    game_viewport(FULL);
    CHECK("B11", aa::internal::main_view.load());
    game_viewport({.Width = 2048.f, .Height = 2048.f, .MaxDepth = 1.f});
    CHECK("B11", !aa::internal::main_view.load());
    game_viewport(FULL);
    read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    CHECK("B11", !aa::internal::main_view.load());
    game_viewport(FULL);
    CHECK("B11", !aa::internal::main_view.load());
    aa::OnTonemapDrawn(&commands);
  }

  // B12.
  {
    cold();
    for (int index = 0; index < 5; ++index) frame(half, scene);
    const auto resets = [&](size_t from) {
      return std::count_if(evaluations.begin() + from, evaluations.end(), [](const Evaluation& evaluation) { return evaluation.reset; });
    };
    size_t from = evaluations.size();
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 3 && resets(from) == 0);
    // A cut (OnSunDraw's own test is tw_camera_cut's).
    from = evaluations.size();
    present(half);
    sun_draw();
    twattila::camera_cut::frame_cut.store(true);
    read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    read(T00, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 4 && resets(from) == 1 && evaluations[from].reset);
    // Another feed: preset L's scene to K's scene with an exposure, its first evaluation alone.
    aa::Settings k = half;
    k.dlaa_preset = 11;
    from = evaluations.size();
    for (uint32_t index = 0; index < 6; ++index) {
      present(k);
      sun_draw();
      context->PSSetConstantBuffers(1, 1, constant_points.GetAddressOf());
      read(T10, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B12", evaluations.size() > from + 2 && resets(from) == 1 && evaluations[from].reset && evaluations.back().exposure_written);
    // Back to preset L, which waits for no exposure: an evaluation in every frame, so the other input alone starts the
    // history again (the frame K waited for its first exposure is a gap, a reset of its own).
    from = evaluations.size();
    for (int index = 0; index < 3; ++index) frame(half, scene);
    CHECK("B12", evaluations.size() == from + 3 && resets(from) == 1 && evaluations[from].reset);
  }

  // B12d.
  {
    struct Case { const char* name; bool before_tone_map; bool root; bool linear_frame; bool reconstruct; bool restarts; };
    for (const Case& one : {Case{"DLSS", false, true, false, false, true}, Case{"Ray Reconstruction", false, true, true, true, true},
                            Case{"t00's light", false, true, true, false, false}, Case{"DLSS Input at Linear", false, false, false, false, false},
                            Case{"before the tone mapper", true, true, false, false, false}}) {
      aa::Settings settings = native;
      settings.before_tone_map = one.before_tone_map;
      settings.tone_mapped_root = one.root;
      settings.linear_frame = one.linear_frame;
      settings.ray_reconstruction = one.reconstruct;
      settings.frame_gamma = 2.f;
      cold();
      const auto frames = [&](int count) {
        const size_t from = evaluations.size();
        for (int index = 0; index < count; ++index) {
          present(settings);
          sun_draw();
          if (one.reconstruct) runtime.objects.guides_frame = runtime.frame;  // its guides, of no matter here
          if (one.before_tone_map) {
            read(LUMA, scene.srv.Get(), downsample.rtv.Get());
            read(T00, scene.srv.Get(), output.rtv.Get());
          }
          context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
          aa::OnTonemapDrawn(&commands);
        }
        return std::vector<Evaluation>(evaluations.begin() + from, evaluations.end());
      };
      const auto resets = [](const std::vector<Evaluation>& ran) { return std::ranges::count_if(ran, [](const Evaluation& evaluation) { return evaluation.reset; }); };
      frames(5);
      const auto steady = frames(3);
      settings.frame_gamma = 2.2f;
      const auto changed = frames(3);
      const bool right = steady.size() == 3 && resets(steady) == 0 && changed.size() == 3 && changed.back().ray_reconstruction == one.reconstruct
                         && resets(changed) == (one.restarts ? 1 : 0) && changed.front().reset == one.restarts;
      if (!right) {
        std::printf("  B12d: %s: %zu + %zu evaluations, %td + %td resets\n", one.name, steady.size(), changed.size(), resets(steady), resets(changed));
      }
      CHECK("B12d", right);
    }
    cold();
  }

  // B14.
  for (const uint32_t view : {0u, 1u, 2u, 4u}) {
    cold();
    aa::Settings settings = half;
    settings.debug_view = view;
    for (int index = 0; index < 5; ++index) frame(settings, scene);
    const size_t before = evaluations.size();
    Clear(output, 7.f);
    const auto [luma, tone] = frame(settings, scene);
    CHECK("B14", evaluations.size() == before + 1 && luma.evaluations == before + 1 && is_result(luma) && is_result(tone));
    const Picture picture = {Read(output.texture.Get(), 8)};
    for (const auto& [x, y] : std::to_array<std::pair<UINT, UINT>>({{0, 0}, {W - 1, 0}, {0, H - 1}, {W - 1, H - 1}, {W / 2, H / 2}})) {
      CHECK("B14", (picture.At(x, y, 0) == 7.f) == (view == 0));
    }
  }

  // B1b: the game's shader through the pipeline events, view_share's patch of it, then the callbacks by hash.
  {
    constexpr char CODE[] = "Texture2D<float4> s_scene : register(t0); SamplerState s_linear : register(s0);"
                            "float4 main(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target {"
                            " const float4 colour = s_scene.Sample(s_linear, uv); return colour * colour.w; }";
    ComPtr<ID3DBlob> blob;
    D3DCompile(CODE, sizeof(CODE) - 1, nullptr, nullptr, nullptr, "main", "ps_4_0", 0, 0, blob.GetAddressOf(), nullptr);
    reshade::api::shader_desc code = {.code = blob->GetBufferPointer(), .code_size = blob->GetBufferSize()};
    const uint32_t hash = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code.code), code.code_size);
    twattila::view_share::internal::runtime.region_reads[hash].region_slots = 0b1;
    namespace action = renodx::utils::command_action;
    namespace pipeline = renodx::utils::pipeline;
    pipeline::internal::shared.RegisterModule();
    pipeline::internal::shared.data->track_shader_hashes = true;
    pipeline::internal::shared.data->on_create_callbacks.push_back(twattila::view_share::internal::OnCreatePipeline);
    pipeline::internal::shared.data->on_init_callbacks.push_back(action::internal::OnInitPipeline);
    action::Register(aa::internal::OnSceneRead, {.shader_hash = hash, .command_types = action::COMMAND_TYPE_DIRECT_DRAW}, &LUMA);
    const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::pixel_shader, 1, &code};
    const void* game_code = code.code;
    const bool modified = pipeline::OnCreatePipeline(&mock_device, {0}, 1, &subobject);
    CHECK("B1b", modified && code.code != game_code
                     && renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code.code), code.code_size) != hash);
    constexpr reshade::api::pipeline HANDLE_1B = {0x1B};
    pipeline::OnInitPipeline(&mock_device, {0}, 1, &subobject, HANDLE_1B);
    size_t callbacks = 0;
    action::internal::shared.data->registrations_by_pipeline_handle.if_contains(HANDLE_1B.handle, [&](const auto& entry) {
      for (const auto& [type, registrations] : entry.second.registrations_by_command_type) {
        if (type == action::COMMAND_TYPE_DRAW) callbacks += registrations.size();
      }
    });
    std::printf("  B1b: %zu draw callback(s) on the patched shader's pipeline\n", callbacks);
    CHECK("B1b", callbacks == 1);
  }

  // B2.
  for (const aa::Settings& settings : {half, native}) {
    cold();
    for (int index = 0; index < 5; ++index) frame(settings, wide_scene);
    const float share = (settings.render_scale == 1.f) ? 1.f : 0.5f;
    const size_t logged = log_lines.size();
    // The layer's texels, inside the render size's corner.
    const std::vector<HALF> layer(size_t{64} * 64 * 4, XMConvertFloatToHalf(5.f));
    const D3D11_BOX box = {.left = 800, .top = 400, .front = 0, .right = 864, .bottom = 464, .back = 1};
    const std::array<float, 4> black = {};
    const auto clear_scene = [&] { context->ClearRenderTargetView(wide_scene.rtv.Get(), black.data()); };
    const auto draw_layer = [&] {
      late_draw(wide_scene);
      context->UpdateSubresource(wide_scene.texture.Get(), 0, &box, layer.data(), 64 * 8, 0);
    };
    answer = Result::INPUT;
    // Into another target, and after the tone mapper: nothing.
    present(settings);
    sun_draw();
    game_viewport(FULL);
    read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    late_draw(output);
    CHECK("B2", !runtime.objects.late_scene_draws);
    read(T00, wide_scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    late_draw(wide_scene);
    CHECK("B2", !runtime.objects.late_scene_draws && logged_since(logged, "after its first reader") == 0);
    // Frame n: after the first reader took it.
    size_t before = evaluations.size();
    present(settings);
    sun_draw();
    game_viewport(FULL);
    clear_scene();
    const Draw first = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
    draw_layer();
    read(T00, wide_scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
    CHECK("B2", is_result(first) && evaluations.size() == before + 1 && logged_since(logged, "0x0124E91B") == 1);
    for (int index = 0; index < 3; ++index) {
      before = evaluations.size();
      present(settings);
      sun_draw();
      game_viewport(FULL);
      clear_scene();
      const Draw luma = read(LUMA, wide_scene.srv.Get(), downsample.rtv.Get());
      CHECK("B2", luma.evaluations == before && is_game(luma, wide_scene) && luma.share == 0.5f);
      game_viewport(FULL);
      CHECK("B2", Covers(BoundViewport(), UINT(float(W) * share), UINT(float(H) * share)));
      draw_layer();
      const Draw tone = read(T00, wide_scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      CHECK("B2", tone.evaluations == before + 1 && is_result(tone) && evaluations.size() == before + 1 && Covers(tone.viewport, W, H));
      const Picture result = {Read(runtime.objects.result.Get(), 8)};
      CHECK("B2", result.At(820, 420, 1) == 5.f && result.At(700, 420, 1) == 0.f);
    }
    CHECK("B2", logged_since(logged, "after its first reader") == 1);
    answer = Result::VALUE;
    // Another device, then the test's again: at the first reader.
    ComPtr<ID3D11Device> second;
    D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, second.GetAddressOf(), nullptr, nullptr);
    CHECK("B2", second && aa::internal::PrepareDevice(second.Get()) && !runtime.objects.late_scene_draws);
    for (int index = 0; index < 5; ++index) frame(settings, wide_scene);
    before = evaluations.size();
    const auto [luma, tone] = frame(settings, wide_scene);
    CHECK("B2", luma.evaluations == before + 1 && is_result(luma) && is_result(tone));
  }

  // B4b.
  {
    aa::Settings balanced = half;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    const auto size = [&] { return evaluations.empty() ? std::array<uint32_t, 2>{} : std::array<uint32_t, 2>{evaluations.back().width, evaluations.back().height}; };
    cold();
    size_t logged = log_lines.size();
    opening.store(true);
    for (int index = 0; index < 130; ++index) frame(balanced, scene);
    CHECK("B4b", bridge_ns::Opening() && evaluations.empty());
    opening.store(false);
    for (int poll = 0; poll < 100 && shared.render_sizes_known == 0; ++poll) Sleep(10);
    for (int index = 0; index < 4; ++index) frame(balanced, scene);
    CHECK("B4b", size() == NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED] && features() == 1 && logged_since(logged, "gave no render sizes") == 0);
    // No sizes, though answered.
    cold();
    logged = log_lines.size();
    sizes_given = false;
    for (int index = 0; index < 130; ++index) frame(balanced, scene);
    CHECK("B4b", size() == twattila::frame_history::AspectSize(W, H, 0.58f) && size_requests == 120 && logged_since(logged, "gave no render sizes") == 1);
    // Another display size.
    sizes_given = true;
    const Target small_scene = MakeTarget(SMALL_W, SMALL_H, DXGI_FORMAT_R11G11B10_FLOAT);
    const Target small_output = MakeTarget(SMALL_W, SMALL_H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    D3D11_TEXTURE2D_DESC small_depth_desc = depth_desc;
    small_depth_desc.Width = SMALL_W;
    small_depth_desc.Height = SMALL_H;
    ComPtr<ID3D11Texture2D> small_depth;
    ComPtr<ID3D11DepthStencilView> small_dsv;
    device->CreateTexture2D(&small_depth_desc, nullptr, small_depth.GetAddressOf());
    device->CreateDepthStencilView(small_depth.Get(), &dsv_desc, small_dsv.GetAddressOf());
    Clear(small_scene, SCENE);
    mock_device.back_buffer.texture.width = SMALL_W;
    mock_device.back_buffer.texture.height = SMALL_H;
    std::swap(dsv, small_dsv);
    evaluations.clear();
    for (int index = 0; index < 6; ++index) {
      present(balanced);
      sun_draw();
      read(T00, small_scene.srv.Get(), small_output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
    }
    CHECK("B4b", size() == SMALL_NGX_SIZES[bridge_ns::RENDER_SIZES_BALANCED] && size() != twattila::frame_history::AspectSize(SMALL_W, SMALL_H, 0.58f));
    // B23.
    for (const auto& [share, wanted] : {std::pair{1.f / 3.f, std::array<uint32_t, 2>{864, 486}},
                                        std::pair{0.25f, twattila::frame_history::AspectSize(SMALL_W, SMALL_H, 0.25f)}}) {
      aa::Settings xess = balanced;
      xess.method = aa::Method::XESS;
      xess.dlss_mode = std::nullopt;
      xess.render_scale = share;
      cold();
      for (int index = 0; index < 6; ++index) {
        present(xess);
        sun_draw();
        read(T00, small_scene.srv.Get(), small_output.rtv.Get());
        aa::OnTonemapDrawn(&commands);
      }
      CHECK("B23", size() == wanted && runtime.render_width == wanted[0] && runtime.render_height == wanted[1]);
    }
    mock_device.back_buffer.texture.width = W;
    mock_device.back_buffer.texture.height = H;
    std::swap(dsv, small_dsv);
  }

  // B8b: two textures in turn; frames 5 and 6 have no points draw, the game clears the one the tone mapper reads from 6 on.
  {
    aa::Settings k = half;
    k.dlaa_preset = 11;
    cold();
    runtime.logged_points = false;
    const size_t logged = log_lines.size();
    constexpr std::array<float, 2> CLEARED = {0.f, 8.f};
    for (uint32_t index = 0; index < 8; ++index) {
      present(k);
      sun_draw();
      game_viewport(FULL);
      read(LUMA, scene.srv.Get(), downsample.rtv.Get());
      if (index < 5) points_draw(index % 2, {0.f, 2.f});
      if (index == 5) context->UpdateSubresource(points[1].texture.Get(), 0, nullptr, CLEARED.data(), 8, 0);
      context->PSSetShaderResources(0, 1, points[(index < 6) ? (index + 1) % 2 : 1].srv.GetAddressOf());
      read(T00, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      if (index == 5) CHECK("B8b", !evaluations.empty() && evaluations.back().exposure == 0.5f);
    }
    std::printf("  B8b: the exposure two frames after a cleared points texture %.4f (bar 0.1250)\n", evaluations.empty() ? 0.f : evaluations.back().exposure);
    CHECK("B8b", !evaluations.empty() && evaluations.back().exposure == 0.125f && logged_since(logged, "other black and white points") == 0);
  }

  // B16.
  {
    namespace generation = twattila::frame_generation;
    static std::array<float, 64> injection = {};
    auto& state = generation::internal::state;
    state.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
    state.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
    state.hdr10_pixel_code = __fg_hdr10;
    state.injection = injection.data();
    state.injection_bytes = sizeof(injection);
    state.format = DXGI_FORMAT_R10G10B10A2_UNORM;
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    for (const bool reconstruct : {false, true}) {
      cold();
      aa::Settings settings = half;
      settings.frame_generation = 2;
      settings.ray_reconstruction = reconstruct;
      for (int index = 0; index < 5; ++index) {
        const auto [luma, tone] = frame(settings, scene);
        const bool ran = runtime.upscaled_frame == runtime.frame;
        CHECK("B16", state.objects.target.Get() != output.texture.Get() && (!ran || (!state.hudless && !state.output_drawn)));
        // The game's pass after it (hdr_to_screen): its own draw callback's, into the target the presented frame comes from.
        context->OMSetRenderTargets(1, screen.rtv.GetAddressOf(), nullptr);
        aa::OnTonemapDrawn(&commands);
        CHECK("B16", !ran || (state.kept && state.output_drawn && state.objects.target.Get() == screen.texture.Get()));
        if (index == 4) CHECK("B16", ran && is_result(tone));
      }
    }
    state.format = DXGI_FORMAT_UNKNOWN;
    state.vertex_code = {};
    state.objects = {};
  }

  // The game's camera constants as it uploads them: a perspective from `eye`, `planes` its near and far, at the display's size.
  const auto camera_registers = [](const std::array<float, 3>& eye, const std::array<float, 3>& direction, const std::array<float, 2>& planes,
                                   float width, float height) {
    std::array<float, (aa::internal::CAMERA_BYTES / 4)> registers = {};
    const auto row = [&registers](size_t index) { return registers.begin() + (index * 4); };
    const DirectX::XMMATRIX view = DirectX::XMMatrixLookToLH(DirectX::XMVectorSet(eye[0], eye[1], eye[2], 1.f),
                                                             DirectX::XMVectorSet(direction[0], direction[1], direction[2], 0.f),
                                                             DirectX::XMVectorSet(0.f, 1.f, 0.f, 0.f));
    const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(0.9f, 16.f / 9.f, planes[0], planes[1]);
    const auto store = [&](size_t index, DirectX::FXMMATRIX matrix) {
      DirectX::XMFLOAT4X4 transposed;
      DirectX::XMStoreFloat4x4(&transposed, DirectX::XMMatrixTranspose(matrix));
      std::copy_n(&transposed.m[0][0], 16, row(index));
    };
    store(aa::internal::PROJECTION, projection);
    store(aa::internal::INVERSE_PROJECTION, DirectX::XMMatrixInverse(nullptr, projection));
    store(aa::internal::VIEW_PROJECTION, DirectX::XMMatrixMultiply(view, projection));
    store(aa::internal::INVERSE_VIEW_PROJECTION, DirectX::XMMatrixInverse(nullptr, DirectX::XMMatrixMultiply(view, projection)));
    std::copy_n(std::array<float, 4>{eye[0], eye[1], eye[2], 1.f}.begin(), 4, row(0));
    std::copy_n(std::array<float, 4>{float(W), float(H), 1.f / float(W), 1.f / float(H)}.begin(), 4, row(aa::internal::SCREEN_SIZE));
    std::copy_n(std::array<float, 4>{width, height, 1.f / width, 1.f / height}.begin(), 4, row(aa::internal::VIEWPORT));
    return registers;
  };
  // A whole frame from that camera (`registers`: then as drawn, with the jitter); `between` the sun light's draw and the readers.
  const auto camera_frame = [&](const aa::Settings& settings, auto* registers, auto&& between) {
    present(settings);
    runtime.uploads.clear();
    aa::internal::JitterCamera(camera.Get(), reinterpret_cast<std::byte*>(registers->data()));
    sun_draw();
    game_viewport(FULL);
    between();
    read(LUMA, scene.srv.Get(), downsample.rtv.Get());
    read(T00, scene.srv.Get(), output.rtv.Get());
    aa::OnTonemapDrawn(&commands);
  };

  // B17.
  {
    odd_sizes = true;
    cold();
    aa::Settings balanced = half;
    balanced.render_scale = 0.58f;
    balanced.dlss_mode = bridge_ns::RENDER_SIZES_BALANCED;
    // Turned and away from the origin.
    const auto camera_at = [&](float x, float width, float height) {
      return camera_registers({x, 23.f, -40.f}, {0.4f, -0.3f, 0.85f}, {0.5f, 4000.f}, width, height);
    };
    context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.9991f, 0);
    const auto worst_motion = [&](float moved) {
      for (int index = 0; index < 6; ++index) {
        auto registers = camera_at((index == 5) ? moved : 0.f, float(W), float(H));
        camera_frame(balanced, &registers, [&] {
          if (index != 5) return;
          CHECK("B17", runtime.render_width == 2227 && runtime.render_height == 1253 && (runtime.jitter[0] != 0.f || runtime.jitter[1] != 0.f));
          // A half-size pass: its camera's viewport and the bound one.
          auto half_registers = camera_at(0.f, float(W / 2), float(H / 2));
          CHECK("B17", aa::internal::JitterCamera(half_share.Get(), reinterpret_cast<std::byte*>(half_registers.data())));
          game_viewport({.Width = float(W / 2), .Height = float(H / 2), .MaxDepth = 1.f});
          const auto viewport = BoundViewport();
          CHECK("B17", Covers(viewport, 1113, 626) && half_registers[aa::internal::VIEWPORT * 4] == viewport.Width
                           && half_registers[(aa::internal::VIEWPORT * 4) + 1] == viewport.Height);
          game_viewport(FULL);
        });
      }
      const std::vector<uint8_t> motion = Read(bridge.motion.texture.Get(), 4);
      float worst = 0.f;
      for (UINT y = 0; y < 1253; ++y) {
        for (UINT x = 0; x < 2227; ++x) {
          std::array<HALF, 2> value = {};
          std::memcpy(value.data(), motion.data() + (((size_t{y} * W) + x) * 4), 4);
          for (const HALF component : value) worst = std::max(worst, std::abs(XMConvertHalfToFloat(component)));
        }
      }
      return worst;
    };
    const float still = worst_motion(0.f);
    const float moved = worst_motion(0.1f);
    std::printf("  B17: 2227 x 1253: the worst motion of a still camera %.6f px (bar 0), of a moved one %.3f px\n", still, moved);
    CHECK("B17", still == 0.f && moved > 0.05f);
    odd_sizes = false;
    cold();
  }

  // B21.
  {
    namespace dump = twattila::pass_dump::internal;
    const std::filesystem::path folder = std::filesystem::absolute("dump_b21");
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    dump::Start(folder);
    context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.9991f, 0);
    // The copy that the event "aa.motion" names, as the dump's file holds it.
    const auto dumped = [](const std::filesystem::path& frame) {
      const auto whole = [](const std::filesystem::path& path) {
        std::ifstream file(path, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      };
      const std::string text = whole(frame / "manifest.json");
      constexpr std::string_view EVENT = R"("before":{"aa.motion":)";
      constexpr std::string_view COPIES = "\"copies\":[\n";
      constexpr std::string_view BLOB = R"("blob":")";
      const size_t event = text.find(EVENT);
      size_t line = text.find(COPIES);
      if (event == std::string::npos || line == std::string::npos) return std::string();
      for (int copy = std::atoi(text.c_str() + event + EVENT.size()); copy > 0; --copy) line = text.find(",\n", line) + 1;
      const size_t name = text.find(BLOB, line) + BLOB.size();
      return whole(frame / "blobs" / text.substr(name, text.find('"', name) - name));
    };
    for (const auto& [settings, mode] : {std::pair{native, " draws"}, std::pair{half, " draws"}, std::pair{native, ""}}) {
      cold();
      std::vector<uint8_t> last;
      for (int index = 0; index < 6; ++index) {
        auto registers = camera_registers({(index == 5) ? 0.1f : 0.f, 23.f, -40.f}, {0.4f, -0.3f, 0.85f}, {0.5f, 4000.f}, float(W), float(H));
        if (index == 5) {
          last = Read(bridge.motion.texture.Get(), 4);
          const std::unique_lock lock(dump::state.mutex);
          dump::Arm(std::format("1 motion{}", mode));
        }
        dump::Present(context.Get());
        camera_frame(settings, &registers, [] {});
      }
      const auto frame = folder / "motion" / std::format("frame_{}", dump::state.presents);
      const std::vector<uint8_t> motion = Read(bridge.motion.texture.Get(), 4);
      dump::Present(context.Get());
      dump::Present(context.Get());
      for (int waited = 0; waited < 1000 && !std::filesystem::exists(frame / "done.txt"); ++waited) Sleep(10);
      const std::string bytes = dumped(frame);
      std::printf("  B21: %s, %u x %u: %zu bytes of the upscaler's motion in the dump, %zu in its texture\n", (mode[0] == 0 ? "one frame" : "every draw"),
                  runtime.render_width, runtime.render_height, bytes.size(), motion.size());
      CHECK("B21", std::filesystem::exists(frame / "done.txt") && std::ranges::equal(bytes, motion, {}, [](char byte) { return static_cast<uint8_t>(byte); }));
      CHECK("B21", motion != last);  // this frame's, not the one before's
    }
    CHECK("B21", dump::Stop(5000));
    std::filesystem::remove_all(folder, ignored);
    cold();
  }

  // B19.
  {
    static std::vector<std::pair<ID3D11Texture2D*, float>> sharpened;
    static bool hudless_first = false;
    aa::InstallSharpener([](ID3D11DeviceContext*, ID3D11Texture2D* target, float sharpness) {
      sharpened.emplace_back(target, sharpness);
      hudless_first = hudless_first || twattila::frame_generation::internal::state.output_drawn;
    });
    // Frame generation on, as in B16.
    static std::array<float, 64> injection = {};
    auto& generation = twattila::frame_generation::internal::state;
    generation.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
    generation.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
    generation.hdr10_pixel_code = __fg_hdr10;
    generation.injection = injection.data();
    generation.injection_bytes = sizeof(injection);
    generation.format = DXGI_FORMAT_R10G10B10A2_UNORM;
    const Target screen = MakeTarget(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    // The frames the upscaler ran in, and whether the sharpener ran in those alone, once, on the output of the pass after the tone mapper.
    const auto run = [&](const aa::Settings& settings) {
      cold();
      sharpened.clear();
      size_t ran = 0;
      bool right = true;
      for (int index = 0; index < 6; ++index) {
        const size_t before = sharpened.size();
        frame(settings, scene);
        right = right && sharpened.size() == before;
        context->OMSetRenderTargets(1, screen.rtv.GetAddressOf(), nullptr);  // hdr_to_screen, as in B16
        aa::OnTonemapDrawn(&commands);
        const bool resolved = runtime.upscaled_frame == runtime.frame;
        ran += resolved ? 1 : 0;
        right = right && sharpened.size() == before + (resolved ? 1 : 0)
                && (!resolved || sharpened.back() == std::pair{screen.texture.Get(), settings.dlss_sharpness})
                && (!resolved || !settings.before_tone_map || generation.output_drawn);
        aa::OnTonemapDrawn(&commands);  // one more pass on it
        right = right && sharpened.size() == before + (resolved ? 1 : 0);
      }
      return std::pair{ran, right};
    };
    aa::Settings sharp = half;
    sharp.dlss_sharpness = 0.5f;
    sharp.frame_generation = 2;
    const auto before_tone_map = run(sharp);
    aa::Settings after = sharp;
    after.before_tone_map = false;
    const auto after_tone_map = run(after);
    CHECK("B19", before_tone_map.first != 0 && before_tone_map.second && after_tone_map.first != 0 && after_tone_map.second);
    aa::Settings xess = sharp;
    xess.method = aa::Method::XESS;
    xess.dlss_mode = std::nullopt;
    aa::Settings xess_after = xess;
    xess_after.before_tone_map = false;
    for (const aa::Settings& settings : {xess, xess_after}) {
      const auto [ran, right] = run(settings);
      std::printf("  B19: XeSS %s the tone mapper: %zu frames, %zu sharpened\n", (settings.before_tone_map ? "before" : "after"), ran, sharpened.size());
      CHECK("B19", ran != 0 && right);
    }
    CHECK("B19", !hudless_first);
    aa::Settings xess_unasked = xess;
    xess_unasked.dlss_sharpness = 0.f;
    aa::Settings fsr = sharp;
    fsr.method = aa::Method::FSR;
    fsr.dlss_mode = std::nullopt;
    aa::Settings viewed = sharp;
    viewed.debug_view = 1;
    for (const aa::Settings& settings : {half, xess_unasked, fsr, viewed}) CHECK("B19", run(settings).first != 0 && sharpened.empty());
    aa::InstallSharpener(nullptr);
    generation.format = DXGI_FORMAT_UNKNOWN;
    generation.vertex_code = {};
    generation.objects = {};
    cold();
  }

  // B20.
  {
    // t00's light: greys and colours of 1e-3 to 16, inside BT.709.
    std::vector<HALF> texels(size_t{W} * H * 4);
    for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
      const float grey = 1e-3f * std::exp2(float(texel % 256) * 14.f / 256.f);
      const bool coloured = (texel / W) % 2 != 0;
      for (size_t channel = 0; channel < 3; ++channel) texels[(texel * 4) + channel] = XMConvertFloatToHalf(coloured ? grey * (0.4f + (0.3f * float(channel))) : grey);
      texels[(texel * 4) + 3] = XMConvertFloatToHalf(1.f);
    }
    const auto light = [&](UINT x, UINT y, UINT channel) { return XMConvertHalfToFloat(texels[(((size_t{y} * W) + x) * 4) + channel]); };
    constexpr std::array<std::array<float, 3>, 3> BT2020 = {{{0.6274040f, 0.3292820f, 0.0433136f}, {0.0690970f, 0.9195400f, 0.0113612f}, {0.0163916f, 0.0880132f, 0.8955950f}}};
    constexpr std::array<std::array<float, 3>, 3> BT709 = {{{1.6604910f, -0.5876411f, -0.0728499f}, {-0.1245505f, 1.1328999f, -0.0083494f}, {-0.0181508f, -0.1005789f, 1.1187297f}}};
    answer = Result::INPUT;
    for (const bool hdr : {true, false}) {
      for (const bool root : {false, true}) {
        for (const auto& [preset, reconstruct] : {std::pair{11u, false}, std::pair{12u, false}, std::pair{13u, false}, std::pair{0u, false}, std::pair{12u, true}}) {
          aa::Settings settings = native;
          settings.dlaa_preset = preset;
          settings.ray_reconstruction = reconstruct;
          settings.before_tone_map = false;
          settings.tone_mapped_root = root;
          settings.linear_frame = hdr;
          settings.frame_gamma = 2.2f;
          cold();
          answer = Result::INPUT;
          for (int index = 0; index < 4; ++index) {
            present(settings);
            sun_draw();
            if (reconstruct) runtime.objects.guides_frame = runtime.frame;  // its guides, of no matter here
            context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
            context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
            aa::OnTonemapDrawn(&commands);
          }
          const bool ran = !evaluations.empty() && runtime.upscaled_frame == runtime.frame && evaluations.back().ray_reconstruction == reconstruct;
          CHECK("B20", ran);
          if (!ran) continue;
          const bool k = !reconstruct && (preset == 11u || preset == 0u);  // Default at 100 %: K
          float power = 1.f;
          if (root) power = hdr ? (reconstruct ? 1.1f : (k ? 1.f : 0.5f)) : (k ? 2.2f : 1.1f);
          const Picture input = {Read(bridge.color.texture.Get(), 8)};
          const Picture result = {Read(output.texture.Get(), 8)};
          float input_steps = 0.f;
          float output_steps = 0.f;
          for (UINT y = 0; y < 2; ++y) {
            for (UINT x = 0; x < 256; ++x) {
              if (y == 1 && power != 1.f) continue;  // the root's matrix takes the decoded colour: greys tell the power
              for (UINT channel = 0; channel < 3; ++channel) {
                float expected = 0.f;
                float back = 0.f;  // of the input as R16F stored it: its step grows by the matrix, up to 2.3 times
                for (UINT from = 0; from < 3; ++from) {
                  expected += BT2020[channel][from] * light(x, y, from);
                  back += BT709[channel][from] * input.At(x, y, from);
                }
                expected = std::pow(expected, power);
                input_steps = std::max(input_steps, std::abs(input.At(x, y, channel) - expected) / HalfStep(expected));
                output_steps = std::max(output_steps, std::abs(result.At(x, y, channel) - back) / HalfStep(back));
              }
            }
          }
          if (input_steps > (root ? 3.f : 2.f) || (!root && output_steps > 2.f)) {
            std::printf("  B20: %s, preset %u%s, %s: the input %.2f steps from t00 ^ %.1f, the output %.2f from its light in BT.709\n", hdr ? "HDR" : "SDR", preset,
                        reconstruct ? " with Ray Reconstruction" : "", root ? "Square Root" : "Linear", input_steps, power, output_steps);
          }
          CHECK("B20", input_steps <= (root ? 3.f : 2.f) && (root || output_steps <= 2.f));
        }
      }
    }
    answer = Result::VALUE;
    cold();
  }

  // B18.
  {
    using aa::internal::TaaConstants;
    constexpr UINT WIDTH = 1920;
    constexpr UINT HEIGHT = 1080;
    // Near and far: a recording's of Attila, and a near plane ten times closer (the more the inverse's w row cancels).
    constexpr std::array<std::array<float, 2>, 2> PROJECTIONS = {{{1.f, 13008.5f}, {0.1f, 100000.f}}};
    const auto compute_texture = [&](DXGI_FORMAT format, ComPtr<ID3D11UnorderedAccessView>* uav) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
      ComPtr<ID3D11Texture2D> texture;
      if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) {
        device->CreateUnorderedAccessView(texture.Get(), nullptr, uav->GetAddressOf());
      }
      return texture;
    };
    ComPtr<ID3D11UnorderedAccessView> prepared_uav;
    ComPtr<ID3D11UnorderedAccessView> resolved_uav;
    const auto prepared = compute_texture(DXGI_FORMAT_R32G32_FLOAT, &prepared_uav);
    const auto resolved = compute_texture(DXGI_FORMAT_R32G32B32A32_FLOAT, &resolved_uav);
    ComPtr<ID3D11ComputeShader> prepare;
    device->CreateComputeShader(__aa_dlaa_prepare.data(), __aa_dlaa_prepare.size(), nullptr, prepare.GetAddressOf());
    // The resolve: its motion (in pixels to where its nearest texel was, as the prepare's) and that texel, then no more.
    ComPtr<ID3D11ComputeShader> resolve;
    {
      const std::string path = (std::filesystem::path(__FILE__).parent_path() / "../../src/games/twattila/aa_taa_resolve.cs_5_0.hlsl").string();
      std::ifstream file(path, std::ios::binary);
      std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      constexpr std::string_view MOTION = "if (before.w > 0.f) motion = (now.xy / now.w - before.xy / before.w) * float2(0.5f, -0.5f);";
      const size_t at = text.find(MOTION);
      CHECK("B18", at != std::string::npos);
      if (at != std::string::npos) {
        text.insert(at + MOTION.size(), "\n  t_rw_result[pixel] = float4((before.w > 0.f) ? -motion * g_aa_metrics.zw : 0.f, float2(nearest));\n  return;\n");
      }
      ComPtr<ID3DBlob> code;
      ComPtr<ID3DBlob> errors;
      D3DCompile(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                 code.GetAddressOf(), errors.GetAddressOf());
      if (code) {
        device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, resolve.GetAddressOf());
      } else if (errors) {
        std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
      }
    }
    // The surfaces' depths, as the game's float32 depth could hold them: the left half 3 to 30 m away, the right half 30 m
    // to 2 km and a sky every 97th texel.
    std::vector<float> depths(size_t{WIDTH} * HEIGHT);
    ComPtr<ID3D11ShaderResourceView> depths_view;
    const auto make_depths = [&](const std::array<float, 2>& near_far) {
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const uint32_t texel = (y * WIDTH) + x;
          const double random = ((texel * 2654435761u) >> 8) / double(1u << 24);
          const double metres = ((x < WIDTH / 2) ? 3. * std::pow(10., random) : 30. * std::pow(2000. / 30., random));
          const bool sky = (x >= WIDTH / 2) && texel % 97 == 0;
          depths[texel] = (sky ? 1.f : static_cast<float>(double(near_far[1]) / (double(near_far[1]) - near_far[0]) * (1. - (near_far[0] / metres))));
        }
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = depths.data(), .SysMemPitch = WIDTH * 4};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, &data, texture.GetAddressOf());
      if (texture) device->CreateShaderResourceView(texture.Get(), nullptr, depths_view.ReleaseAndGetAddressOf());
      CHECK("B18", texture && depths_view);
    };
    const auto constants_of = [&](const auto& values) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = &values};
      ComPtr<ID3D11Buffer> buffer;
      device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
      return buffer;
    };
    const auto metrics = constants_of(aa::internal::ShaderSettings{.metrics = {1.f / float(WIDTH), 1.f / float(HEIGHT), float(WIDTH), float(HEIGHT)}});
    CHECK("B18", prepared_uav && resolved_uav && prepare && resolve && metrics);

    // Both readers' motion with `constants`: (motion, the texel it is of) a texel, the prepare's then the resolve's.
    const auto motions = [&](const TaaConstants& constants) {
      const std::array<ID3D11Buffer*, 2> buffers = {metrics.Get(), nullptr};
      const auto cameras = constants_of(constants);
      context->CSSetConstantBuffers(0, 1, buffers.data());
      context->CSSetConstantBuffers(1, 1, cameras.GetAddressOf());
      constexpr std::array<ID3D11ShaderResourceView*, 7> NO_VIEWS = {};
      constexpr std::array<ID3D11UnorderedAccessView*, 4> NO_UAVS = {};
      const auto pass = [&](ID3D11ComputeShader* shader, UINT depth_slot, UINT slot, ID3D11UnorderedAccessView* uav) {
        context->CSSetShaderResources(0, 7, NO_VIEWS.data());
        context->CSSetUnorderedAccessViews(0, 4, NO_UAVS.data(), nullptr);
        context->CSSetShader(shader, nullptr, 0);
        context->CSSetShaderResources(depth_slot, 1, depths_view.GetAddressOf());
        context->CSSetUnorderedAccessViews(slot, 1, &uav, nullptr);
        context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
        context->CSSetUnorderedAccessViews(0, 4, NO_UAVS.data(), nullptr);
        context->CSSetShaderResources(0, 7, NO_VIEWS.data());
      };
      pass(prepare.Get(), 1, 2, prepared_uav.Get());
      pass(resolve.Get(), 2, 0, resolved_uav.Get());
      std::vector<std::array<float, 4>> results(depths.size() * 2);
      const std::vector<uint8_t> prepares = Read(prepared.Get(), 8);
      const std::vector<uint8_t> resolves = Read(resolved.Get(), 16);
      for (size_t texel = 0; texel < depths.size(); ++texel) {
        std::memcpy(results[texel].data(), prepares.data() + (texel * 8), 8);
        results[texel][2] = static_cast<float>(texel % WIDTH);
        results[texel][3] = static_cast<float>(texel / WIDTH);
      }
      std::memcpy(results.data() + depths.size(), resolves.data(), resolves.size());
      return results;
    };
    const auto all_zero = [](const std::vector<std::array<float, 4>>& results) {
      return std::ranges::all_of(results, [](const auto& result) { return result[0] == 0.f && result[1] == 0.f; });
    };
    struct Misses {
      size_t pixels = 0;
      size_t above = 0;  // 1e-2 pixels
      double worst = 0.;
      double sum = 0.;
      double Share() const { return double(above) / double(std::max<size_t>(pixels, 1)); }
      double Mean() const { return sum / double(std::max<size_t>(pixels, 1)); }
    };
    // The rows in doubles: a texel's place from the camera as drawn (the sky: its direction, TW_AA_SKY_AT_INFINITY), then in both frames'.
    const auto truth_of = [&](const std::array<double, 16>& inverse, const std::array<float, 16>& now, const std::array<float, 16>& before) {
      std::vector<std::array<double, 2>> truth(depths.size());
      const auto transform = [](const auto& rows, const std::array<double, 4>& place) {
        std::array<double, 4> clip = {};
        for (size_t row = 0; row < 4; ++row) {
          for (size_t column = 0; column < 4; ++column) clip[row] += double(rows[(row * 4) + column]) * place[column];
        }
        return clip;
      };
      for (size_t texel = 0; texel < depths.size(); ++texel) {
        const double x = ((double(texel % WIDTH) + 0.5) / WIDTH * 2.) - 1.;
        const double y = 1. - ((double(texel / WIDTH) + 0.5) / HEIGHT * 2.);
        std::array<double, 4> world = transform(inverse, {x, y, double(depths[texel]), 1.});
        const double w = world[3];
        for (double& axis : world) axis /= w;
        if (depths[texel] == 1.f) {
          const auto close = transform(inverse, {x, y, 0., 1.});
          for (size_t axis = 0; axis < 3; ++axis) world[axis] -= close[axis] / close[3];
          world[3] = 0.;
        }
        const auto here = transform(now, world);
        const auto there = transform(before, world);
        if (there[3] > 0.) {
          truth[texel] = {((there[0] / there[3]) - (here[0] / here[3])) * 0.5 * WIDTH, ((there[1] / there[3]) - (here[1] / here[3])) * -0.5 * HEIGHT};
        }
      }
      return truth;
    };

    struct Path {
      const char* name;
      float metres;   // a frame
      float radians;  // a frame
    };
    constexpr std::array<Path, 4> PATHS = {{{"still", 0.f, 0.f}, {"moving", 0.17f, 0.f}, {"turning", 0.f, 0.005f}, {"both, fast", 1.5f, 0.03f}}};
    constexpr std::array<const char*, 2> SURFACES = {"3 to 30 m", "30 m to 2 km"};
    constexpr int FRAMES = 4;  // of a path: the first a cut from the last one, or a gap
    cold();
    context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 0.9991f, 0);
    const auto look_from = [&](const std::array<float, 2>& near_far, float metres, const Path& path, int frame) {
      // Attila's battles lie this way from the origin (a recording's eye: -812.8, 92.4, 424.2).
      const float way = path.metres * float(frame);
      const float yaw = 0.7f + (path.radians * float(frame));
      return camera_registers({(-0.8818f * metres) + (0.8f * way), (0.1002f * metres) + (0.1f * way), (0.4602f * metres) + (0.59f * way)},
                              {std::sin(yaw), -0.25f, std::cos(yaw)}, near_far, float(W), float(H));
    };
    // The sizes the upscaler asks for, first.
    for (int index = 0; index < 4; ++index) {
      auto registers = look_from(PROJECTIONS[0], 0.f, PATHS[0], 0);
      camera_frame(half, &registers, [] {});
    }
    CHECK("B18", runtime.render_width == WIDTH && runtime.render_height == HEIGHT && runtime.upscaled_frame == runtime.frame);
    for (const auto& near_far : PROJECTIONS) {
      make_depths(near_far);
      for (const float metres : {0.f, 300.f, 1000.f}) {
        for (const Path& path : PATHS) {
          std::array<std::array<Misses, 2>, 2> misses = {};  // ours and the game's matrices, by surface
          bool still = true;
          for (int index = 0; index < FRAMES; ++index) {
            auto registers = look_from(near_far, metres, path, index);
            if (index == 0 && path.metres == 0.f) runtime.applied_frame = UINT64_MAX;  // a gap: the history's first frame
            bool written = false;
            TaaConstants early = {};
            camera_frame(half, &registers, [&] {
              if (index == 0 && path.metres != 0.f) twattila::camera_cut::frame_cut.store(true);
              const std::unique_lock lock(runtime.mutex);
              written = aa::internal::WriteMotion(context.Get(), depth.Get(), bridge.motion.uav.Get());
              early = BufferValue<TaaConstants>(runtime.objects.taa_constants.Get());
            });
            const auto ours = BufferValue<TaaConstants>(runtime.objects.taa_constants.Get());
            CHECK("B18", runtime.upscaled_frame == runtime.frame && (runtime.jitter[0] != 0.f || runtime.jitter[1] != 0.f));
            if (index == 0) {
              CHECK("B18", ours.reset == 1.f && ours.cameras.previous_view_projection == ours.cameras.view_projection);
              TaaConstants kept = ours;
              kept.reset = 0.f;  // the cameras alone: the shader's own zero off
              CHECK("B18", all_zero(motions(ours)) && all_zero(motions(kept)));
              continue;
            }
            CHECK("B18", ours.reset == 0.f && written && std::memcmp(&early.cameras, &ours.cameras, sizeof(ours.cameras)) == 0);
            TaaConstants game = ours;
            game.cameras = {.view_projection = runtime.camera.view_projection,
                            .inverse_view_projection = runtime.camera.inverse_view_projection,
                            .previous_view_projection = runtime.previous_camera.view_projection};
            std::array<double, 16> drawn;
            std::copy_n(registers.begin() + (aa::internal::VIEW_PROJECTION * 4), 16, drawn.begin());
            const auto inverse = aa::internal::Inverse(std::span<const double, 16>(drawn));
            CHECK("B18", inverse.has_value());
            if (!inverse) continue;
            const auto truth = truth_of(*inverse, game.cameras.view_projection, game.cameras.previous_view_projection);
            const std::array<std::vector<std::array<float, 4>>, 2> results = {motions(ours), motions(game)};
            still = still && all_zero(results[0]);
            for (size_t arm = 0; arm < results.size(); ++arm) {
              for (const auto& [x, y, texel_x, texel_y] : results[arm]) {
                const auto& exact = truth[(size_t(texel_y) * WIDTH) + size_t(texel_x)];
                const double error = std::max(std::abs(double(x) - exact[0]), std::abs(double(y) - exact[1]));
                Misses& miss = misses[arm][(texel_x < WIDTH / 2) ? 0 : 1];
                ++miss.pixels;
                // Not a number: above every bar.
                if (!(error <= 1e-2)) ++miss.above;
                miss.worst = std::max(miss.worst, std::isnan(error) ? std::numeric_limits<double>::max() : error);
                miss.sum += error;
              }
            }
          }
          for (size_t surface = 0; surface < SURFACES.size(); ++surface) {
            const Misses& ours = misses[0][surface];
            const Misses& game = misses[1][surface];
            std::printf("  B18: near %.1f m, %4.0f m from the origin, %-10s, %-12s: above 1e-2 px %.4f %% (bar 0.1), the worst %.5f px (bar 0.1), the mean %.2e; "
                        "the game's matrices %.4f %%, %.5f, %.2e\n",
                        near_far[0], metres, path.name, SURFACES[surface], ours.Share() * 100., ours.worst, ours.Mean(), game.Share() * 100., game.worst, game.Mean());
            CHECK("B18", ours.pixels != 0 && ours.Share() <= 0.001 && ours.worst <= 0.1);
            CHECK("B18", ours.Mean() <= game.Mean() + 1e-5 && ours.worst <= game.worst + 1e-3);
            if (path.metres == 0.f && path.radians == 0.f) {
              CHECK("B18", still);
            } else if (metres == 1000.f && surface == 0 && (path.radians != 0.f || near_far[0] < 1.f)) {
              // Not straight on with Attila's near plane: the game's matrices sit on the bar there, 0 to 2.3 % by the jitter's phase, at
              // or under it in 18 of its 32. Straight on has its control with the closer plane (58 % and more).
              CHECK("B18 CONTROL", game.Share() > 0.001);
            }
          }
        }
      }
    }
    // An eye that is not a number.
    for (int index = 0; index < 2; ++index) {
      auto registers = look_from(PROJECTIONS[0], 1000.f, PATHS[1], index);
      registers[0] = std::numeric_limits<float>::quiet_NaN();
      camera_frame(half, &registers, [] {});
    }
    const auto kept = BufferValue<TaaConstants>(runtime.objects.taa_constants.Get()).cameras;
    CHECK("B18", kept.view_projection == runtime.camera.view_projection && kept.inverse_view_projection == runtime.camera.inverse_view_projection
                     && std::ranges::all_of(kept.inverse_view_projection, [](float element) { return std::isfinite(element); }));
    cold();
  }

  // R1.
  {
    namespace reflex = twattila::reflex::internal;
    const reshade::api::resource buffer = {reinterpret_cast<uint64_t>(camera.Get())};
    const auto* viewport = reinterpret_cast<const reshade::api::viewport*>(&FULL);
    const auto started_by = [&](auto&& call) {
      markers.clear();
      reflex::submission_waits.store(true);
      call();
      const bool started = markers == std::vector<uint32_t>{reflex::SIMULATION_END, reflex::RENDERSUBMIT_START};
      reflex::OnBindRenderTargets(&commands, 0, nullptr, {0});
      return started && markers.size() == 2;
    };
    {
      const std::unique_lock lock(reflex::state.mutex);
      reflex::state.marking = true;
      reflex::state.running = true;
      reflex::state.set_latency_marker = NoteMarker;
      reflex::state.device = device;
    }
    CHECK("R1", started_by([&] { aa::internal::OnMapBufferRegion(&mock_device, buffer, 0, UINT64_MAX, reshade::api::map_access::write_discard, nullptr); }));
    CHECK("R1", started_by([&] { aa::internal::OnUpdateBufferRegion(&mock_device, nullptr, buffer, 0, UINT64_MAX); }));
    CHECK("R1", started_by([&] { aa::internal::OnCopyResource(&commands, {1}, {2}); }));
    namespace motion = twattila::object_motion::internal;
    CHECK("R1", started_by([&] { motion::OnMapTextureRegion(&mock_device, {1}, 0, nullptr, reshade::api::map_access::write_discard, nullptr); }));
    CHECK("R1", started_by([&] { motion::OnUpdateTextureRegion(&mock_device, {}, {1}, 0, nullptr); }));
    CHECK("R1", started_by([&] { aa::internal::OnBindViewports(&commands, 0, 1, viewport); }));
    CHECK("R1", started_by([&] { reflex::OnBindRenderTargets(&commands, 0, nullptr, {0}); }));
    CHECK("R1", !started_by([&] { aa::internal::OnMapBufferRegion(&other_device, buffer, 0, UINT64_MAX, reshade::api::map_access::write_discard, nullptr); }));
    const std::unique_lock lock(reflex::state.mutex);
    reflex::state.marking = false;
    reflex::state.running = false;
    reflex::state.set_latency_marker = nullptr;
    reflex::state.device.Reset();
  }

  // B15e (R-2647, reviewer b): what the menus tell the helper is what the settings' set opens; B15f: no object motion before a set.
  {
    cold();
    const uint32_t vendor = bridge_ns::gpu_vendor.exchange(0x10DE);
    aa::Settings told = half;
    told.warm_ahead = true;
    told.object_motion = true;
    present(told);
    CHECK("B15f", !twattila::object_motion::Active());
    told.object_motion = false;
    struct Case { const char* name; uint32_t wanted; void (*change)(aa::Settings*); };
    constexpr uint32_t D = bridge_ns::WARM_DLSS, R = bridge_ns::WARM_RECONSTRUCTION, T = bridge_ns::WARM_RAY_TRACING, G = bridge_ns::WARM_FRAME_GENERATION;
    const Case cases[] = {
        {"DLSS", D | R, [](aa::Settings*) {}},
        {"DLAA", D | R, [](aa::Settings* s) { s->render_scale = 1.f; s->dlss_mode = bridge_ns::RENDER_SIZES_DLAA; }},
        {"Ray Reconstruction", D | R, [](aa::Settings* s) { s->ray_reconstruction = true; }},
        {"DLSS beside path tracing", D | R | T, [](aa::Settings* s) { s->ray_tracing = true; s->ray_traced_guides = true; }},
        {"DLSS, the guides at the trace point", D | R | T, [](aa::Settings* s) { s->ray_tracing = true; s->trace_guides = true; }},
        {"Ray Reconstruction with the rays", D | R | T, [](aa::Settings* s) { s->ray_reconstruction = true; s->ray_tracing = true; }},
        {"FSR", 0u, [](aa::Settings* s) { s->method = aa::Method::FSR; }},
        {"XeSS with the rays", T, [](aa::Settings* s) { s->method = aa::Method::XESS; s->ray_tracing = true; s->trace_guides = true; }},
        {"DLSS and frame generation, Auto", D | R | G, [](aa::Settings* s) { s->frame_generation = 2; s->frame_backend = bridge_ns::FG_BACKEND_AUTO; }},
        {"FSR and FSR's frame generation", 0u, [](aa::Settings* s) { s->method = aa::Method::FSR; s->frame_generation = 2; s->frame_backend = bridge_ns::FG_BACKEND_FSR; }},
        {"TAA with the rays", 0u, [](aa::Settings* s) { s->method = aa::Method::TAA; s->ray_tracing = true; }},
        {"Off", 0u, [](aa::Settings* s) { s->method = aa::Method::OFF; }},
    };
    for (const Case& one : cases) {
      aa::Settings settings = told;
      one.change(&settings);
      present(settings);
      const uint32_t serial = shared.warm_serial;
      present(settings);
      if (shared.warm_features != one.wanted) std::printf("  B15e %s: told %u, wanted %u\n", one.name, shared.warm_features, one.wanted);
      CHECK("B15e", shared.warm_features == one.wanted && shared.warm_serial == serial);
      CHECK("B15e", one.wanted == 0 || (shared.warm_output_width == W && shared.warm_output_height == H));
    }
    present(half);
    bridge_ns::gpu_vendor.store(vendor);
    cold();
  }

  // B12c (last: its frames would move the jitter's phase of B18). Frame generation on, as in B16.
  {
    static std::array<float, 64> injection = {};
    auto& generation = twattila::frame_generation::internal::state;
    generation.vertex_code = __swap_chain_proxy_vertex_shader_dx11;
    generation.pixel_code = __swap_chain_proxy_pixel_shader_dx11;
    generation.hdr10_pixel_code = __fg_hdr10;
    generation.injection = injection.data();
    generation.injection_bytes = sizeof(injection);
    generation.format = DXGI_FORMAT_R10G10B10A2_UNORM;
    cold();
    aa::Settings settings = half;
    settings.frame_generation = 2;
    for (int index = 0; index < 6; ++index) frame(settings, scene);
    const std::array<float, 3> place = main_camera.position;
    struct Reset { bool upscaler; bool generated; };
    const auto next = [&](float x, bool told) {
      main_camera.position[0] = x;
      present(settings);
      // As the plug-in's callback does it, in the game's code before the frame's draws.
      if (told) twattila::camera_cut::NoteEngineCut(GetCurrentThreadId());
      const size_t before = evaluations.size();
      sun_draw();
      game_viewport(FULL);
      read(LUMA, scene.srv.Get(), downsample.rtv.Get());
      read(T00, scene.srv.Get(), output.rtv.Get());
      aa::OnTonemapDrawn(&commands);
      CHECK("B12c", evaluations.size() == before + 1 && generation.kept);
      return Reset{evaluations.back().reset, generation.inputs.reset};
    };
    const auto none = [](const Reset& reset) { return !reset.upscaler && !reset.generated; };
    const auto both = [](const Reset& reset) { return reset.upscaler && reset.generated; };
    CHECK("B12c", none(next(0.f, false)));
    CHECK("B12c", both(next(5.f, true)));
    CHECK("B12c", twattila::camera_cut::untold_cut.load());
    CHECK("B12c", none(next(5.f, false)));
    CHECK("B12c", none(next(10.f, false)));
    CHECK("B12c", none(next(10.f, true)));
    CHECK("B12c", none(next(10.f, false)));
    CHECK("B12c", both(next(500.f, false)));  // the limit as before
    CHECK("B12c", none(next(500.f, false)));
    main_camera.position = place;
    generation.format = DXGI_FORMAT_UNKNOWN;
    generation.vertex_code = {};
    generation.objects = {};
    cold();
  }

  // After B18 too, for the same reason.
  limit_bars();

  // B28.
  {
    cold();
    for (int index = 0; index < 4; ++index) frame(half, scene);
    const auto interface_draw = [&] {
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &commands, .arguments = {.vertex_count = 6, .instance_count = 1}};
      aa::internal::OnInterfaceDraw(command);
    };
    present(half);
    game_viewport(FULL);
    runtime.uploads.back().frame = runtime.frame;
    interface_draw();
    CHECK("B28", Covers(BoundViewport(), W / 2, H / 2) && aa::internal::scaling.load());
    runtime.uploads.clear();
    interface_draw();
    CHECK("B28", Covers(BoundViewport(), W, H) && !aa::internal::scaling.load());
    cold();
  }

  // B29. The lock is only tried: with a fault the row fails, it does not stand for ever.
  {
    namespace share = twattila::view_share;
    struct Gone {
      bool in_call = false;
      bool told_in_call = false;
      bool lock_free = false;
    };
    constexpr std::string_view TEXT = "float4 main() : SV_Target { return 1.f; }";
    ComPtr<ID3DBlob> code;
    D3DCompile(TEXT.data(), TEXT.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, code.GetAddressOf(), nullptr);
    ComPtr<ID3D11Multithread> threads;
    context.As(&threads);
    static Gone gone;  // outlives every shader here
    const auto destroyed_in = [&](const auto& call) {
      gone = {};
      ComPtr<ID3D11PixelShader> shader;
      device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf());
      ComPtr<ID3DDestructionNotifier> notifier;
      shader.As(&notifier);
      UINT id = 0;
      notifier->RegisterDestructionCallback([](void*) {
        gone.told_in_call = gone.in_call;
        gone.lock_free = share::internal::runtime.mutex.try_lock();
        if (gone.lock_free) share::internal::runtime.mutex.unlock();
      }, nullptr, &id);
      notifier.Reset();
      // Bound once: its last release puts it off to a later call on the context, the next one after SetMultithreadProtected (ReShade: twice a present).
      context->PSSetShader(shader.Get(), nullptr, 0);
      context->PSSetShader(nullptr, nullptr, 0);
      shader.Reset();
      threads->SetMultithreadProtected(threads->SetMultithreadProtected(TRUE));
      gone.in_call = true;
      call();
      gone.in_call = false;
      context->Flush();
      return gone;
    };
    share::internal::Bind(context.Get(), {1.f, 1.f, 1.f, 1.f}, reshade::api::pipeline_stage::pixel_shader);
    const Gone at_draw = destroyed_in([&] { share::internal::Bind(context.Get(), {0.25f, 0.5f, 0.75f, 1.f}, reshade::api::pipeline_stage::pixel_shader); });
    const Gone at_present = destroyed_in([&] { share::Update(context.Get(), false, {W, H}, {W, H}); });
    for (const Gone& seen : {at_draw, at_present}) {
      CHECK("B29", seen.told_in_call);  // else nothing was asked here: Direct3D destroyed it at another call
      CHECK("B29", seen.lock_free);
    }
  }

  // B24, B25 and B26: DLSS after the tone mapper, whose output is `lit`.
  aa::Settings after = half;
  after.before_tone_map = false;
  const auto after_frame = [&](const aa::Settings& settings, ID3D11RenderTargetView* lit, auto&& draw) {
    present(settings);
    sun_draw();
    game_viewport(FULL);
    draw();
    context->OMSetRenderTargets(1, &lit, nullptr);
    aa::OnTonemapDrawn(&commands);
  };
  const auto lit_draw = [&] { Clear(output, SCENE); };
  {
    cold();
    for (int index = 0; index < 4; ++index) after_frame(after, output.rtv.Get(), lit_draw);
    CHECK("B24", !evaluations.empty() && evaluations.back().width == W / 2 && evaluations.back().height == H / 2);
    CHECK("B25", runtime.upscaled_frame == runtime.frame && !runtime.objects.color);
    // The corner's light rises evenly, 9 beside it: what a stretch reads at a place is the light there.
    const auto light = [](float x, float y) { return 1.f + (x / 4096.f) + (y / 8192.f); };
    std::vector<HALF> texels(size_t{W} * H * 4, XMConvertFloatToHalf(9.f));
    std::array<float, 2> jitter = {};
    answer = Result::NONE;
    after_frame(after, output.rtv.Get(), [&] {
      jitter = {runtime.jitter[0], -runtime.jitter[1]};
      for (UINT y = 0; y < H / 2; ++y) {
        for (UINT x = 0; x < W / 2; ++x) std::fill_n(&texels[(size_t{y} * W + x) * 4], 4, XMConvertFloatToHalf(light(float(x) + 0.5f, float(y) + 0.5f)));
      }
      context->UpdateSubresource(output.texture.Get(), 0, nullptr, texels.data(), W * 8, 0);
      CHECK("B24", runtime.render_width == W / 2 && Covers(BoundViewport(), W / 2, H / 2));
    });
    const Picture picture = {Read(output.texture.Get(), 8)};
    float worst = 0.f;
    for (UINT y = 3; y < H; y += 97) {
      for (UINT x = 5; x < W; x += 61) {
        const float truth = light(std::clamp(((float(x) + 0.5f) * 0.5f) + jitter[0], 0.5f, (float(W) * 0.5f) - 0.5f),
                                  std::clamp(((float(y) + 0.5f) * 0.5f) + jitter[1], 0.5f, (float(H) * 0.5f) - 0.5f));
        worst = std::max(worst, std::abs(picture.At(x, y, 1) - truth) / HalfStep(truth));
      }
    }
    std::printf("  B24: jitter %.3f %.3f: the stretch after the tone mapper is at worst %.2f half-float steps off (bar 2)\n", jitter[0], jitter[1], worst);
    ComPtr<ID3D11RenderTargetView> bound;
    context->OMGetRenderTargets(1, bound.GetAddressOf(), nullptr);
    CHECK("B24", worst <= 2.f && bound == output.rtv && Covers(BoundViewport(), W, H) && runtime.upscaled_frame != runtime.frame);
    present(after);
    CHECK("B24", runtime.render_width == W && runtime.render_height == H && !aa::internal::scaling.load());
  }

  // B25: a frame without a view.
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Target viewless;
    device->CreateTexture2D(&desc, nullptr, viewless.texture.GetAddressOf());
    device->CreateRenderTargetView(viewless.texture.Get(), nullptr, viewless.rtv.GetAddressOf());
    aa::Settings whole = after;
    whole.render_scale = 1.f;
    whole.dlss_mode = bridge_ns::RENDER_SIZES_DLAA;
    cold();
    answer = Result::INPUT;
    for (int index = 0; index < 4; ++index) after_frame(whole, viewless.rtv.Get(), [&] { Clear(viewless, SCENE); });
    const Picture picture = {Read(viewless.texture.Get(), 8)};
    CHECK("B25", runtime.upscaled_frame == runtime.frame && runtime.objects.color && runtime.objects.color_srv);
    CHECK("B25", std::abs(picture.At(W - 1, H - 1, 0) - SCENE) <= 0.01f && std::abs(picture.At(9, 7, 2) - SCENE) <= 0.01f);
    cold();
  }

  // B26: no texture is 20000 wide.
  {
    const size_t logged = log_lines.size();
    const auto refusals = [&] { return logged_since(logged, "could not create its textures"); };
    const auto prepare = [&](UINT width, UINT height) { return aa::internal::PrepareSize(device.Get(), width, height, aa::Method::DLAA); };
    CHECK("B26", !prepare(20000, 100) && !prepare(20000, 100) && refusals() == 1 && !runtime.objects.result && runtime.objects.again.failures == 1);
    CHECK("B26", !prepare(20000, 200) && refusals() == 2);
    runtime.objects.again.at = runtime.frame;
    CHECK("B26", !prepare(20000, 200) && runtime.objects.again.failures == 2 && refusals() == 2);  // said once
    CHECK("B26", prepare(W, H) && runtime.objects.result);
    for (int index = 0; index < 4; ++index) after_frame(after, output.rtv.Get(), lit_draw);
    after_frame(after, output.rtv.Get(), [&] {
      CHECK("B26", Covers(BoundViewport(), W / 2, H / 2));
      aa::internal::ReleaseStorage();
      runtime.objects.width = W;
      runtime.objects.height = H;
      runtime.objects.method = aa::Method::DLAA;
      runtime.objects.again = {.at = UINT64_MAX, .failures = 1};
    });
    CHECK("B26", !runtime.objects.result && Covers(BoundViewport(), W, H));
    runtime.objects.again = {};
    cold();
  }

  // B27.
  {
    for (int index = 0; index < 4; ++index) frame(half, scene);
    ComPtr<ID3D11Device> second;
    D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, second.GetAddressOf(), nullptr, nullptr);
    mock_device.native = second;
    const auto hold = [&] {
      runtime.scene_depth = depth;
      runtime.guides_gbuffer[0] = scene.srv;
      aa::internal::kept_depth.store(1);
      aa::internal::depth_copy.store(1);
      runtime.uploads.clear();
      runtime.uploads.push_back({.buffer = camera.Get(), .camera = main_camera});
      aa::OnDestroyDevice(&mock_device);
    };
    hold();
    CHECK("B27", second && runtime.objects.device == device && runtime.scene_depth && runtime.guides_gbuffer[0] && aa::internal::kept_depth.load() == 1);
    runtime.objects = {};
    hold();
    CHECK("B27", !runtime.scene_depth && !runtime.guides_gbuffer[0] && aa::internal::kept_depth.load() == 0 && aa::internal::depth_copy.load() == 0
                     && runtime.uploads.empty());
    CHECK("B27", bridge.width == W && bridge.color.texture);
    mock_device.native = device;
    cold();
  }

  return finish();
}
#endif  // TW_FRAME_LIGHT
