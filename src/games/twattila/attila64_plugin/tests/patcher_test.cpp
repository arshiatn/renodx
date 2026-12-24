/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The plugin's unit test on a fake game image at the game's addresses (no game file needed): identity, the site checks
// and their refusals, the loader's hook and the re-check, the stack-check rule, the hook bodies on synthetic game
// functions at the real sites (this file's copy of hooks.hpp and the built DLL's own) with the add-on's callbacks,
// the scale rows at neutral and active (the grass and campaign tree rows on a fake scrub), and one live battle-core
// reserve on this process's own CPU sets, the callback drain, the patch kind and its way back, and the built DLL's
// init with each refusal, with the RenderCore key and with the ShadowMapSize key (copies of the DLL under dll_cases\,
// a ReShade.ini next to this exe for the ini keys), and the text a batch tool looks for in the DLL file.
// patcher_test.exe <renodx_attila64.dll>; exit code = failures.

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "../patcher.hpp"
#include "../tweaks.hpp"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;

inline constexpr uintptr_t PACK_RECORD = 0x610000;  // the synthetic pack stores its 8 arguments here and counts
inline constexpr uintptr_t DRAW_RECORD = 0x630000;  // the synthetic draw stores its 3 arguments here and counts
inline constexpr uintptr_t RULE_SITE = 0x640000;
inline constexpr uintptr_t STEP_RECORD = 0x650000;  // the synthetic step stores what its task holds here and counts
inline constexpr uint64_t STEP_RESULT = 0x5eed0000c0de;
inline constexpr uintptr_t UNIT_LOD_RECORD = 0x660000;   // the synthetic unit LOD function's record and its 18 floats
inline constexpr uintptr_t MODEL_LOD_RECORD = 0x670000;  // the synthetic model LOD pick's record
inline constexpr uintptr_t CALLER_THUNKS = 0x680000;     // callers with known return addresses (WriteCaller)
inline constexpr uintptr_t CALLER_SAVED = 0x690000;      // the six callee-saved registers after a caller's call
inline constexpr uintptr_t GRASS_UPDATE_RECORD = 0x6a0000;   // the four synthetic grass and campaign tree functions'
inline constexpr uintptr_t GRASS_DRAW_RECORD = 0x6b0000;     // records
inline constexpr uintptr_t GRASS_CELL_RECORD = 0x6c0000;
inline constexpr uintptr_t CAMPAIGN_TREE_RECORD = 0x6d0000;
inline constexpr uintptr_t SPRITE_BED = 0x6e0000;  // the sprite site's test bed (fake_loader.hpp WriteMidBed)
inline constexpr uintptr_t PAIRS_RECORD = 0x6f0000;  // the synthetic pair resolver's record
inline constexpr uintptr_t CONTACT_RECORD = 0x6f0010;  // the synthetic contact pass's, a PairsRecord too
// What a caller loads into rbx, rbp, r12, r13, r14 and r15 before its call.
inline constexpr std::array<uint64_t, 6> CALLER_SENTINELS = {0xb0b0b0b0b0b0b0b0, 0xb5b5b5b5b5b5b5b5, 0xc0c0c0c0c0c0c0c0,
                                                             0xd0d0d0d0d0d0d0d0, 0xe0e0e0e0e0e0e0e0, 0xf0f0f0f0f0f0f0f0};
inline constexpr size_t CALLER_CALL_OFFSET = 74;  // a caller's call instruction, from its entry

struct PackRecord {
  std::array<uint64_t, 8> arguments;
  uint32_t calls;
};
struct DrawRecord {
  std::array<uint64_t, 3> arguments;
  uint32_t calls;
};
struct StepRecord {
  uint64_t task_field;
  uint32_t calls;
};
struct UnitLodRecord {
  std::array<uint64_t, 6> arguments;  // rdi (through rbx), rsi, rdx, rcx, r8, r9 as the function got them
  uint32_t calls;
  uint32_t unused;
  uint64_t return_address;            // what the function would return to
  std::array<float, 18> distances;    // copied into the caller's table
};
static_assert(offsetof(UnitLodRecord, calls) == 0x30 && offsetof(UnitLodRecord, return_address) == 0x38
              && offsetof(UnitLodRecord, distances) == 0x40);
struct ModelLodRecord {
  uint64_t entry;
  uint64_t next_lod;
  float distance_squared;
  uint32_t calls;
  uint64_t return_address;
};
static_assert(offsetof(ModelLodRecord, distance_squared) == 0x10 && offsetof(ModelLodRecord, calls) == 0x14
              && offsetof(ModelLodRecord, return_address) == 0x18);
struct GrassUpdateRecord {
  uint64_t scrub;
  int32_t radius;  // the scrub's, as the function finds them
  uint32_t bias;
  uint32_t calls;
  uint32_t unused;
  uint64_t return_address;
};
static_assert(offsetof(GrassUpdateRecord, radius) == 8 && offsetof(GrassUpdateRecord, bias) == 12
              && offsetof(GrassUpdateRecord, calls) == 16 && offsetof(GrassUpdateRecord, return_address) == 24);
struct GrassDrawRecord {
  std::array<uint64_t, 6> arguments;  // rdi, rsi, rdx, rcx, r8 (through r14), r9
  uint32_t calls;
  uint32_t unused;
  uint64_t return_address;
};
static_assert(offsetof(GrassDrawRecord, calls) == 0x30 && offsetof(GrassDrawRecord, return_address) == 0x38);
struct GrassCellRecord {
  std::array<uint64_t, 4> arguments;  // rdi, rsi, rdx, rcx
  float radius_squared;
  uint32_t calls;
  uint64_t return_address;
  std::array<uint64_t, 6> clip;       // the 48 bytes on the stack
};
static_assert(offsetof(GrassCellRecord, radius_squared) == 0x20 && offsetof(GrassCellRecord, calls) == 0x24
              && offsetof(GrassCellRecord, return_address) == 0x28 && offsetof(GrassCellRecord, clip) == 0x30);
struct CampaignTreeRecord {
  std::array<uint64_t, 6> arguments;  // rdi, rsi, rdx, rcx, r8, r9
  float first_float;
  float second_float;
  uint32_t calls;
  uint32_t unused;
  uint64_t return_address;
};
static_assert(offsetof(CampaignTreeRecord, first_float) == 0x30 && offsetof(CampaignTreeRecord, second_float) == 0x34
              && offsetof(CampaignTreeRecord, calls) == 0x38 && offsetof(CampaignTreeRecord, return_address) == 0x40);

// The synthetic game functions are the real sites' bytes (each window's site and its 16 bytes after) followed by these
// tails, Linux calling convention. The pack window ends inside mov [rsp+disp8], r9: its tail starts with the disp8.
// Pack: push rbp / r15 / r14 / r13 / r12 / rbx, sub rsp 0x128, so the 7th and 8th arguments sit at rsp+0x160 / 0x168.
inline constexpr std::array<uint8_t, 81> PACK_TAIL = {
    0x08,                                                  // the window's mov [rsp+8], r9
    0x48, 0xb8, 0x00, 0x00, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, PACK_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0x48, 0x89, 0x70, 0x08,                                // mov [rax+8], rsi
    0x48, 0x89, 0x50, 0x10,                                // mov [rax+16], rdx
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x4c, 0x89, 0x40, 0x20,                                // mov [rax+32], r8
    0x4c, 0x89, 0x48, 0x28,                                // mov [rax+40], r9
    0x4c, 0x8b, 0xb4, 0x24, 0x60, 0x01, 0x00, 0x00,        // mov r14, [rsp+0x160]: the 7th argument
    0x4c, 0x89, 0x70, 0x30,                                // mov [rax+48], r14
    0x4c, 0x8b, 0xb4, 0x24, 0x68, 0x01, 0x00, 0x00,        // mov r14, [rsp+0x168]: the 8th
    0x4c, 0x89, 0x70, 0x38,                                // mov [rax+56], r14
    0xff, 0x40, 0x40,                                      // inc dword [rax+64]
    0x48, 0x81, 0xc4, 0x28, 0x01, 0x00, 0x00,              // add rsp, 0x128
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xb0, 0x01, 0xc3,                                      // mov al, 1; ret
};
// Draw: push r15 / r14 / r13 / r12 / rbx, sub rsp 0x130, mov r15, rdx, mov r14, rsi (all in the window).
inline constexpr std::array<uint8_t, 42> DRAW_TAIL = {
    0x48, 0xb8, 0x00, 0x00, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, DRAW_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0x4c, 0x89, 0x70, 0x08,                                // mov [rax+8], r14 (rsi)
    0x4c, 0x89, 0x78, 0x10,                                // mov [rax+16], r15 (rdx)
    0xff, 0x40, 0x18,                                      // inc dword [rax+24]
    0x48, 0x81, 0xc4, 0x30, 0x01, 0x00, 0x00,              // add rsp, 0x130
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f,  // pop rbx / r12 / r13 / r14 / r15
    0xc3, 0xcc,                                            // ret
};

// Step: push rbp / rbx / rax and mov rbx, [task + 0x38] (the site), then mov ebp, 1, mov edi, 1 and a call (the
// window; its target gets a ret) and the first byte of the next instruction, a REX.W prefix. The tail returns
// STEP_RESULT (the game's returns 0).
inline constexpr size_t STEP_TASK_FIELD = 0x38;
inline constexpr std::array<uint8_t, 34> STEP_TAIL = {
    0x89, 0xd8,                                            // the window's 48: mov rax, rbx
    0x48, 0xb9, 0x00, 0x00, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rcx, STEP_RECORD
    0x48, 0x89, 0x01,                                      // mov [rcx], rax
    0xff, 0x41, 0x08,                                      // inc dword [rcx+8]
    0x48, 0xb8, 0xde, 0xc0, 0x00, 0x00, 0xed, 0x5e, 0x00, 0x00,  // mov rax, STEP_RESULT
    0x48, 0x83, 0xc4, 0x08,                                // add rsp, 8
    0x5b, 0x5d,                                            // pop rbx / rbp
};
inline constexpr uint8_t RET = 0xc3;

// Unit LOD: push rbp / r14 / rbx, sub rsp 0x50 (the site), then mov r14d, ecx, mov ebp, edx, mov rbx, rdi,
// test r9b, r9b, je +0x2a and the first three bytes of movaps xmm7, [rip + disp32] (the window). The test puts that
// disp32 (to UNIT_LOD_RECORD, 16-aligned) right after the window, then UNIT_LOD_SKIP, and this body where the je lands.
inline constexpr std::array<uint8_t, 2> UNIT_LOD_SKIP = {0xeb, 0x21};  // jmp to the body, as the je does
inline constexpr size_t UNIT_LOD_BODY_OFFSET = 0x3f;                   // the je's target, from the function's entry
inline constexpr std::array<uint8_t, 99> UNIT_LOD_BODY = {
    0x48, 0xb8, 0x00, 0x00, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, UNIT_LOD_RECORD
    0x48, 0x89, 0x18,                                      // mov [rax], rbx (rdi)
    0x48, 0x89, 0x70, 0x08,                                // mov [rax+8], rsi
    0x48, 0x89, 0x50, 0x10,                                // mov [rax+16], rdx
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x4c, 0x89, 0x40, 0x20,                                // mov [rax+32], r8
    0x4c, 0x89, 0x48, 0x28,                                // mov [rax+40], r9
    0x48, 0x8b, 0x4c, 0x24, 0x68,                          // mov rcx, [rsp+0x68]: the return address
    0x48, 0x89, 0x48, 0x38,                                // mov [rax+0x38], rcx
    0xff, 0x40, 0x30,                                      // inc dword [rax+0x30]
    0x0f, 0x10, 0x40, 0x40, 0x0f, 0x11, 0x03,              // movups xmm0, [rax+0x40]; movups [rbx], xmm0
    0x0f, 0x10, 0x40, 0x50, 0x0f, 0x11, 0x43, 0x10,        // the next 16 bytes
    0x0f, 0x10, 0x40, 0x60, 0x0f, 0x11, 0x43, 0x20,
    0x0f, 0x10, 0x40, 0x70, 0x0f, 0x11, 0x43, 0x30,
    0x48, 0x8b, 0x88, 0x80, 0x00, 0x00, 0x00,              // mov rcx, [rax+0x80]: entries 16 and 17
    0x48, 0x89, 0x4b, 0x40,                                // mov [rbx+0x40], rcx
    0x48, 0x89, 0xd8,                                      // mov rax, rbx: the table is the result
    0x48, 0x83, 0xc4, 0x50,                                // add rsp, 0x50
    0x5b, 0x41, 0x5e, 0x5d,                                // pop rbx / r14 / rbp
    0xc3,                                                  // ret
};
// Model LOD: push r14 / rbx / rax, mov r14, rsi (the site), then mov rbx, rdi, mov qword [r14], 0,
// mov ecx, [rbx + 0x44], xor eax, eax and the first byte of test ecx, ecx (the window). The tail returns the entry.
inline constexpr std::array<uint8_t, 46> MODEL_LOD_TAIL = {
    0xc9,                                                  // the window's 85: test ecx, ecx
    0x48, 0xb8, 0x00, 0x00, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, MODEL_LOD_RECORD
    0x48, 0x89, 0x18,                                      // mov [rax], rbx (rdi)
    0x4c, 0x89, 0x70, 0x08,                                // mov [rax+8], r14 (rsi)
    0xf3, 0x0f, 0x11, 0x40, 0x10,                          // movss [rax+16], xmm0
    0xff, 0x40, 0x14,                                      // inc dword [rax+20]
    0x48, 0x8b, 0x4c, 0x24, 0x18,                          // mov rcx, [rsp+0x18]: the return address
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x48, 0x89, 0xd8,                                      // mov rax, rbx
    0x48, 0x83, 0xc4, 0x08,                                // add rsp, 8
    0x5b, 0x41, 0x5e,                                      // pop rbx / r14
    0xc3,                                                  // ret
};

// The rigid model add, for the soldier parts row, from the game's own bytes (pkgbc_parts.md B6). The first check
// site's window is its entry: six pushes (the site), sub rsp 0x3d8, mov rbp, r9, mov r14, r8, mov rbx, rcx. The second
// one's holds mov edi, ebp (its REX byte is in front of the window), movaps xmm0, xmm1, the call of the model LOD
// pick, mov rdx, rax, test rdx, rdx, je to the epilogue (the site), mov dword [rsp + 0x250], 1.0f, xorps xmm0, xmm0
// and the first two bytes of a movups. Between the windows the fake jumps from the entry's end to the game's own
// lea rsi, [rsp + 0x288] in front of the second window; behind it the movups ends as [rsp] and a jump leads to the
// game's own epilogue. So: the sixth argument is the pick's entry, the second float its distance, the result the pick's.
inline constexpr uintptr_t RIGID_ADD_PICK_ARGUMENTS = 0x33f2c9f;
inline constexpr std::array<uint8_t, 9> RIGID_ADD_PICK_ARGUMENT_BYTES = {
    0x48, 0x8d, 0xb4, 0x24, 0x88, 0x02, 0x00, 0x00,        // lea rsi, [rsp + 0x288]
    0x48,                                                  // the REX byte of mov rdi, rbp
};
inline constexpr uintptr_t RIGID_ADD_EPILOGUE = 0x33f3d69;
inline constexpr std::array<uint8_t, 18> RIGID_ADD_EPILOGUE_BYTES = {
    0x48, 0x81, 0xc4, 0xd8, 0x03, 0x00, 0x00,              // add rsp, 0x3d8
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
using RigidAddFn = void* (ATTILA64_GAME_CALL*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, void* entry,
                                               float unused, float distance_squared);

// Grass update: push rbp / r15 / r14 (the site), then push r13 / r12 / rbx, sub rsp 0xa8, mov rbx, rdi and the first
// byte of cmp byte [rbx + 0x28], 0 (the window). The tail stores what the scrub holds when the game's update starts.
inline constexpr std::array<uint8_t, 68> GRASS_UPDATE_TAIL = {
    0x7b, 0x28, 0x00,                                      // the window's 80: cmp byte [rbx+0x28], 0
    0x48, 0xb8, 0x00, 0x00, 0x6a, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, GRASS_UPDATE_RECORD
    0x48, 0x89, 0x18,                                      // mov [rax], rbx (rdi)
    0x8b, 0x8b, 0xd0, 0x00, 0x00, 0x00,                    // mov ecx, [rbx+0xd0]: the radius
    0x89, 0x48, 0x08,                                      // mov [rax+8], ecx
    0x8b, 0x8b, 0xd4, 0x00, 0x00, 0x00,                    // mov ecx, [rbx+0xd4]: the bias
    0x89, 0x48, 0x0c,                                      // mov [rax+12], ecx
    0xff, 0x40, 0x10,                                      // inc dword [rax+16]
    0x48, 0x8b, 0x8c, 0x24, 0xd8, 0x00, 0x00, 0x00,        // mov rcx, [rsp+0xd8]: the return address
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x48, 0x81, 0xc4, 0xa8, 0x00, 0x00, 0x00,              // add rsp, 0xa8
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Grass draw: the same pushes, sub rsp 0x78, mov [rsp + 8], r9d and the first two bytes of mov r14, r8 (the window).
inline constexpr std::array<uint8_t, 65> GRASS_DRAW_TAIL = {
    0xc6,                                                  // the window's 4d 89: mov r14, r8
    0x48, 0xb8, 0x00, 0x00, 0x6b, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, GRASS_DRAW_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0x48, 0x89, 0x70, 0x08,                                // mov [rax+8], rsi
    0x48, 0x89, 0x50, 0x10,                                // mov [rax+16], rdx
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x4c, 0x89, 0x70, 0x20,                                // mov [rax+32], r14 (r8)
    0x4c, 0x89, 0x48, 0x28,                                // mov [rax+40], r9
    0xff, 0x40, 0x30,                                      // inc dword [rax+0x30]
    0x48, 0x8b, 0x8c, 0x24, 0xa8, 0x00, 0x00, 0x00,        // mov rcx, [rsp+0xa8]: the return address
    0x48, 0x89, 0x48, 0x38,                                // mov [rax+0x38], rcx
    0x48, 0x83, 0xc4, 0x78,                                // add rsp, 0x78
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Grass cell: the same pushes, sub rsp 0x178 and the first four bytes of movss [rsp + 4], xmm0 (the window). The clip
// state the caller passed by value sits right above the return address.
inline constexpr std::array<uint8_t, 102> GRASS_CELL_TAIL = {
    0x24, 0x04,                                            // the window's f3 0f 11 44: movss [rsp+4], xmm0
    0x48, 0xb8, 0x00, 0x00, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, GRASS_CELL_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0x48, 0x89, 0x70, 0x08,                                // mov [rax+8], rsi
    0x48, 0x89, 0x50, 0x10,                                // mov [rax+16], rdx
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0xf3, 0x0f, 0x11, 0x40, 0x20,                          // movss [rax+0x20], xmm0
    0xff, 0x40, 0x24,                                      // inc dword [rax+0x24]
    0x48, 0x8b, 0x8c, 0x24, 0xa8, 0x01, 0x00, 0x00,        // mov rcx, [rsp+0x1a8]: the return address
    0x48, 0x89, 0x48, 0x28,                                // mov [rax+0x28], rcx
    0x0f, 0x10, 0x84, 0x24, 0xb0, 0x01, 0x00, 0x00,        // movups xmm0, [rsp+0x1b0]: the clip state
    0x0f, 0x11, 0x40, 0x30,                                // movups [rax+0x30], xmm0
    0x0f, 0x10, 0x84, 0x24, 0xc0, 0x01, 0x00, 0x00,        // the next 16 bytes
    0x0f, 0x11, 0x40, 0x40,
    0x0f, 0x10, 0x84, 0x24, 0xd0, 0x01, 0x00, 0x00,
    0x0f, 0x11, 0x40, 0x50,
    0x48, 0x81, 0xc4, 0x78, 0x01, 0x00, 0x00,              // add rsp, 0x178
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Effect walk: push rbp / r15 / r14 / r13 / r12 / rbx, sub rsp 0x178 and the first four bytes of movss [rsp + 0x28],
// xmm1 (the window). The tail only returns: what the walk's hook does shows in the game's flag.
inline constexpr std::array<uint8_t, 20> EFFECT_WALK_TAIL = {
    0x24, 0x28,                                            // the window's f3 0f 11 4c: movss [rsp+0x28], xmm1
    0x48, 0x81, 0xc4, 0x78, 0x01, 0x00, 0x00,              // add rsp, 0x178
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Campaign tree: the same pushes, sub rsp 0x68, mov r12d, r9d and the first four bytes of mov [rsp + 0x20], r8 (the
// window). The tail returns its record's address.
inline constexpr std::array<uint8_t, 75> CAMPAIGN_TREE_TAIL = {
    0x20,                                                  // the window's 4c 89 44 24: mov [rsp+0x20], r8
    0x48, 0xb8, 0x00, 0x00, 0x6d, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, CAMPAIGN_TREE_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0x48, 0x89, 0x70, 0x08,                                // mov [rax+8], rsi
    0x48, 0x89, 0x50, 0x10,                                // mov [rax+16], rdx
    0x48, 0x89, 0x48, 0x18,                                // mov [rax+24], rcx
    0x4c, 0x89, 0x40, 0x20,                                // mov [rax+32], r8
    0x4c, 0x89, 0x48, 0x28,                                // mov [rax+40], r9
    0xf3, 0x0f, 0x11, 0x40, 0x30,                          // movss [rax+0x30], xmm0
    0xf3, 0x0f, 0x11, 0x48, 0x34,                          // movss [rax+0x34], xmm1
    0xff, 0x40, 0x38,                                      // inc dword [rax+0x38]
    0x48, 0x8b, 0x8c, 0x24, 0x98, 0x00, 0x00, 0x00,        // mov rcx, [rsp+0x98]: the return address
    0x48, 0x89, 0x48, 0x40,                                // mov [rax+0x40], rcx
    0x48, 0x83, 0xc4, 0x68,                                // add rsp, 0x68
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Pair resolver: the same pushes, sub rsp 0x28, mov r13, rdi and mov eax, [r13 + 0x1c] (the window): its argument must
// be readable there.
struct PairsRecord {
  void* manager;
  uint32_t calls;
};
inline constexpr std::array<uint8_t, 31> PAIRS_TAIL = {
    0x48, 0xb8, 0x00, 0x00, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, PAIRS_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0xff, 0x40, 0x08,                                      // inc dword [rax+8]
    0x48, 0x83, 0xc4, 0x28,                                // add rsp, 0x28
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                  // ret
};
// Contact pass: push rbp / r15 / r14 (the site), push r12 / rbx, sub rsp 0x2010, mov r15, rdi and the start of
// mov al, [rip + a displacement] (the window, with the displacement's first byte, a zero): the tail's zeros end that
// load on the byte after it.
inline constexpr std::array<uint8_t, 35> CONTACT_TAIL = {
    0x00, 0x00, 0x00,                                      // the load's displacement, its last three bytes
    0x48, 0xb8, 0x10, 0x00, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, CONTACT_RECORD
    0x48, 0x89, 0x38,                                      // mov [rax], rdi
    0xff, 0x40, 0x08,                                      // inc dword [rax+8]
    0x48, 0x81, 0xc4, 0x10, 0x20, 0x00, 0x00,              // add rsp, 0x2010
    0x5b, 0x41, 0x5c, 0x41, 0x5e, 0x41, 0x5f, 0x5d,        // pop rbx / r12 / r14 / r15 / rbp
    0xc3,                                                  // ret
};

// A caller in the fake game whose call instruction sits at `call_at` (so the callee sees call_at + 5 as its return
// address): it loads CALLER_SENTINELS into the callee-saved registers, calls `target` with the arguments it got itself
// (16-aligned stack, as the game's calls are), and stores those registers at CALLER_SAVED before it returns the
// callee's result. Returns its entry.
uintptr_t WriteCaller(uintptr_t call_at, uintptr_t target) {
  auto* code = reinterpret_cast<uint8_t*>(call_at - CALLER_CALL_OFFSET);
  const auto emit = [&](std::initializer_list<uint8_t> bytes) { code = std::copy(bytes.begin(), bytes.end(), code); };
  const auto emit_value = [&](uint64_t value, size_t size) {
    std::memcpy(code, &value, size);
    code += size;
  };
  emit({0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57});  // push rbx / rbp / r12 / r13 / r14 / r15
  emit({0x48, 0x83, 0xec, 0x08});                                      // sub rsp, 8
  const std::array<std::array<uint8_t, 2>, 6> load_register = {{{0x48, 0xbb}, {0x48, 0xbd}, {0x49, 0xbc}, {0x49, 0xbd},
                                                                {0x49, 0xbe}, {0x49, 0xbf}}};  // mov reg, imm64
  for (size_t index = 0; index < load_register.size(); ++index) {
    emit({load_register[index][0], load_register[index][1]});
    emit_value(CALLER_SENTINELS[index], 8);
  }
  emit({0xe8});  // call target
  emit_value(static_cast<uint32_t>(target - (call_at + 5)), 4);
  emit({0x49, 0xbb});  // mov r11, CALLER_SAVED
  emit_value(CALLER_SAVED, 8);
  emit({0x49, 0x89, 0x1b, 0x49, 0x89, 0x6b, 0x08, 0x4d, 0x89, 0x63, 0x10});  // mov [r11], rbx; [r11+8], rbp; [r11+16], r12
  emit({0x4d, 0x89, 0x6b, 0x18, 0x4d, 0x89, 0x73, 0x20, 0x4d, 0x89, 0x7b, 0x28});  // [r11+24], r13; +32, r14; +40, r15
  emit({0x48, 0x83, 0xc4, 0x08});                                      // add rsp, 8
  emit({0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5d, 0x5b});  // pop r15 / r14 / r13 / r12 / rbp / rbx
  emit({RET});
  return call_at - CALLER_CALL_OFFSET;
}

// The fake view: its vtable's pass-kind slot returns `kind`.
struct FakeView {
  void* const* vtable;
  uint32_t kind;
};
ATTILA64_GAME_CALL uint32_t FakeViewKind(void* view) noexcept { return static_cast<FakeView*>(view)->kind; }

// The add-on's side. Atomics: the drain runs them on two game threads.
Block* active_block = nullptr;  // the block whose hooks run (this exe's or a DLL copy's)
std::atomic<uint32_t> before_pack_calls = 0;
std::atomic<uint32_t> pass_begin_calls = 0;
std::atomic<uint32_t> pass_end_calls = 0;
std::atomic<uint32_t> last_kind = 0;
std::atomic_bool end_measure_ok = false;
std::atomic<PassAction> next_action = PASS_DRAW;
const Callbacks* swap_in_begin = nullptr;  // stored into the block by pass_begin when set (a re-register in between)
std::atomic_bool drained = false;
std::atomic<uint32_t> calls_after_drain = 0;

void BeforePack() noexcept {
  if (drained.load()) ++calls_after_drain;
  ++before_pack_calls;
}

PassAction PassBegin(uint32_t pass_kind, PassMeasure* measure) noexcept {
  if (drained.load()) ++calls_after_drain;
  ++pass_begin_calls;
  last_kind = pass_kind;
  *measure = {.sun_binds_before = 11, .other_binds_before = 22, .sun_at_start = 33, .reserved = 0};
  if (swap_in_begin != nullptr) active_block->callbacks.store(swap_in_begin);
  return next_action.load();
}

void PassEnd(uint32_t pass_kind, const PassMeasure& measure) noexcept {
  if (drained.load()) ++calls_after_drain;
  ++pass_end_calls;
  end_measure_ok = pass_kind == last_kind && measure.sun_binds_before == 11 && measure.other_binds_before == 22
                   && measure.sun_at_start == 33;
}

const Callbacks CALLBACKS = {.before_pack = &BeforePack, .pass_begin = &PassBegin, .pass_end = &PassEnd};
const Callbacks OTHER_CALLBACKS = CALLBACKS;

// The rows no plugin init here puts in without a key of its own: the HELD_ROWS (the fake game does not hold the game
// code those rows' stubs stand on, so every init here runs with their install keys 0; tests\game_code_test.cpp has
// the rows, on the game's file) and the rows off by default.
inline constexpr uint32_t OFF_ROWS = HELD_ROWS | ROWS_OFF_BY_DEFAULT;
// The rows of this test's fake game: every row with a site but the OFF_ROWS.
inline constexpr uint32_t ALL_ROWS = [] {
  uint32_t rows = 0;
  for (const Site& site : SITES) {
    rows |= RowBit(static_cast<Row>(site.row));
  }
  return rows & ~OFF_ROWS;
}();
inline constexpr uint32_t HOOK_SITE_COUNT = [] {
  uint32_t count = 0;
  for (const Site& site : SITES) {
    count += (site.kind == SITE_HOOK && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0) ? 1 : 0;
  }
  return count;
}();
// The fake game's sites outside the shadow row: the hooks, the mid-function sites, the check sites, the data site, the
// sound guard row's five patch sites (the fake game has no sound mix: the row stands aside, its sites checked), the step
// pieces row's one (checked: the fake game does not hold the code the row stands on) and the sky cube row's four.
inline constexpr uint32_t REST_SITE_COUNT = [] {
  uint32_t count = 0;
  for (const Site& site : SITES) {
    count += ((site.kind == SITE_HOOK || site.kind == SITE_MID || site.kind == SITE_CHECK || site.kind == SITE_DATA
               || site.row == ROW_SOUND_GUARD || site.row == ROW_STEP_PIECES_FIRST || site.row == ROW_SKY_CUBE)
              && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0)
                 ? 1
                 : 0;
  }
  return count;
}();
// The sites of ALL_ROWS: what a plugin init here puts in.
inline constexpr size_t FAKE_GAME_SITE_COUNT = std::ranges::count_if(SITES, [](const Site& site) {
  return (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0;
});
// The fake game after the sprite site's window, which ends inside lea rsi, [rsp + 0x3d0]: that instruction's last four
// bytes, then a jump back to the bed.
inline constexpr std::array<uint8_t, 5> SPRITE_SITE_TAIL = {0xd0, 0x03, 0x00, 0x00, 0xe9};
// The function the step's window calls: it stores the step's own return address (above the step's three pushes and
// this call's) at STEP_RETURN, which tells whether the hook passed the step on with a tail call.
inline constexpr uintptr_t STEP_RETURN = STEP_RECORD + 0x100;
inline constexpr std::array<uint8_t, 16> STEP_CALLEE = {
    0x48, 0x8b, 0x44, 0x24, 0x20,                                // mov rax, [rsp+0x20]
    0x48, 0xa3, 0x00, 0x01, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov [STEP_RETURN], rax
    0xc3,                                                        // ret
};
// The tick function: push r15 / r14 / r12 (the site), push rbx / rax, mov r14, rsi, mov r12, rdi and the first eight
// bytes of cmp byte [r12+0x645e8], 0 (the window). The tail returns TICK_SITE_RESULT.
inline constexpr uint32_t TICK_SITE_RESULT = 0x11223344;
inline constexpr std::array<uint8_t, 18> TICK_TAIL = {
    0x00,                                            // the cmp's immediate
    0x48, 0x83, 0xc4, 0x08,                          // add rsp, 8
    0x5b, 0x41, 0x5c, 0x41, 0x5e, 0x41, 0x5f,        // pop rbx / r12 / r14 / r15
    0xb8, 0x44, 0x33, 0x22, 0x11,                    // mov eax, TICK_SITE_RESULT
    0xc3,                                            // ret
};
// The model update: push rbp / r15 / r14 (the site), push r13 / r12 / rbx, sub rsp, 0x18, mov rbx, rsi, mov r14, rdi
// and a REX.W prefix (the window). The tail returns the result buffer it got, as the game's does.
inline constexpr std::array<uint8_t, 17> MODEL_UPDATE_TAIL = {
    0x89, 0xf8,                                                  // the window's 48: mov rax, rdi
    0x48, 0x83, 0xc4, 0x18,                                      // add rsp, 0x18
    0x5b, 0x41, 0x5c, 0x41, 0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d,  // pop rbx / r12 / r13 / r14 / r15 / rbp
    0xc3,                                                        // ret
};
static_assert(STEP_RETURN == 0x650100, "STEP_CALLEE holds the address");

}  // namespace

int wmain(int argc, wchar_t** argv) {
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  // No dialog in a test run: this exe's CRT writes a failed assert to stderr; abort: no message, no fault report; and
  // Windows' fault and critical-error boxes stay off, so a crash ends the run at once. A DLL copy's own static CRT is
  // not reached from here: a failed assert inside a copy still shows its box (the no-TLS-slot case's mutant control is
  // therefore built with NDEBUG).
  _set_error_mode(_OUT_TO_STDERR);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  if (argc < 2) {
    std::printf("FAIL: patcher_test.exe <renodx_attila64.dll>\n");
    return 1;
  }
  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  LoaderApi api = MakeApi(exe_dir, GAME_HI_MIN);
  loader = &api;

  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  // Where the fake game's callers of the two LOD functions call them.
  constexpr uintptr_t UNIT_LOD_CALL = CALLER_THUNKS + CALLER_CALL_OFFSET;
  constexpr uintptr_t MODEL_LOD_CALL = CALLER_THUNKS + 0x100 + CALLER_CALL_OFFSET;
  constexpr uintptr_t GRASS_UPDATE_CALL = CALLER_THUNKS + 0x200 + CALLER_CALL_OFFSET;
  constexpr uintptr_t GRASS_DRAW_CALL = CALLER_THUNKS + 0x300 + CALLER_CALL_OFFSET;
  constexpr uintptr_t CAMPAIGN_TREE_CALL = CALLER_THUNKS + 0x400 + CALLER_CALL_OFFSET;
  // A grass draw from inside the grass cell loop, its return address the game's (its call is `call rbx`, 2 bytes).
  constexpr uintptr_t CELL_LOOP_DRAW_CALL = 0x33fd9a4 - 5;
  // The cell's caller is its own: it passes the 48 bytes of clip state it got on the stack on (six qwords copied down).
  constexpr uintptr_t GRASS_CELL_CALLER = CALLER_THUNKS + 0x500;
  constexpr uintptr_t GRASS_CELL_CALL = GRASS_CELL_CALLER + 4 + (6 * 10);
  const auto write_game = [&] {
    std::memcpy(at(GAME_LO), ELF_MAGIC.data(), ELF_MAGIC.size());
    std::memcpy(at(BUILD_ID_NOTE_ADDRESS), BUILD_ID_NOTE.data(), BUILD_ID_NOTE.size());
    for (const Site& site : SITES) {
      std::memcpy(at(site.address - SITE_MARGIN), site.window.data(), (2 * SITE_MARGIN) + site.length);
    }
    const uintptr_t pack_end = SITES[ROW_BONE_FLUSH].address + SITES[ROW_BONE_FLUSH].length + SITE_MARGIN;
    const uintptr_t draw_end = SITES[ROW_PASS_DRAW].address + SITES[ROW_PASS_DRAW].length + SITE_MARGIN;
    const uintptr_t step_end = SITES[ROW_CPU_PLACEMENT].address + SITES[ROW_CPU_PLACEMENT].length + SITE_MARGIN;
    std::memcpy(at(pack_end), PACK_TAIL.data(), PACK_TAIL.size());
    std::memcpy(at(draw_end), DRAW_TAIL.data(), DRAW_TAIL.size());
    std::memcpy(at(step_end), STEP_TAIL.data(), STEP_TAIL.size());
    *at(step_end + STEP_TAIL.size()) = RET;
    const Site& unit_lod_site = SITES[LABEL_UNIT_LOD_ENTRY];
    const uintptr_t unit_lod_end = unit_lod_site.address + unit_lod_site.length + SITE_MARGIN;
    const auto record_from_load = static_cast<int32_t>(UNIT_LOD_RECORD - (unit_lod_end + sizeof(int32_t)));
    std::memcpy(at(unit_lod_end), &record_from_load, sizeof(record_from_load));
    std::memcpy(at(unit_lod_end + sizeof(int32_t)), UNIT_LOD_SKIP.data(), UNIT_LOD_SKIP.size());
    std::memcpy(at(unit_lod_site.address + UNIT_LOD_BODY_OFFSET), UNIT_LOD_BODY.data(), UNIT_LOD_BODY.size());
    const Site& model_lod_site = SITES[LABEL_MODEL_LOD_ENTRY];
    std::memcpy(at(model_lod_site.address + model_lod_site.length + SITE_MARGIN), MODEL_LOD_TAIL.data(),
                MODEL_LOD_TAIL.size());
    const auto write_jump = [&](uintptr_t address, uintptr_t target) {
      *at(address) = 0xe9;
      const auto displacement = static_cast<uint32_t>(target - (address + 5));
      std::memcpy(at(address + 1), &displacement, sizeof(displacement));
    };
    const Site& parts_prologue = SITES[LABEL_PARTS_PROLOGUE];
    const Site& parts_call = SITES[LABEL_PARTS_CALL];
    const uintptr_t parts_call_end = parts_call.address + parts_call.length + SITE_MARGIN;
    write_jump(parts_prologue.address + parts_prologue.length + SITE_MARGIN, RIGID_ADD_PICK_ARGUMENTS);
    std::memcpy(at(RIGID_ADD_PICK_ARGUMENTS), RIGID_ADD_PICK_ARGUMENT_BYTES.data(), RIGID_ADD_PICK_ARGUMENT_BYTES.size());
    *at(parts_call_end) = 0x04;  // the movups' ModRM and SIB: [rsp]
    *at(parts_call_end + 1) = 0x24;
    write_jump(parts_call_end + 2, RIGID_ADD_EPILOGUE);
    std::memcpy(at(RIGID_ADD_EPILOGUE), RIGID_ADD_EPILOGUE_BYTES.data(), RIGID_ADD_EPILOGUE_BYTES.size());
    WriteCaller(REST_PACK_RETURN - 5, SITES[LABEL_PACK_ENTRY].address);
    WriteCaller(UNIT_LOD_CALL, unit_lod_site.address);
    WriteCaller(MODEL_LOD_CALL, model_lod_site.address);
    const auto write_tail = [&](SiteLabel label, std::span<const uint8_t> tail) {
      std::memcpy(at(SITES[label].address + SITES[label].length + SITE_MARGIN), tail.data(), tail.size());
    };
    write_tail(LABEL_GRASS_UPDATE_ENTRY, GRASS_UPDATE_TAIL);
    write_tail(LABEL_GRASS_DRAW_ENTRY, GRASS_DRAW_TAIL);
    write_tail(LABEL_GRASS_CELL_ENTRY, GRASS_CELL_TAIL);
    write_tail(LABEL_CAMPAIGN_TREE_ENTRY, CAMPAIGN_TREE_TAIL);
    write_tail(LABEL_EFFECT_WALK_ENTRY, EFFECT_WALK_TAIL);
    {
      // The sprite site is inside a function: its bed jumps to the site, and the game's instructions after it (the
      // store of the result, two loads) run on into the jump back.
      const Site& sprite_site = SITES[LABEL_SPRITE_DISTANCE];
      const uintptr_t sprite_end = sprite_site.address + sprite_site.length + SITE_MARGIN;
      uintptr_t capture = 0;
      WriteMidBed(at(SPRITE_BED), {}, sprite_site.address, 0x100, 0, SPRITE_BED_TAIL, &capture);
      const auto back = static_cast<uint32_t>(capture - (sprite_end + SPRITE_SITE_TAIL.size() + sizeof(uint32_t)));
      std::memcpy(at(sprite_end), SPRITE_SITE_TAIL.data(), SPRITE_SITE_TAIL.size());
      std::memcpy(at(sprite_end + SPRITE_SITE_TAIL.size()), &back, sizeof(back));
    }
    write_tail(LABEL_PAIRS_ENTRY, PAIRS_TAIL);
    write_tail(LABEL_CONTACT_ENTRY, CONTACT_TAIL);
    write_tail(LABEL_TICK_ENTRY, TICK_TAIL);
    write_tail(LABEL_CHECK_ENTRY, MODEL_UPDATE_TAIL);
    {
      // The plugin's init takes the grass draw for the game's by the hash of its first bytes: five bytes past the fake
      // draw's code are set so that the fake one hashes the same. FNV-1a's steps can be undone, so the last two bytes
      // are run back from the wanted hash and met by the two before them (a first byte is tried until they meet).
      uint8_t* draw = at(SITES[LABEL_GRASS_DRAW_ENTRY].address);
      uint8_t* fill = draw + GRASS_DRAW_NO_LOD_BYTES - 5;
      constexpr uint32_t PRIME = 0x01000193;
      uint32_t inverse = PRIME;  // of PRIME modulo 2^32, by Newton's steps
      for (int step = 0; step < 5; ++step) {
        inverse *= 2u - (PRIME * inverse);
      }
      std::vector<uint32_t> wanted(size_t{1} << 16);  // the hash wanted after the third byte, by the last two
      for (uint32_t last = 0; last < wanted.size(); ++last) {
        const uint32_t before_fifth = (GRASS_DRAW_NO_LOD_HASH * inverse) ^ (last >> 8);
        wanted[last] = (before_fifth * inverse) ^ (last & 0xff);
      }
      std::ranges::sort(wanted);
      bool met = false;
      for (uint32_t first = 0; first < 256 && !met; ++first) {
        fill[0] = static_cast<uint8_t>(first);
        const uint32_t before = battle_step::Fnv1a<uint32_t>(draw, GRASS_DRAW_NO_LOD_BYTES - 4);
        for (uint32_t middle = 0; middle < (1u << 16) && !met; ++middle) {
          const uint32_t after_third = ((((before ^ (middle >> 8)) * PRIME) ^ (middle & 0xff)) * PRIME);
          if (!std::ranges::binary_search(wanted, after_third)) continue;
          fill[1] = static_cast<uint8_t>(middle >> 8);
          fill[2] = static_cast<uint8_t>(middle);
          for (uint32_t last = 0; last < (1u << 16) && !met; ++last) {
            fill[3] = static_cast<uint8_t>(last);
            fill[4] = static_cast<uint8_t>(last >> 8);
            met = (battle_step::Fnv1a<uint32_t>(draw, GRASS_DRAW_NO_LOD_BYTES) == GRASS_DRAW_NO_LOD_HASH);
          }
        }
      }
    }
    WriteCaller(GRASS_UPDATE_CALL, SITES[LABEL_GRASS_UPDATE_ENTRY].address);
    WriteCaller(GRASS_DRAW_CALL, SITES[LABEL_GRASS_DRAW_ENTRY].address);
    WriteCaller(CELL_LOOP_DRAW_CALL, SITES[LABEL_GRASS_DRAW_ENTRY].address);
    WriteCaller(CAMPAIGN_TREE_CALL, SITES[LABEL_CAMPAIGN_TREE_ENTRY].address);
    std::vector<uint8_t> cell_caller = {0x48, 0x83, 0xec, 0x38};  // sub rsp, 0x38
    for (uint8_t qword = 0; qword < 6; ++qword) {
      cell_caller.insert(cell_caller.end(),
                         {0x48, 0x8b, 0x44, 0x24, static_cast<uint8_t>(0x40 + (8 * qword)),  // mov rax, [rsp+0x40+8n]
                          0x48, 0x89, 0x44, 0x24, static_cast<uint8_t>(8 * qword)});         // mov [rsp+8n], rax
    }
    const auto cell_target = static_cast<uint32_t>(SITES[LABEL_GRASS_CELL_ENTRY].address - (GRASS_CELL_CALL + 5));
    cell_caller.push_back(0xe8);  // call the cell site
    cell_caller.insert(cell_caller.end(), {static_cast<uint8_t>(cell_target), static_cast<uint8_t>(cell_target >> 8),
                                           static_cast<uint8_t>(cell_target >> 16), static_cast<uint8_t>(cell_target >> 24)});
    cell_caller.insert(cell_caller.end(), {0x48, 0x83, 0xc4, 0x38, RET});  // add rsp, 0x38; ret
    std::memcpy(at(GRASS_CELL_CALLER), cell_caller.data(), cell_caller.size());
    // Medium's own cascade writes, which the shadow row's check reads.
    std::memcpy(at(MEDIUM_CASCADES_ADDRESS), MEDIUM_CASCADES.data(), MEDIUM_CASCADES.size());
    // The two camera getters the grass draw's no-LOD return reads.
    std::memcpy(at(GET_SCENE_CAMERA), GET_SCENE_CAMERA_CODE.data(), GET_SCENE_CAMERA_CODE.size());
    std::memcpy(at(GET_CAMERA_POSITION), GET_CAMERA_POSITION_CODE.data(), GET_CAMERA_POSITION_CODE.size());
    // The window's call rel32 ends one byte before the window does.
    int32_t step_call = 0;
    std::memcpy(&step_call, at(step_end - 5), sizeof(step_call));
    std::memcpy(at(step_end - 1 + step_call), STEP_CALLEE.data(), STEP_CALLEE.size());
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  };
  const auto site_untouched = [&](const Site& site) {
    return std::memcmp(at(site.address), site.window.data() + SITE_MARGIN, site.length) == 0;
  };
  const auto every_site_untouched = [&] { return std::ranges::all_of(SITES, site_untouched); };
  write_game();
  WriteTweakObjects();
  WriteLoaderGuards();

  // Block v2's size, and the per-site tables: one label per site, each label with its own hook (a swapped pair would
  // put a hook with another signature at a game site).
  Expect(VERSION == 5 && BlockBytes(0) == 0 && BlockBytes(1) == 40 && BlockBytes(2) == 216 && BlockBytes(3) == 216
             && BlockBytes(4) == 216 && BlockBytes(5) == 216 && sizeof(Block) == 216
             && offsetof(Callbacks, soldier_moves) == 40 && offsetof(Callbacks, camera_cut) == 48 && sizeof(Callbacks) == 56,
         "block: v1 is 40 bytes, v2 to v5 216; v3's Callbacks 40, v4's 48, v5's 56");
  {
    bool labels_ok = true;
    for (size_t index = 0; index < SITES.size(); ++index) {
      const Site& site = SITES[index];
      labels_ok = labels_ok && site.label == index
                  && (REPLACEMENTS[site.label] != nullptr) == (site.kind == SITE_HOOK || site.kind == SITE_MID)
                  && (MID_SITE_GATES[site.label].word != nullptr || MID_SITE_GATES[site.label].thread_slot != nullptr)
                         == (site.kind == SITE_MID);
    }
    Expect(labels_ok && SITES.size() == LABEL_COUNT,
           "labels: one per site in label order, a hook for each hook and mid-function site (its gate for that "
           "one) and none for a patch site or a hand-made stub's");
    Expect(REPLACEMENTS[LABEL_PACK_ENTRY] == reinterpret_cast<void*>(&PackEntry)
               && REPLACEMENTS[LABEL_VIEW_DRAW_ENTRY] == reinterpret_cast<void*>(&ViewDrawEntry)
               && REPLACEMENTS[LABEL_STEP_ENTRY] == reinterpret_cast<void*>(&StepTaskEntry)
               && REPLACEMENTS[LABEL_UNIT_LOD_ENTRY] == reinterpret_cast<void*>(&UnitLodEntry)
               && REPLACEMENTS[LABEL_MODEL_LOD_ENTRY] == reinterpret_cast<void*>(&ModelLodEntry)
               && REPLACEMENTS[LABEL_GRASS_UPDATE_ENTRY] == reinterpret_cast<void*>(&GrassUpdateEntry)
               && REPLACEMENTS[LABEL_GRASS_DRAW_ENTRY] == reinterpret_cast<void*>(&GrassDrawEntry)
               && REPLACEMENTS[LABEL_GRASS_CELL_ENTRY] == reinterpret_cast<void*>(&GrassCellEntry)
               && REPLACEMENTS[LABEL_CAMPAIGN_TREE_ENTRY] == reinterpret_cast<void*>(&CampaignTreeEntry)
               && REPLACEMENTS[LABEL_SPRITE_DISTANCE] == reinterpret_cast<void*>(&SpriteDistanceHandler)
               && MID_SITE_GATES[LABEL_SPRITE_DISTANCE].word == &block.scales_active
               && MID_SITE_GATES[LABEL_SPRITE_DISTANCE].mask
                      == ((1u << SCALE_SPRITE_DISTANCE) | (1u << SCALE_DEAD_UNITS))
               && POINT_LABELS[0] == LABEL_HANDOVER_POINT_1 && POINT_LABELS[LATE_POINT] == LABEL_HANDOVER_POINT_2
               && REPLACEMENTS[LABEL_HANDOVER_POINT_1] == reinterpret_cast<void*>(&HandOverPointHandler<0>)
               && MID_SITE_GATES[LABEL_HANDOVER_POINT_1].word == &block.core_wanted
               && MID_SITE_GATES[LABEL_HANDOVER_POINT_1].mask == CORE_HAND_OVER_POINT
               && REPLACEMENTS[LABEL_HANDOVER_POINT_2] == reinterpret_cast<void*>(&HandOverPointHandler<LATE_POINT>)
               && MID_SITE_GATES[LABEL_HANDOVER_POINT_2].word == &block.core_wanted
               && MID_SITE_GATES[LABEL_HANDOVER_POINT_2].mask == CORE_HAND_OVER_POINT_2
               && REPLACEMENTS[LABEL_EFFECT_WALK_ENTRY] == reinterpret_cast<void*>(&EffectWalkEntry)
               && REPLACEMENTS[LABEL_PAIRS_ENTRY] == reinterpret_cast<void*>(&PairsEntry)
               && REPLACEMENTS[LABEL_CONTACT_ENTRY] == reinterpret_cast<void*>(&ContactEntry)
               && REPLACEMENTS[LABEL_CHECK_ENTRY] == reinterpret_cast<void*>(&ModelUpdateEntry)
               && REPLACEMENTS[LABEL_TICK_ENTRY] == reinterpret_cast<void*>(&TickEntry)
               && REPLACEMENTS[LABEL_NODE_CLEARS_ENTRY] == reinterpret_cast<void*>(&NodeClearsEntry)
               && REPLACEMENTS[LABEL_LIST_WARM_ENTRY] == reinterpret_cast<void*>(&ListWarmEntry)
               && REPLACEMENTS[LABEL_PARTICLE_PASS] == reinterpret_cast<void*>(&ParticlePassEntry)
               && REPLACEMENTS[LABEL_PARTICLE_EPOCH] == reinterpret_cast<void*>(&ParticleEpochEntry)
               && REPLACEMENTS[LABEL_PARTICLE_SUM] == reinterpret_cast<void*>(&ParticleSumEntry)
               && REPLACEMENTS[LABEL_RIGID_WRITE_ENTRY] == reinterpret_cast<void*>(&RigidWriteEntry)
               && REPLACEMENTS[LABEL_LIGHT_FRAME_ENTRY] == reinterpret_cast<void*>(&LightFrameEntry)
               && REPLACEMENTS[LABEL_LIGHT_PLAIN_ENTRY] == reinterpret_cast<void*>(&LightPlainEntry)
               && REPLACEMENTS[LABEL_LIGHT_ANIMATED_ENTRY] == reinterpret_cast<void*>(&LightAnimatedEntry)
               && REPLACEMENTS[LABEL_LIGHT_DEFINITION_ENTRY] == reinterpret_cast<void*>(&LightDefinitionEntry)
               && REPLACEMENTS[LABEL_CAMERA_CHANGE_ENTRY] == reinterpret_cast<void*>(&CameraChangeEntry)
               && REPLACEMENTS[LABEL_SOLDIER_SUBMIT_ENTRY] == reinterpret_cast<void*>(&SoldierSubmitEntry)
               && REPLACEMENTS[LABEL_SKINNED_ADD_ENTRY] == reinterpret_cast<void*>(&SkinnedAddEntry)
               && REPLACEMENTS[LABEL_FORMATION_SORT_ENTRY] == reinterpret_cast<void*>(&FormationSortEntry)
               && REPLACEMENTS[LABEL_SKY_CUBE_FORMAT] == reinterpret_cast<void*>(&SkyCubeFormatHandler)
               && MID_SITE_GATES[LABEL_SKY_CUBE_FORMAT].word == &block.notices
               && MID_SITE_GATES[LABEL_SKY_CUBE_FORMAT].mask == NOTICE_CLEAN_SKY,
           "labels: each holds its own hook");
    Expect(LABEL_STEP_ENTRY == 2 && SITES[LABEL_STEP_ENTRY].row == ROW_CPU_PLACEMENT
               && SITES[ROW_BONE_FLUSH].label == LABEL_PACK_ENTRY && SITES[ROW_PASS_DRAW].label == LABEL_VIEW_DRAW_ENTRY
               && SITES[LABEL_UNIT_LOD_ENTRY].row == ROW_UNIT_LOD && SITES[LABEL_MODEL_LOD_ENTRY].row == ROW_MODEL_DETAIL
               && SITES[LABEL_GRASS_UPDATE_ENTRY].row == ROW_GRASS && SITES[LABEL_GRASS_DRAW_ENTRY].row == ROW_GRASS
               && SITES[LABEL_GRASS_CELL_ENTRY].row == ROW_GRASS_CELLS
               && SITES[LABEL_CAMPAIGN_TREE_ENTRY].row == ROW_CAMPAIGN_TREES
               && SITES[LABEL_SPRITE_DISTANCE].row == ROW_SPRITES
               && SITES[LABEL_EFFECT_WALK_ENTRY].row == ROW_PARALLEL_EFFECTS,
           "labels: the first sites are in row order");
    uint32_t shadow_sites = 0;
    for (const Site& site : SITES) {
      Expect((site.kind == SITE_PATCH)
                 == (site.row == ROW_SHADOW_MAP || site.row == ROW_SOUND_GUARD || site.row == ROW_STEP_PIECES_FIRST
                     || std::ranges::count(SKY_PATCHES, site.label, &CodePatch::label) != 0
                     || std::ranges::count(CODE_PATCHES, site.label, &CodePatch::label) != 0),
             "kinds: the patches are the shadow row's sites, the sound guard row's, the step pieces row's and the sky cube "
             "row's and the game code row's rewrites in place");
      shadow_sites += (site.row == ROW_SHADOW_MAP) ? 1 : 0;
    }
    Expect(shadow_sites == 7 && SITES[LABEL_SPRITE_DISTANCE].kind == SITE_MID
               && SITES[LABEL_HANDOVER_POINT_1].kind == SITE_MID && SITES[LABEL_HANDOVER_POINT_1].row == ROW_HAND_OVER
               && SITES[LABEL_HANDOVER_POINT_2].kind == SITE_MID && SITES[LABEL_HANDOVER_POINT_2].row == ROW_HAND_OVER
               && SITES[LABEL_HANDOVER_POINT_2].address == 0x574c8c && SITES[LABEL_HANDOVER_POINT_2].length == 11
               && (CORE_WANTED_DEFAULT & CORE_HAND_OVER_POINT_2) == 0
               && SITES[LABEL_PARTS_PROLOGUE].kind == SITE_CHECK && SITES[LABEL_PARTS_CALL].kind == SITE_CHECK
               && SITES[LABEL_ANIM_PAGES].kind == SITE_DATA && SITES[LABEL_ANIM_PAGES].row == ROW_ANIM_PAGES
               && REST_SITE_COUNT == HOOK_SITE_COUNT + 7 + 5 + 1 + 4 && REST_SITE_COUNT == FAKE_GAME_SITE_COUNT - shadow_sites,
           "kinds: the shadow row's 7 immediates, the sprite row's and the hand-over row's two mid-function sites (the "
           "second point's place and length, its bit not in the default), the soldier parts row's 2 check sites, the "
           "animation pages row's data site, the sound guard row's 5 patch sites, the step pieces row's one, the sky cube "
           "row's mid-function site and 4 patch sites, every other site of the fake game a hook");
  }

  // Site checks on the real sites' windows.
  for (const Site& site : SITES) {
    Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_NONE, "site: accepted with the shipped foreign table");
    for (const int64_t offset : {int64_t{-16}, int64_t{-1}, int64_t{site.length}, int64_t{site.length} + 15}) {
      *at(site.address + offset) ^= 0x5a;
      Expect(CheckSite(site, {}).refusal == REFUSAL_NEIGHBOUR, "site: a neighbour byte changed");
      *at(site.address + offset) ^= 0x5a;
    }
    *at(site.address + site.length - 1) ^= 0x5a;
    Expect(CheckSite(site, {}).refusal == REFUSAL_DIFFERS, "site: its own byte changed");
    *at(site.address + site.length - 1) ^= 0x5a;
    // Not for a data site: its window is all zero, the same one byte on (tests\elf_sites_test.cpp proves its address
    // by the game's instructions that name it).
    if (site.kind != SITE_DATA) {
      Site moved = site;
      ++moved.address;
      Expect(CheckSite(moved, {}).refusal != REFUSAL_NONE, "site: moved by one");
    }

    const auto foreign_at = [&](uint32_t address, uint8_t length, ForeignKind kind) {
      const std::array<Foreign, 1> entry = {{{.address = address, .length = length, .owner = OWNER_OTHER, .kind = kind}}};
      return CheckSite(site, entry);
    };
    const SiteCheck before = foreign_at(site.address - 8, 5, FOREIGN_RANGE);
    Expect(before.refusal == REFUSAL_FOREIGN && before.owner == OWNER_OTHER, "foreign: a patch 8 bytes before");
    Expect(foreign_at(site.address + site.length + 8, 5, FOREIGN_RANGE).refusal == REFUSAL_FOREIGN, "foreign: 8 bytes after");
    Expect(foreign_at(site.address + site.length + 17, 5, FOREIGN_RANGE).refusal == REFUSAL_NONE, "foreign: 17 bytes after");
    Expect(foreign_at(site.address - 16 - 5, 5, FOREIGN_RANGE).refusal == REFUSAL_NONE, "foreign: ends where the window starts");
    // Inside: the third byte, or the second of a 2-byte site (no site is one byte long).
    Expect(foreign_at(site.address + std::min(2, site.length - 1), 0, FOREIGN_TARGET).refusal == REFUSAL_FOREIGN,
           "foreign: a return target inside");
    Expect(foreign_at(site.address, 0, FOREIGN_TARGET).refusal == REFUSAL_NONE, "foreign: a target at the entry");
    Expect(foreign_at(site.address + site.length, 0, FOREIGN_TARGET).refusal == REFUSAL_NONE, "foreign: a target after");
  }

  // A hooked site: a second check sees the loader's jump. (The plugin's own hook step, its snapshot and the loader's
  // failures run through the DLL's init below.)
  {
    const Site& site = SITES[ROW_BONE_FLUSH];
    Expect(api.hook(site.address, site.window.data() + SITE_MARGIN, site.length, REPLACEMENTS[site.label]) != nullptr
               && CheckSite(site, {}).refusal == REFUSAL_DIFFERS,
           "apply: a second check sees our bytes");
  }

  // The patch kind: nothing to write, a write, the loader's refusal, and the way back.
  {
    write_game();
    const Site& site = SITES[LABEL_SHADOW_SIZE_MAX];
    const uint8_t* expect = site.window.data() + SITE_MARGIN;
    const std::array<float, 2> doubled = {4096.f, 4096.f};
    const auto* doubled_bytes = reinterpret_cast<const uint8_t*>(doubled.data());
    AppliedSite applied;
    Expect(ApplyPatch(api, site, nullptr, &applied) == REFUSAL_NONE && applied.applied && applied.original == nullptr
               && site_untouched(site) && SiteUnchanged(site, applied),
           "patch: nothing to write, the site is in with the game's bytes");
    Expect(RevertPatch(api, site, &applied) && !applied.applied && site_untouched(site), "patch: out again, nothing to put back");
    failing_patch_calls = 1u << 0;
    applied = {};
    Expect(ApplyPatch(api, site, doubled_bytes, &applied) == REFUSAL_WRITE_FAILED && !applied.applied && site_untouched(site),
           "patch: the loader's refusal leaves the game's bytes");
    lying_patch_calls = 1u << 0;
    Expect(ApplyPatch(api, site, doubled_bytes, &applied) == REFUSAL_WRITE_FAILED && !applied.applied
               && site_untouched(site) && lying_patch_calls == 0,
           "patch: a loader that says written and wrote nothing is a failed write");
    Expect(ApplyPatch(api, site, doubled_bytes, &applied) == REFUSAL_NONE && applied.applied
               && std::memcmp(at(site.address), doubled_bytes, site.length) == 0 && SiteUnchanged(site, applied),
           "patch: written, snapshot of the new bytes");
    Expect(CheckSite(site, {}).refusal == REFUSAL_DIFFERS, "patch: a second check sees our bytes");
    Expect(CheckSite(SITES[LABEL_SHADOW_EXTRA_HIGH], {}).refusal == REFUSAL_NEIGHBOUR,
           "patch: a written size lies in the next cascade site's window (why every site is checked first)");
    *at(site.address + 3) ^= 1;
    Expect(!SiteUnchanged(site, applied), "patch: a later change is seen");
    *at(site.address + 3) ^= 1;
    Expect(RevertPatch(api, site, &applied) && !applied.applied && site_untouched(site)
               && std::memcmp(at(site.address), expect, site.length) == 0,
           "patch: the way back puts the game's bytes in again");
    Expect(ApplyPatch(api, site, doubled_bytes, &applied) == REFUSAL_NONE, "patch: written again");
    lying_patch_calls = 1u << 0;
    Expect(!RevertPatch(api, site, &applied) && !applied.applied && lying_patch_calls == 0
               && std::memcmp(at(site.address), doubled_bytes, site.length) == 0,
           "patch: a way back the loader says it wrote and did not is reported, the site keeps our bytes");
    failing_patch_calls = 1u << 0;
    Expect(!RevertPatch(api, site, &applied) && !applied.applied && !site_untouched(site),
           "patch: a refused way back is reported, the site counts as out");
  }

  // The data kind: nothing to store, and a value stored directly (no call of the loader's).
  {
    write_game();
    const Site& site = SITES[LABEL_ANIM_PAGES];
    const uint32_t pages = 32;
    AppliedSite applied;
    ApplyData(site, nullptr, &applied);
    Expect(applied.applied && applied.original == nullptr && site_untouched(site) && SiteUnchanged(site, applied),
           "data: nothing to store, the site is in with the game's zero");
    applied = {};
    // Both of the loader's writes would refuse their next call: a data value does not go through them.
    failing_patch_calls = 1u << 0;
    failing_hook_calls = 1u << 0;
    ApplyData(site, reinterpret_cast<const uint8_t*>(&pages), &applied);
    Expect(applied.applied && std::memcmp(at(site.address), &pages, sizeof(pages)) == 0 && SiteUnchanged(site, applied)
               && failing_patch_calls == 1u << 0 && failing_hook_calls == 1u << 0,
           "data: stored directly, snapshot of the value");
    failing_patch_calls = 0;
    failing_hook_calls = 0;
    Expect(CheckSite(site, {}).refusal == REFUSAL_DIFFERS, "data: a second check sees the stored value");
    *at(site.address) ^= 1;
    Expect(!SiteUnchanged(site, applied), "data: a later change is seen");
    write_game();
    *at(site.address - 1) = 1;
    Expect(CheckSite(site, {}).refusal == REFUSAL_NEIGHBOUR, "data: a neighbour that is not zero refuses");
  }

  // The check kind: compared like any site, then in with the game's bytes; nothing is written.
  {
    write_game();
    Site site = SITES[LABEL_PACK_ENTRY];
    site.kind = SITE_CHECK;
    AppliedSite applied;
    Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_NONE && ApplyPatch(api, site, nullptr, &applied) == REFUSAL_NONE
               && applied.applied && applied.original == nullptr && site_untouched(site) && SiteUnchanged(site, applied),
           "check: accepted, in with the game's bytes");
    Expect(RevertPatch(api, site, &applied) && !applied.applied && site_untouched(site), "check: out again, nothing to put back");
    *at(site.address + 1) ^= 1;
    Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_DIFFERS, "check: its own byte changed");
    *at(site.address + 1) ^= 1;
  }

  // The stack-check rule: the windows hold its result.
  {
    constexpr std::array<uint8_t, 16> before = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x64,
                                                0x48, 0x8b, 0x04, 0x25, 0x28, 0x00, 0x00, 0x00};
    constexpr std::array<uint8_t, 9> left_alone = {0x64, 0x48, 0x8b, 0x04, 0x25, 0x30, 0x00, 0x00, 0x00};
    std::memcpy(at(RULE_SITE - 16), before.data(), before.size());
    std::memcpy(at(RULE_SITE), SITES[0].window.data() + SITE_MARGIN, 5);
    std::memcpy(at(RULE_SITE + 5), left_alone.data(), left_alone.size());
    Site site = {.address = static_cast<uint32_t>(RULE_SITE), .length = 5, .row = ROW_BONE_FLUSH, .label = LABEL_PACK_ENTRY};
    std::memcpy(site.window.data(), at(RULE_SITE - SITE_MARGIN), (2 * SITE_MARGIN) + 5);
    site.window[7] = 0x65;
    Expect(CheckSite(site, {}).refusal == REFUSAL_NEIGHBOUR, "stack rule: the raw file bytes differ from the window");
    Expect(ApplyStackRule(at(RULE_SITE - 16), at(RULE_SITE + 16 + 5)) == 1, "stack rule: one read rewritten");
    Expect(CheckSite(site, {}).refusal == REFUSAL_NONE, "stack rule: the rewritten bytes match");
  }

  // The hook bodies, called through the real sites as the game calls them.
  auto* pack_record = reinterpret_cast<PackRecord*>(PACK_RECORD);
  auto* draw_record = reinterpret_cast<DrawRecord*>(DRAW_RECORD);
  const auto pack = reinterpret_cast<PackFn>(SITES[ROW_BONE_FLUSH].address);
  const auto draw = reinterpret_cast<ViewDrawFn>(SITES[ROW_PASS_DRAW].address);
  auto* step_record = reinterpret_cast<StepRecord*>(STEP_RECORD);
  const auto step = reinterpret_cast<TaskExecuteFn>(SITES[ROW_CPU_PLACEMENT].address);
  std::array<uint64_t, (STEP_TASK_FIELD / sizeof(uint64_t)) + 1> task = {};
  task.back() = 0x7a5c;
  const auto step_once = [&] {
    step_record->task_field = 0;
    return step(task.data()) == reinterpret_cast<void*>(STEP_RESULT) && step_record->task_field == task.back();
  };
  const auto default_cpu_sets = [] {
    std::array<ULONG, 256> ids = {};
    ULONG count = 0;
    GetProcessDefaultCpuSets(GetCurrentProcess(), ids.data(), static_cast<ULONG>(ids.size()), &count);
    return std::pair{ids, count};
  };
  const auto core_state_of = [](const Block* shared) {
    return static_cast<uint32_t>(shared->core_status.load() >> CORE_STATE_SHIFT) & CORE_FIELD_MASK;
  };
  const auto pack_once = [&] {
    uint32_t cursor = 0;
    uint32_t written = 0;
    const bool result = pack(reinterpret_cast<void*>(0x1111), reinterpret_cast<void*>(0x2222), true,
                             reinterpret_cast<void*>(0x4444), 0x5555, &cursor, 0x7777, &written);
    return result && pack_record->arguments[0] == 0x1111 && pack_record->arguments[1] == 0x2222
           && (pack_record->arguments[2] & 0xff) == 1 && pack_record->arguments[3] == 0x4444
           && static_cast<uint32_t>(pack_record->arguments[4]) == 0x5555
           && pack_record->arguments[5] == reinterpret_cast<uint64_t>(&cursor)
           && static_cast<uint32_t>(pack_record->arguments[6]) == 0x7777
           && pack_record->arguments[7] == reinterpret_cast<uint64_t>(&written);
  };
  std::array<void*, VIEW_KIND_SLOT + 1> slots = {};
  slots[VIEW_KIND_SLOT] = reinterpret_cast<void*>(&FakeViewKind);
  FakeView view = {.vtable = slots.data(), .kind = 7};
  auto* unit_lod_record = reinterpret_cast<UnitLodRecord*>(UNIT_LOD_RECORD);
  auto* model_lod_record = reinterpret_cast<ModelLodRecord*>(MODEL_LOD_RECORD);
  const auto rest_pack = reinterpret_cast<PackFn>(REST_PACK_RETURN - 5 - CALLER_CALL_OFFSET);
  const auto unit_lod = reinterpret_cast<UnitLodFn>(CALLER_THUNKS);
  const auto model_lod = reinterpret_cast<ModelLodFn>(CALLER_THUNKS + 0x100);
  const auto forget_callee_saved = [&] { std::memset(at(CALLER_SAVED), 0, sizeof(CALLER_SENTINELS)); };
  const auto callee_saved_kept = [&] {
    return std::memcmp(at(CALLER_SAVED), CALLER_SENTINELS.data(), sizeof(CALLER_SENTINELS)) == 0;
  };
  const auto same_bits = [](float left, float right) { return std::memcmp(&left, &right, sizeof(left)) == 0; };
  // The game's 18 distances: plain values, a NaN, a huge one and an infinity.
  const std::array<float, 18> game_distances = {
      120.f, 240.f, 360.f, 480.f, 5.f, 6.f, std::numeric_limits<float>::quiet_NaN(), 8.f, 900.f,
      1000.f, 1100.f, 1200.f, 13.f, 14.f, 15.f, 3.0e38f, 10000.f, std::numeric_limits<float>::infinity()};
  // Whole registers: the high halves must reach the game too. `fourth`'s low byte picks the game's first branch.
  const std::array<uint64_t, 4> lod_settings = {0x1111000000000003, 0x2222000000000004, 0x3333000000000005, 0x4444000000000000};
  std::array<float, 18> lod_table = {};
  // One call through the fake game's caller; true when the function got its arguments and the caller its result.
  const auto unit_lod_once = [&](uint64_t fourth_low_byte) {
    forget_callee_saved();
    unit_lod_record->distances = game_distances;
    unit_lod_record->return_address = 0;
    lod_table = {};
    const float* result = unit_lod(lod_table.data(), reinterpret_cast<void*>(0x7777), lod_settings[0], lod_settings[1],
                                   lod_settings[2], lod_settings[3] | fourth_low_byte);
    return result == lod_table.data() && callee_saved_kept()
           && unit_lod_record->arguments
                  == std::array<uint64_t, 6>{reinterpret_cast<uint64_t>(lod_table.data()), 0x7777, lod_settings[0],
                                             lod_settings[1], lod_settings[2], lod_settings[3] | fourth_low_byte};
  };
  std::array<uint8_t, 0x60> lod_entry = {};
  uint64_t next_lod = 0;
  const auto model_lod_once = [&](float distance_squared) {
    forget_callee_saved();
    next_lod = 0x5a5a;
    model_lod_record->return_address = 0;
    const void* result = model_lod(lod_entry.data(), &next_lod, distance_squared);
    // The game's own first instructions ran (they clear the next-LOD slot) and it got both pointers.
    return result == lod_entry.data() && callee_saved_kept() && next_lod == 0
           && model_lod_record->entry == reinterpret_cast<uint64_t>(lod_entry.data())
           && model_lod_record->next_lod == reinterpret_cast<uint64_t>(&next_lod);
  };
  const auto set_scale = [](Block* shared, uint32_t scale, float value) {
    shared->scales[scale].store(value);
    if (value == NEUTRAL_SCALES[scale]) {
      shared->scales_active.fetch_and(~(1u << scale));
    } else {
      shared->scales_active.fetch_or(1u << scale);
    }
  };
  std::array<uint8_t, 0x40> node = {};
  const auto draw_once = [&] {
    draw(node.data(), reinterpret_cast<void*>(0x2222), &view);
    return draw_record->arguments[0] == reinterpret_cast<uint64_t>(node.data()) && draw_record->arguments[1] == 0x2222
           && draw_record->arguments[2] == reinterpret_cast<uint64_t>(&view);
  };
  // The fake scrub for the grass and campaign tree rows: a model node with four models (0: a grass clump with LODs at
  // 50 and 100 m, 1: a plant with a LOD at 20 m and a switched-off one at 1000 m, 2: a campaign tree with one LOD at
  // 300 m, 3: no LODs), a scene with its camera at (10, 20, 30), and the scrub (radius 200 m, bias 200) whose two slots
  // are the models 0 and 1.
  constexpr std::array<float, 5> GAME_LODS = {2500.f, 10000.f, 400.f, 1.0e6f, 90000.f};
  std::array<std::array<uint8_t, 0x60>, 5> lod_entries = {};
  std::array<uint8_t*, 2> clump_lods = {lod_entries[0].data(), lod_entries[1].data()};
  std::array<uint8_t*, 2> plant_lods = {lod_entries[2].data(), lod_entries[3].data()};
  std::array<uint8_t*, 1> tree_lods = {lod_entries[4].data()};
  std::array<std::array<uint8_t, 0x50>, 4> models = {};
  std::array<uint8_t*, 4> model_list = {models[0].data(), models[1].data(), models[2].data(), models[3].data()};
  std::array<uint8_t, 0xea0> model_node = {};
  std::array<uintptr_t, SCENE_CAMERA_SLOT + 1> scene_slots = {};
  std::array<uintptr_t, CAMERA_POSITION_SLOT + 1> camera_slots = {};
  std::array<uint8_t, 0xa0> scene = {};
  std::array<uint32_t, 2> scrub_slots = {0, 1};
  std::array<uint8_t, 0x100> scrub = {};
  const std::array<float, 3> camera_position = {10.f, 20.f, 30.f};
  const auto put = [](uint8_t* object, size_t offset, auto value) { std::memcpy(object + offset, &value, sizeof(value)); };
  const auto reset_scrub = [&] {
    for (size_t entry = 0; entry < lod_entries.size(); ++entry) {
      lod_entries[entry] = {};
      put(lod_entries[entry].data(), model_lods::LOD_DISTANCE_SQUARED, GAME_LODS[entry]);
      lod_entries[entry][model_lods::LOD_ENABLED] = ((entry == 3) ? 0 : 1);
    }
    models = {};
    put(models[0].data(), model_lods::MODEL_LOD_COUNT, uint32_t{2});
    put(models[0].data(), model_lods::MODEL_LODS, clump_lods.data());
    put(models[1].data(), model_lods::MODEL_LOD_COUNT, uint32_t{2});
    put(models[1].data(), model_lods::MODEL_LODS, plant_lods.data());
    put(models[2].data(), model_lods::MODEL_LOD_COUNT, uint32_t{1});
    put(models[2].data(), model_lods::MODEL_LODS, tree_lods.data());
    model_node = {};
    put(model_node.data(), model_lods::NODE_MODEL_COUNT, static_cast<uint32_t>(model_list.size()));
    put(model_node.data(), model_lods::NODE_MODELS, model_list.data());
    put(model_node.data(), NODE_SCENE, scene.data());
    scene_slots[SCENE_CAMERA_SLOT] = GET_SCENE_CAMERA;
    camera_slots[CAMERA_POSITION_SLOT] = GET_CAMERA_POSITION;
    scene = {};
    put(scene.data(), 0, scene_slots.data());
    put(scene.data(), SCENE_CAMERA, camera_slots.data());
    put(scene.data(), SCENE_CAMERA + CAMERA_POSITION, camera_position);
    scrub = {};
    put(scrub.data(), SCRUB_RADIUS, int32_t{200});
    put(scrub.data(), SCRUB_BIAS, 200.f);
    put(scrub.data(), SCRUB_NODE, model_node.data());
    put(scrub.data(), SCRUB_SLOT_COUNT, static_cast<uint32_t>(scrub_slots.size()));
    put(scrub.data(), SCRUB_SLOTS, scrub_slots.data());
  };
  const auto lods_are = [&](const std::array<float, 5>& expected) {
    for (size_t entry = 0; entry < lod_entries.size(); ++entry) {
      if (std::memcmp(lod_entries[entry].data() + model_lods::LOD_DISTANCE_SQUARED, &expected[entry], sizeof(float)) != 0) return false;
    }
    return true;
  };
  const auto scrub_holds = [&](int32_t radius, float bias) {
    return std::memcmp(scrub.data() + SCRUB_RADIUS, &radius, sizeof(radius)) == 0
           && std::memcmp(scrub.data() + SCRUB_BIAS, &bias, sizeof(bias)) == 0;
  };
  auto* grass_update_record = reinterpret_cast<GrassUpdateRecord*>(GRASS_UPDATE_RECORD);
  auto* grass_draw_record = reinterpret_cast<GrassDrawRecord*>(GRASS_DRAW_RECORD);
  auto* grass_cell_record = reinterpret_cast<GrassCellRecord*>(GRASS_CELL_RECORD);
  auto* campaign_tree_record = reinterpret_cast<CampaignTreeRecord*>(CAMPAIGN_TREE_RECORD);
  const auto grass_update = reinterpret_cast<GrassUpdateFn>(GRASS_UPDATE_CALL - CALLER_CALL_OFFSET);
  const auto grass_draw = reinterpret_cast<GrassDrawFn>(GRASS_DRAW_CALL - CALLER_CALL_OFFSET);
  const auto grass_cell = reinterpret_cast<GrassCellFn>(GRASS_CELL_CALLER);
  const auto campaign_tree = reinterpret_cast<CampaignTreeFn>(CAMPAIGN_TREE_CALL - CALLER_CALL_OFFSET);
  // One update through the fake game's caller; true when the game's update ran as a tail call, with the scrub, and saw
  // the radius and the bias the scrub holds now.
  const auto grass_update_once = [&] {
    forget_callee_saved();
    grass_update_record->return_address = 0;
    grass_update(scrub.data());
    return callee_saved_kept() && grass_update_record->scrub == reinterpret_cast<uint64_t>(scrub.data())
           && grass_update_record->return_address == GRASS_UPDATE_CALL + 5
           && std::memcmp(&grass_update_record->radius, scrub.data() + SCRUB_RADIUS, 2 * sizeof(uint32_t)) == 0;
  };
  // One instance of model `index`, `distance` metres from the camera; true when the game's draw ran as a tail call with
  // its whole registers (`reaches_game`), or did not run at all.
  // The same through the caller whose call sits at `call` (the class is the caller's function), of `draw_node`.
  const auto draw_from = [&](uintptr_t call, const uint8_t* draw_node, uint32_t index, float distance, float bias,
                             bool reaches_game) {
    forget_callee_saved();
    const uint32_t calls_before = grass_draw_record->calls;
    grass_draw_record->arguments = {};
    grass_draw_record->return_address = 0;
    std::array<float, 12> transform = {};
    transform[3] = camera_position[0] + distance;
    transform[7] = camera_position[1];
    transform[11] = camera_position[2];
    std::array<uint8_t, 0x20> params = {};
    put(params.data(), PARAMS_BIAS, bias);
    reinterpret_cast<GrassDrawFn>(call - CALLER_CALL_OFFSET)(draw_node, &index, transform.data(), reinterpret_cast<void*>(0x4444),
                                                             params.data(), 0x6666000000000001);
    if (!reaches_game) return callee_saved_kept() && grass_draw_record->calls == calls_before;
    return callee_saved_kept() && grass_draw_record->calls == calls_before + 1 && grass_draw_record->return_address == call + 5
           && grass_draw_record->arguments
                  == std::array<uint64_t, 6>{reinterpret_cast<uint64_t>(draw_node), reinterpret_cast<uint64_t>(&index),
                                             reinterpret_cast<uint64_t>(transform.data()), 0x4444,
                                             reinterpret_cast<uint64_t>(params.data()), 0x6666000000000001};
  };
  const auto grass_draw_once = [&](uint32_t index, float distance, float bias, bool reaches_game) {
    return draw_from(GRASS_DRAW_CALL, model_node.data(), index, distance, bias, reaches_game);
  };
  // From the grass cell loop: its one call's return address (the game's 0x33fd9a4).
  const auto cell_draw_once = [&](const uint8_t* draw_node, uint32_t index, float distance, float bias, bool reaches_game) {
    return draw_from(CELL_LOOP_DRAW_CALL, draw_node, index, distance, bias, reaches_game);
  };
  // One cell whose records have these slots; true when the game's loop ran as a tail call with the registers and the
  // clip state as they came and `expected` as its radius squared, bit for bit.
  const auto grass_cell_once = [&](const uint8_t* cell_scrub, std::initializer_list<uint8_t> record_slots, float radius_squared,
                                   float expected) {
    std::vector<uint8_t> records(record_slots.size() * RECORD_BYTES);
    for (size_t record = 0; record < record_slots.size(); ++record) {
      records[(record * RECORD_BYTES) + RECORD_SLOT] = record_slots.begin()[record];
    }
    std::array<uint8_t, 0x30> cell = {};
    put(cell.data(), CELL_RECORD_COUNT, static_cast<uint32_t>(record_slots.size()));
    put(cell.data(), CELL_RECORDS, records.data());
    const CellClip clip = {{0x1111111111111111, 0x2222222222222222, 0x3333333333333333, 0x4444444444444444,
                            0x5555555555555555, 0x6666666666666666}};
    const uint32_t calls_before = grass_cell_record->calls;
    grass_cell_record->return_address = 0;
    grass_cell_record->clip = {};
    grass_cell(cell_scrub, cell.data(), camera_position.data(), clip, radius_squared, 0x7777000000000001);
    return grass_cell_record->calls == calls_before + 1 && grass_cell_record->return_address == GRASS_CELL_CALL + 5
           && same_bits(grass_cell_record->radius_squared, expected) && grass_cell_record->clip == clip.state
           && grass_cell_record->arguments
                  == std::array<uint64_t, 4>{reinterpret_cast<uint64_t>(cell_scrub), reinterpret_cast<uint64_t>(cell.data()),
                                             reinterpret_cast<uint64_t>(camera_position.data()), 0x7777000000000001};
  };
  // One campaign tree (model 2); true when the game's draw ran as a tail call with its registers and both floats, and
  // its result came back.
  const auto campaign_tree_once = [&] {
    forget_callee_saved();
    const uint32_t tree = 2;
    const uint32_t calls_before = campaign_tree_record->calls;
    campaign_tree_record->return_address = 0;
    const void* result = campaign_tree(model_node.data(), &tree, reinterpret_cast<void*>(0x3333), 0x4444000000000004,
                                       0x5555000000000005, 0x6666000000000006, 1.25f, -7.5f);
    return result == campaign_tree_record && callee_saved_kept() && campaign_tree_record->calls == calls_before + 1
           && campaign_tree_record->return_address == CAMPAIGN_TREE_CALL + 5
           && same_bits(campaign_tree_record->first_float, 1.25f) && same_bits(campaign_tree_record->second_float, -7.5f)
           && campaign_tree_record->arguments
                  == std::array<uint64_t, 6>{reinterpret_cast<uint64_t>(model_node.data()), reinterpret_cast<uint64_t>(&tree),
                                             0x3333, 0x4444000000000004, 0x5555000000000005, 0x6666000000000006};
  };
  // Every path of the bodies, through the given block (this exe's hooks.hpp copy or a DLL copy's).
  const auto expect_hook_bodies = [&](Block* shared) {
    active_block = shared;
    *pack_record = {};
    *draw_record = {};
    *step_record = {};
    before_pack_calls = 0;
    pass_begin_calls = 0;
    pass_end_calls = 0;
    shared->hooks_wanted.store(0);
    shared->callbacks.store(nullptr);

    Expect(pack_once() && pack_record->calls == 1 && before_pack_calls == 0, "pack: bit clear, original with its arguments");
    Expect(Logged("PACK_ENTRY: first call") && !Logged("VIEW_DRAW_ENTRY: first call"), "pack: its own first-call line only");
    shared->hooks_wanted.store(RowBit(ROW_BONE_FLUSH));
    Expect(pack_once() && pack_record->calls == 2 && before_pack_calls == 0, "pack: no callbacks registered");
    shared->callbacks.store(&CALLBACKS);
    Expect(pack_once() && pack_record->calls == 3 && before_pack_calls == 1, "pack: before_pack, then the original");
    Expect(shared->calls_in_flight.load() == 0, "pack: guard closed");

    view.kind = 7;
    node[NODE_ENABLED_OFFSET] = 1;
    Expect(draw_once() && draw_record->calls == 1 && pass_begin_calls == 0, "draw: bit clear");
    shared->hooks_wanted.store(RowBit(ROW_BONE_FLUSH) | RowBit(ROW_PASS_DRAW));
    shared->callbacks.store(nullptr);
    Expect(draw_once() && draw_record->calls == 2 && pass_begin_calls == 0, "draw: bit set, no callbacks registered");
    shared->callbacks.store(&CALLBACKS);
    node[NODE_ENABLED_OFFSET] = 0;
    Expect(draw_once() && draw_record->calls == 3 && pass_begin_calls == 0, "draw: a disabled node never reaches the add-on");
    node[NODE_ENABLED_OFFSET] = 1;
    next_action = PASS_SKIP;
    draw(node.data(), nullptr, &view);
    Expect(draw_record->calls == 3 && pass_begin_calls == 1 && last_kind == 7 && pass_end_calls == 0, "draw: skipped");
    next_action = PASS_DRAW;
    Expect(draw_once() && draw_record->calls == 4 && pass_begin_calls == 2 && pass_end_calls == 0, "draw: drawn");
    next_action = PASS_DRAW_MEASURED;
    view.kind = 9;
    Expect(draw_once() && draw_record->calls == 5 && pass_end_calls == 1 && end_measure_ok && last_kind == 9,
           "draw: measured, PassMeasure round trip");
    swap_in_begin = &OTHER_CALLBACKS;
    Expect(draw_once() && draw_record->calls == 6 && pass_begin_calls == 4 && pass_end_calls == 1,
           "draw: another Callbacks registered between begin and end, no end");
    swap_in_begin = nullptr;
    shared->callbacks.store(&CALLBACKS);
    Expect(draw_once() && pass_end_calls == 2 && shared->calls_in_flight.load() == 0, "draw: measured again, guard closed");
    Expect(Logged("VIEW_DRAW_ENTRY: first call"), "draw: first-call line");
    shared->hooks_wanted.store(0);
    shared->callbacks.store(nullptr);

    // The rest pack: the same hook, called from the game's second pack call, leaves its sticky notice.
    {
      uint32_t cursor = 0;
      const uint32_t packs_before = pack_record->calls;
      forget_callee_saved();
      Expect(shared->notices.load() == 0, "rest pack: no notice from the first pack's calls");
      Expect(rest_pack(reinterpret_cast<void*>(0x1111), reinterpret_cast<void*>(0x2222), true, reinterpret_cast<void*>(0x4444),
                       0x5555, &cursor, 0, nullptr)
                 && pack_record->calls == packs_before + 1 && pack_record->arguments[0] == 0x1111 && callee_saved_kept()
                 && shared->notices.load() == NOTICE_REST_PACK,
             "rest pack: the notice bit, and the game's pack still runs");
      Expect(pack_once() && shared->notices.load() == NOTICE_REST_PACK, "rest pack: the bit stays");
    }

    // The unit LOD table. Neutral: the game's call as it came (its return address is the caller's, so no frame of ours),
    // its 18 floats bit for bit. Active: only the entries whose own bit is set change.
    *unit_lod_record = {};
    Expect(!Logged("UNIT_LOD_ENTRY: first call") && unit_lod_once(1) && unit_lod_record->calls == 1
               && Logged("UNIT_LOD_ENTRY: first call"),
           "unit lod: neutral, the game's function with its whole registers, its result back, its own first-call line");
    Expect(unit_lod_record->return_address == UNIT_LOD_CALL + 5
               && std::memcmp(lod_table.data(), game_distances.data(), sizeof(lod_table)) == 0,
           "unit lod: neutral is a tail call and the game's bits");
    Expect(unit_lod_once(0) && unit_lod_record->return_address == UNIT_LOD_CALL + 5
               && std::memcmp(lod_table.data(), game_distances.data(), sizeof(lod_table)) == 0,
           "unit lod: neutral on the game's other branch");
    // A scale without its bit is not applied; a bit of another row leaves this one neutral.
    shared->scales[3].store(2.f);
    set_scale(shared, SCALE_MODEL_DETAIL, 0.25f);
    Expect(unit_lod_once(1) && unit_lod_record->return_address == UNIT_LOD_CALL + 5
               && std::memcmp(lod_table.data(), game_distances.data(), sizeof(lod_table)) == 0,
           "unit lod: another row's bit and a scale without its bit change nothing");
    shared->scales[3].store(1.f);
    set_scale(shared, SCALE_MODEL_DETAIL, 1.f);
    set_scale(shared, 0, 8.f);
    set_scale(shared, 6, 2.f);
    set_scale(shared, 12, 0.5f);
    set_scale(shared, 15, 8.f);
    set_scale(shared, 16, 0.f);
    {
      const bool called = unit_lod_once(1);
      bool entries_ok = true;
      for (size_t index = 0; index < lod_table.size(); ++index) {
        float expected = game_distances[index];
        if (index == 0) expected = game_distances[index] * 8.f;
        if (index == 12) expected = game_distances[index] * 0.5f;
        if (index == 15) expected = FLT_MAX;
        if (index == 16) expected = 0.f;
        // Entry 6 is the game's NaN x 2: still its NaN.
        entries_ok = entries_ok && same_bits(lod_table[index], expected);
      }
      Expect(called && entries_ok && unit_lod_record->calls == 4 && unit_lod_record->return_address != UNIT_LOD_CALL + 5,
             "unit lod: active, min(distance x scale, FLT_MAX) on the entries with a bit, the others the game's bits");
    }
    for (const uint32_t scale : {0u, 6u, 12u, 15u, 16u}) {
      set_scale(shared, scale, 1.f);
    }
    Expect(shared->scales_active.load() == 0 && unit_lod_once(1) && unit_lod_record->return_address == UNIT_LOD_CALL + 5
               && std::memcmp(lod_table.data(), game_distances.data(), sizeof(lod_table)) == 0,
           "unit lod: back at 1x, the game's bits again");
    // The sprite shadows row's switch (pkgb_addendum_s0c.md R01), with the test's own copy of the hooks (the DLL's
    // row is out on this fake game; tests\game_code_test.cpp has it): on only while entry 16 is scaled to 0 with
    // its bit, stored on the neutral path too, and not at all without the row.
    if (shared == &block) {
      uint8_t guard_switch = 0xee;
      shadow_guard_switch = &guard_switch;
      Expect(unit_lod_once(1) && guard_switch == 0 && unit_lod_record->return_address == UNIT_LOD_CALL + 5,
             "shadow switch: neutral, off, still a tail call");
      set_scale(shared, 16, 0.f);
      Expect(unit_lod_once(1) && guard_switch == 1 && lod_table[16] == 0.f, "shadow switch: entry 16 at 0, on");
      set_scale(shared, 16, 0.5f);
      Expect(unit_lod_once(1) && guard_switch == 0, "shadow switch: entry 16 scaled but not to 0, off");
      set_scale(shared, 16, 0.f);
      set_scale(shared, 0, 8.f);
      shared->scales_active.fetch_and(~(1u << 16));
      Expect(unit_lod_once(1) && guard_switch == 0 && same_bits(lod_table[16], game_distances[16]),
             "shadow switch: 0 without its bit beside another entry's scale, off");
      shared->scales_active.fetch_or(1u << 16);
      Expect(unit_lod_once(1) && guard_switch == 1, "shadow switch: the bit back, on");
      // A guard site or its held code changed after init: off for as long as the row is in rows_changed.
      shared->rows_changed.fetch_or(RowBit(ROW_SPRITE_SHADOWS));
      Expect(unit_lod_once(1) && guard_switch == 0 && lod_table[16] == 0.f && unit_lod_once(1) && guard_switch == 0,
             "shadow switch: the row changed after init, off and it stays off (entry 16 still scaled)");
      shared->rows_changed.fetch_and(~RowBit(ROW_SPRITE_SHADOWS));
      shared->rows_changed.fetch_or(RowBit(ROW_UNIT_LOD));
      Expect(unit_lod_once(1) && guard_switch == 1, "shadow switch: another row's change leaves it on");
      shared->rows_changed.fetch_and(~RowBit(ROW_UNIT_LOD));
      set_scale(shared, 0, 1.f);
      // Entry 16 alone: the row's change with no other scale active.
      shared->rows_changed.fetch_or(RowBit(ROW_SPRITE_SHADOWS));
      Expect(unit_lod_once(1) && guard_switch == 0, "shadow switch: the row changed, off with entry 16's scale alone");
      shared->rows_changed.fetch_and(~RowBit(ROW_SPRITE_SHADOWS));
      Expect(unit_lod_once(1) && guard_switch == 1, "shadow switch: the change gone, on again");
      set_scale(shared, 16, 1.f);
      Expect(unit_lod_once(1) && guard_switch == 0 && shared->scales_active.load() == 0,
             "shadow switch: back at 1x on the neutral path, off");
      shadow_guard_switch = nullptr;
      guard_switch = 0xee;
      set_scale(shared, 16, 0.f);
      Expect(unit_lod_once(1) && guard_switch == 0xee, "shadow switch: without the row nothing is stored");
      set_scale(shared, 16, 1.f);
    }

    // The model LOD pick: only the distance changes, and only with its bit; always a tail call.
    *model_lod_record = {};
    Expect(!Logged("MODEL_LOD_ENTRY: first call") && model_lod_once(1234.5f) && model_lod_record->calls == 1
               && same_bits(model_lod_record->distance_squared, 1234.5f) && model_lod_record->return_address == MODEL_LOD_CALL + 5
               && Logged("MODEL_LOD_ENTRY: first call"),
           "model lod: neutral, the game's pick as it came, its own first-call line");
    shared->scales[SCALE_MODEL_DETAIL].store(0.25f);
    set_scale(shared, 0, 8.f);
    Expect(model_lod_once(1234.5f) && same_bits(model_lod_record->distance_squared, 1234.5f)
               && model_lod_record->return_address == MODEL_LOD_CALL + 5,
           "model lod: another row's bit and a scale without its bit change nothing");
    set_scale(shared, 0, 1.f);
    set_scale(shared, SCALE_MODEL_DETAIL, 0.25f);
    Expect(model_lod_once(1234.5f) && same_bits(model_lod_record->distance_squared, 1234.5f * 0.25f)
               && model_lod_record->return_address == MODEL_LOD_CALL + 5 && model_lod_record->calls == 3,
           "model lod: active, the distance x the scale, still a tail call");
    set_scale(shared, SCALE_MODEL_DETAIL, 1.f);
    Expect(model_lod_once(1234.5f) && same_bits(model_lod_record->distance_squared, 1234.5f) && shared->scales_active.load() == 0,
           "model lod: back at 1x");

    // The soldier parts row: the pick called by the fake rigid model add, whose own caller's return address the hook
    // reads from that function's frame. A caller inside one of the two part functions is the soldier-part class and
    // takes scale 25 while its bit is set; every other pick, and every pick with the bit clear, follows Model Detail.
    {
      constexpr float KEY = 1234.5f;
      constexpr uintptr_t REST_RETURN = CALLER_THUNKS + 0x600 + CALLER_CALL_OFFSET + 5;
      // One rigid add from a caller whose call returns to `return_address`; true when the pick got the entry and
      // `expected` as its distance from the rigid add's own call, and the add's caller its result and registers.
      const auto rigid_add_from = [&](uintptr_t return_address, float expected) {
        forget_callee_saved();
        *model_lod_record = {};
        next_lod = 0;
        const void* result =
            reinterpret_cast<RigidAddFn>(WriteCaller(return_address - 5, SITES[LABEL_PARTS_PROLOGUE].address))(
                1, 2, 3, 4, 5, lod_entry.data(), 0.f, KEY);
        return result == lod_entry.data() && callee_saved_kept() && model_lod_record->calls == 1
               && model_lod_record->entry == reinterpret_cast<uint64_t>(lod_entry.data())
               && model_lod_record->return_address == RIGID_ADD_PICK_RETURN
               && same_bits(model_lod_record->distance_squared, expected);
      };
      const uint32_t rows_applied_before = shared->rows_applied;
      shared->rows_applied |= RowBit(ROW_SOLDIER_PARTS);
      Expect(shared->scales[SCALE_SOLDIER_PARTS].load() == 0.f && rigid_add_from(0x33e66cf, KEY)
                 && rigid_add_from(REST_RETURN, KEY),
             "soldier parts: neutral, the game's distance for a part's pick and another's");
      set_scale(shared, SCALE_MODEL_DETAIL, 0.25f);
      Expect(rigid_add_from(0x33e66cf, KEY * 0.25f) && rigid_add_from(0x33ed137, KEY * 0.25f)
                 && rigid_add_from(REST_RETURN, KEY * 0.25f),
             "soldier parts: bit clear, every pick follows Model Detail");
      set_scale(shared, SCALE_SOLDIER_PARTS, 0.015625f);
      Expect(rigid_add_from(0x33e66cf, KEY * 0.015625f) && rigid_add_from(0x33ed137, KEY * 0.015625f),
             "soldier parts: bit set, a pick under either part function takes scale 25");
      Expect(rigid_add_from(REST_RETURN, KEY * 0.25f), "soldier parts: another caller's rigid add follows Model Detail");
      Expect(model_lod_once(KEY) && same_bits(model_lod_record->distance_squared, KEY * 0.25f)
                 && model_lod_record->return_address == MODEL_LOD_CALL + 5,
             "soldier parts: a pick that is not the rigid add's follows Model Detail (no frame read), still a tail call");
      // Each part function's range by its first and last byte.
      bool edges_ok = true;
      for (const auto& [first, last] : {std::pair{uintptr_t{0x33e6100}, uintptr_t{0x33e674f}},
                                        std::pair{uintptr_t{0x33ec790}, uintptr_t{0x33ed144}}}) {
        edges_ok = edges_ok && rigid_add_from(first, KEY * 0.015625f) && rigid_add_from(last, KEY * 0.015625f)
                   && rigid_add_from(first - 1, KEY * 0.25f) && rigid_add_from(last + 1, KEY * 0.25f);
      }
      Expect(edges_ok, "soldier parts: a return address at a part function's first or last byte is a part, one past is not");
      set_scale(shared, SCALE_MODEL_DETAIL, 1.f);
      Expect(rigid_add_from(0x33e66cf, KEY * 0.015625f) && rigid_add_from(REST_RETURN, KEY),
             "soldier parts: Model Detail neutral, only the parts scaled");
      shared->rows_changed.fetch_or(RowBit(ROW_SOLDIER_PARTS));
      Expect(rigid_add_from(0x33e66cf, KEY), "soldier parts: the row changed after init, the frame is not read");
      shared->rows_changed.fetch_and(~RowBit(ROW_SOLDIER_PARTS));
      shared->rows_applied &= ~RowBit(ROW_SOLDIER_PARTS);
      Expect(rigid_add_from(0x33e66cf, KEY), "soldier parts: the row out, the frame is not read");
      shared->rows_applied = rows_applied_before;
      set_scale(shared, SCALE_SOLDIER_PARTS, 0.f);
      Expect(shared->scales_active.load() == 0, "soldier parts: back at neutral");
    }

    // The grass and campaign tree rows on the fake scrub. Neutral: each call goes on as it came (its return address is
    // the caller's, so no frame of ours) and nothing of the game's is written.
    reset_scrub();
    *grass_update_record = {};
    *grass_draw_record = {};
    *grass_cell_record = {};
    *campaign_tree_record = {};
    grass_draw_code_read = true;  // this file's copy has no init; the DLL's own found the fake draw's hash
    const uint32_t rows_applied_before = shared->rows_applied;
    shared->rows_applied |= RowBit(ROW_GRASS);
    Expect(!Logged("GRASS_UPDATE_ENTRY: first call") && grass_update_once() && grass_update_record->calls == 1
               && scrub_holds(200, 200.f) && lods_are(GAME_LODS) && Logged("GRASS_UPDATE_ENTRY: first call"),
           "grass update: neutral, the game's update as it came, its own first-call line");
    Expect(!Logged("GRASS_DRAW_ENTRY: first call") && grass_draw_once(1, 50.f, 0.f, true) && lods_are(GAME_LODS)
               && Logged("GRASS_DRAW_ENTRY: first call"),
           "grass draw: neutral, an instance past every LOD still reaches the game's draw");
    Expect(!Logged("GRASS_CELL_ENTRY: first call") && grass_cell_once(scrub.data(), {1, 1}, 40401.5f, 40401.5f)
               && Logged("GRASS_CELL_ENTRY: first call"),
           "grass cell: neutral, the radius, the clip state on the stack and the registers as they came");
    Expect(!Logged("CAMPAIGN_TREE_ENTRY: first call") && campaign_tree_once() && lods_are(GAME_LODS)
               && Logged("CAMPAIGN_TREE_ENTRY: first call"),
           "campaign tree: neutral, the game's draw as it came, its result back");
    shared->scales[SCALE_GRASS_LOD].store(4.f);
    shared->scales[SCALE_CAMPAIGN_TREES].store(4.f);
    set_scale(shared, SCALE_MODEL_DETAIL, 0.25f);
    Expect(grass_update_once() && scrub_holds(200, 200.f) && grass_draw_once(1, 50.f, 0.f, true)
               && grass_cell_once(scrub.data(), {1}, 40401.f, 40401.f) && campaign_tree_once() && lods_are(GAME_LODS),
           "grass, campaign tree: another row's bit and scales without their bits change nothing");
    shared->scales[SCALE_GRASS_LOD].store(1.f);
    shared->scales[SCALE_CAMPAIGN_TREES].store(1.f);
    set_scale(shared, SCALE_MODEL_DETAIL, 1.f);

    // The row out of rows_applied (its second hook was refused at init, its first one stays in): its scales active,
    // and neither hook does anything, nor does it stay switched on for later.
    shared->rows_applied &= ~RowBit(ROW_GRASS);
    set_scale(shared, SCALE_GRASS_LOD, 4.f);
    set_scale(shared, SCALE_GRASS_RADIUS, 2.f);
    set_scale(shared, SCALE_GRASS_DENSITY, 4.f);
    Expect(grass_update_once() && scrub_holds(200, 200.f) && grass_draw_once(1, 50.f, 0.f, true) && lods_are(GAME_LODS)
               && grass_cell_once(scrub.data(), {1}, 40401.f, 40401.f),
           "grass: active scales with the row not applied write nothing and skip no draw");
    for (const uint32_t scale : {SCALE_GRASS_LOD, SCALE_GRASS_RADIUS, SCALE_GRASS_DENSITY}) {
      set_scale(shared, scale, 1.f);
    }
    shared->rows_applied |= RowBit(ROW_GRASS);
    Expect(grass_update_once() && scrub_holds(200, 200.f) && grass_draw_once(1, 50.f, 0.f, true) && lods_are(GAME_LODS),
           "grass: the row applied and neutral again, still the game's calls (the refused calls left nothing switched on)");
    // Grass Density alone leaves the other class at 1x: its first draw goes on to the game's as a tail call, even past
    // every LOD (the class is never switched on, so the draw cannot be left out).
    set_scale(shared, SCALE_GRASS_DENSITY, 4.f);
    Expect(grass_update_once() && grass_draw_once(1, 50.f, 0.f, true) && lods_are(GAME_LODS),
           "grass draw: Grass Density alone, the other class's first draw is the game's as it came");
    set_scale(shared, SCALE_GRASS_DENSITY, 1.f);

    // Active: Grass Distance 2x (LOD scale 4, radius scale 2), Grass Density 4x. The radius is 400 m cut to the grass
    // model's reach (200 m + 1), the bias 200 x 2 / 4, the scrub's models' LODs x 4; the tree's stay.
    set_scale(shared, SCALE_GRASS_LOD, 4.f);
    set_scale(shared, SCALE_GRASS_RADIUS, 2.f);
    set_scale(shared, SCALE_GRASS_DENSITY, 4.f);
    Expect(grass_update_once() && scrub_holds(201, 100.f) && lods_are({10000.f, 40000.f, 1600.f, 4.0e6f, 90000.f}),
           "grass update: active, radius and bias from the game's values, the scrub's model LODs scaled, a tail call");
    Expect(grass_cell_once(scrub.data(), {1, 1}, 40401.f, 1681.f) && grass_cell_once(scrub.data(), {1}, 100.f, 100.f),
           "grass cell: a cell of the near plant alone is cut to its reach (40 m + 1), never raised");
    Expect(grass_cell_once(scrub.data(), {1, 0}, 40401.f, 40401.f) && grass_cell_once(scrub.data(), {5}, 40401.f, 40401.f)
               && grass_cell_once(model_node.data(), {1}, 40401.f, 40401.f),
           "grass cell: a cell with the far model, an unknown slot or another scrub keeps the game's radius");
    Expect(grass_draw_once(1, 30.f, 0.f, true) && grass_draw_once(1, 50.f, 0.f, false) && grass_draw_once(1, 40.f, 0.f, false)
               && grass_draw_once(1, 30.f, 800.f, false),
           "grass draw: drawn inside the scaled LOD; past it, at it, or pushed past it by the bias the call is left out");
    put(model_node.data(), NODE_LOD_OFFSET, -200.f);
    Expect(grass_draw_once(1, 30.f, 800.f, true), "grass draw: the node's offset is part of the key");
    put(model_node.data(), NODE_LOD_OFFSET, 0.f);
    {
      // A model without LODs: the game returns before it reads the instance's bias, so no bias is read here either.
      const uint32_t no_lods = 3;
      const uint32_t out_of_range = 99;
      const std::array<float, 12> transform = {};
      const uint32_t draws_before = grass_draw_record->calls;
      grass_draw(model_node.data(), &no_lods, transform.data(), nullptr, nullptr, 0);
      Expect(grass_draw_record->calls == draws_before, "grass draw: a model without LODs draws nothing");
      grass_draw(model_node.data(), &out_of_range, transform.data(), nullptr, nullptr, 0);
      Expect(grass_draw_record->calls == draws_before + 1, "grass draw: no model at the index is the game's to handle");
    }
    camera_slots[CAMERA_POSITION_SLOT] = 0;
    Expect(grass_draw_once(1, 50.f, 0.f, true), "grass draw: another camera position getter, every call reaches the game");
    camera_slots[CAMERA_POSITION_SLOT] = GET_CAMERA_POSITION;
    scene_slots[SCENE_CAMERA_SLOT] = 0;
    Expect(grass_draw_once(1, 50.f, 0.f, true), "grass draw: another scene camera getter, every call reaches the game");
    scene_slots[SCENE_CAMERA_SLOT] = GET_SCENE_CAMERA;
    *at(GET_CAMERA_POSITION + 4) ^= 1;
    Expect(grass_update_once() && grass_draw_once(1, 50.f, 0.f, true),
           "grass draw: a getter whose code changed (read at the update), every call reaches the game");
    *at(GET_CAMERA_POSITION + 4) ^= 1;
    Expect(grass_update_once() && grass_draw_once(1, 50.f, 0.f, false), "grass draw: the code back, the call left out again");
    if (shared == &block) {
      grass_draw_code_read = false;
      Expect(grass_draw_once(1, 50.f, 0.f, true) && grass_draw_once(1, 30.f, 0.f, true),
             "grass draw: the draw's own code not as read at init, every call reaches the game");
      grass_draw_code_read = true;
    }

    // The game sets its own values again: anything but the last written value is the game's.
    put(scrub.data(), SCRUB_BIAS, 50.f);
    put(lod_entries[2].data(), model_lods::LOD_DISTANCE_SQUARED, 900.f);
    Expect(grass_update_once() && scrub_holds(201, 25.f) && lods_are({10000.f, 40000.f, 3600.f, 4.0e6f, 90000.f}),
           "grass update: a value the game set again is the new base");
    // Density alone moves no reach: the game's radius, uncut.
    set_scale(shared, SCALE_GRASS_LOD, 1.f);
    set_scale(shared, SCALE_GRASS_RADIUS, 1.f);
    Expect(grass_update_once() && scrub_holds(200, 12.5f) && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 90000.f})
               && grass_cell_once(scrub.data(), {1, 1}, 40401.f, 40401.f),
           "grass: density alone, the game's radius and LODs, the bias / density, no cell cut");
    set_scale(shared, SCALE_GRASS_DENSITY, 1.f);
    Expect(shared->scales_active.load() == 0 && grass_update_once() && scrub_holds(200, 50.f)
               && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 90000.f}) && grass_cell_once(scrub.data(), {1, 1}, 40401.f, 40401.f),
           "grass: back at 1x, the game's bits in the scrub and in every LOD");
    Expect(grass_draw_once(1, 20.f, 0.f, true) && grass_draw_once(1, 50.f, 0.f, false) && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 90000.f}),
           "grass draw: back at 1x, the game's own pick; a draw the game would return from is still left out");

    // The cell loop's draws (the grass class) of the node the scrub's update has just scaled skip the model table: a
    // value the game set after the update is the draw's as it is, until the next update. Another node's draw from the
    // loop still scales its model.
    {
      set_scale(shared, SCALE_GRASS_LOD, 4.f);
      constexpr std::array<float, 5> AT_4X = {10000.f, 40000.f, 3600.f, 4.0e6f, 90000.f};
      Expect(grass_update_once() && lods_are(AT_4X) && cell_draw_once(model_node.data(), 1, 50.f, 0.f, true)
                 && cell_draw_once(model_node.data(), 1, 70.f, 0.f, false),
             "cell loop draw: the update's node, drawn inside the scaled LOD, past it left out");
      put(lod_entries[2].data(), model_lods::LOD_DISTANCE_SQUARED, 900.f);
      Expect(cell_draw_once(model_node.data(), 1, 50.f, 0.f, false) && lods_are({10000.f, 40000.f, 900.f, 4.0e6f, 90000.f}),
             "cell loop draw: the update's node, the model as it is (no table)");
      Expect(grass_update_once() && lods_are(AT_4X) && cell_draw_once(model_node.data(), 1, 50.f, 0.f, true),
             "cell loop draw: the next update scales the value the game set again");
      std::array<uint8_t, 0xea0> other_node = model_node;
      put(lod_entries[2].data(), model_lods::LOD_DISTANCE_SQUARED, 900.f);
      Expect(cell_draw_once(other_node.data(), 1, 50.f, 0.f, true) && lods_are(AT_4X),
             "cell loop draw: another node than the update's, its model scaled through the table");
      // The loop's range by its last byte: a return address there is the grass class, the next byte's the other one
      // (which scales through the table).
      for (const auto& [return_address, grass] : {std::pair{uintptr_t{0x33fd9cb}, true}, std::pair{uintptr_t{0x33fd9cc}, false}}) {
        WriteCaller(return_address - 5, SITES[LABEL_GRASS_DRAW_ENTRY].address);
        put(lod_entries[2].data(), model_lods::LOD_DISTANCE_SQUARED, 900.f);
        Expect(draw_from(return_address - 5, model_node.data(), 1, 50.f, 0.f, !grass)
                   && lods_are(grass ? std::array<float, 5>{10000.f, 40000.f, 900.f, 4.0e6f, 90000.f} : AT_4X),
               (grass ? "cell loop draw: a return address at the loop's last byte is the grass class"
                      : "cell loop draw: a return address past the loop is the other class"));
        grass_update_once();
      }
      WriteCaller(CELL_LOOP_DRAW_CALL, SITES[LABEL_GRASS_DRAW_ENTRY].address);

      // The other class: its own scale while its bit is set (1x keeps the game's LODs of a model of its own), Grass
      // Distance while it is clear (its value not read); a model both classes draw takes the larger scale.
      set_scale(shared, SCALE_OBJECT_LOD, 1.f);
      Expect(grass_draw_once(2, 100.f, 0.f, true) && lods_are(AT_4X),
             "other class: its row at 1x, a model of its own keeps the game's LODs under Grass Distance 4x");
      shared->scales_active.fetch_and(~(1u << SCALE_OBJECT_LOD));
      shared->scales[SCALE_OBJECT_LOD].store(2.f);
      Expect(grass_draw_once(2, 100.f, 0.f, true) && lods_are({10000.f, 40000.f, 3600.f, 4.0e6f, 360000.f}),
             "other class: its bit clear, Grass Distance (its value is not read)");
      set_scale(shared, SCALE_OBJECT_LOD, 2.f);
      Expect(grass_draw_once(2, 100.f, 0.f, true) && lods_are({10000.f, 40000.f, 3600.f, 4.0e6f, 180000.f}),
             "other class: its row at 2x");
      set_scale(shared, SCALE_OBJECT_LOD, 8.f);
      Expect(grass_draw_once(1, 50.f, 0.f, true) && lods_are({10000.f, 40000.f, 7200.f, 8.0e6f, 180000.f})
                 && grass_update_once() && lods_are({10000.f, 40000.f, 7200.f, 8.0e6f, 180000.f})
                 && cell_draw_once(model_node.data(), 1, 80.f, 0.f, true),
             "both classes on one model: the larger scale, whichever drew last");

      // The LOD Caller Trace: one line for the calls while its bit was set, at the first call after it cleared.
      const auto last_line = [&] {
        const std::shared_lock lock(log_mutex);
        return log_lines.back();
      };
      const auto line_count = [&] {
        const std::shared_lock lock(log_mutex);
        return log_lines.size();
      };
      set_scale(shared, SCALE_CALLER_TRACE, 1.f);
      cell_draw_once(model_node.data(), 1, 50.f, 0.f, true);
      cell_draw_once(model_node.data(), 1, 50.f, 0.f, true);
      grass_draw_once(1, 50.f, 0.f, true);
      const size_t lines_traced = line_count();
      set_scale(shared, SCALE_CALLER_TRACE, 0.f);
      cell_draw_once(model_node.data(), 1, 50.f, 0.f, true);
      const std::string line = last_line();
      Expect(line_count() == lines_traced + 1
                 && line.find("LOD callers, one frame: grass 2, other 1 (0 past the table)") != std::string::npos
                 && line.find("0x33fd9a4 grass 2") != std::string::npos,
             "caller trace: one line, the calls by class and by return address");
      cell_draw_once(model_node.data(), 1, 50.f, 0.f, true);
      Expect(line_count() == lines_traced + 1, "caller trace: no line without a trace");

      set_scale(shared, SCALE_GRASS_LOD, 1.f);
      set_scale(shared, SCALE_OBJECT_LOD, 0.f);
      Expect(grass_update_once() && grass_draw_once(2, 100.f, 0.f, true)
                 && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 90000.f}) && shared->scales_active.load() == 0,
             "classes: back at 1x, the game's bits");
    }

    // Two scrubs updating in turn, each with its own state: neither's written radius or bias is ever taken for the
    // game's (the bias would grow by scale / density at every turn).
    {
      std::array<uint8_t, 0x100> second_scrub = scrub;
      put(second_scrub.data(), SCRUB_RADIUS, int32_t{300});
      put(second_scrub.data(), SCRUB_BIAS, 80.f);
      const auto both_hold = [&](int32_t radius, float bias, int32_t second_radius, float second_bias) {
        bool ok = true;
        for (int turn = 0; turn < 3; ++turn) {
          grass_update(scrub.data());
          grass_update(second_scrub.data());
          ok = ok && scrub_holds(radius, bias) && std::memcmp(second_scrub.data() + SCRUB_RADIUS, &second_radius, 4) == 0
               && std::memcmp(second_scrub.data() + SCRUB_BIAS, &second_bias, 4) == 0;
        }
        return ok;
      };
      set_scale(shared, SCALE_GRASS_LOD, 4.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 2.f);
      Expect(both_hold(201, 100.f, 201, 160.f), "two scrubs at 2x: each from its own game values, turn after turn");
      Expect(grass_cell_once(scrub.data(), {1, 1}, 40401.f, 3721.f) && grass_cell_once(second_scrub.data(), {1, 1}, 40401.f, 3721.f),
             "two scrubs: the cells of both are cut");
      set_scale(shared, SCALE_GRASS_LOD, 1.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 1.f);
      set_scale(shared, SCALE_GRASS_DENSITY, 4.f);
      Expect(both_hold(200, 12.5f, 300, 20.f), "two scrubs, density alone: the game's radius, each bias / density once");
      set_scale(shared, SCALE_GRASS_DENSITY, 1.f);
      Expect(both_hold(200, 50.f, 300, 80.f), "two scrubs: back at 1x, the game's values in both");

      // The cell hook with the grass row out: no search, no cut, whatever the states hold.
      set_scale(shared, SCALE_GRASS_LOD, 4.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 2.f);
      grass_update(scrub.data());
      shared->rows_applied &= ~RowBit(ROW_GRASS);
      Expect(grass_cell_once(scrub.data(), {1, 1}, 40401.f, 40401.f), "grass cell: the grass row out, no cell is cut");
      shared->rows_applied |= RowBit(ROW_GRASS);
      Expect(grass_cell_once(scrub.data(), {1, 1}, 40401.f, 3721.f), "grass cell: the grass row in again, the cut again");
      set_scale(shared, SCALE_GRASS_LOD, 1.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 1.f);
      Expect(both_hold(200, 50.f, 300, 80.f), "two scrubs: at 1x before the crowd");

      // More scrubs than one window's states, through the hooks alone. A scrub's state lies within SCRUB_WINDOW states
      // of its address's home, so the crowd is picked from a block of memory by its home: every member's window is the
      // same, and far from the two scrubs' above. (This file's ScrubHome is the DLL's: the same header.)
      constexpr size_t CANDIDATES = 1u << 16;  // 64 a home
      auto* region = static_cast<uint8_t*>(
          VirtualAlloc(nullptr, CANDIDATES * scrub.size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
      const auto apart = [](size_t home, size_t other) {
        const size_t distance = (home + SCRUB_STATES - other) % SCRUB_STATES;
        return std::min(distance, SCRUB_STATES - distance) >= SCRUB_WINDOW;
      };
      const auto far_from_the_two = [&](size_t home) {
        return apart(home, ScrubHome(scrub.data())) && apart(home, ScrubHome(second_scrub.data()));
      };
      size_t crowd_home = 0;
      while (!far_from_the_two(crowd_home)) {
        ++crowd_home;
      }
      // Two last written at 1x, the crowd of one window's size at 2x (its member PAGED's page is freed below), and
      // two new ones for later.
      constexpr size_t CROWD = SCRUB_WINDOW;
      constexpr size_t PAGED = 6;
      std::vector<uint8_t*> same_home;
      for (size_t candidate = 0; candidate < CANDIDATES && same_home.size() < CROWD + 4; ++candidate) {
        uint8_t* object = region + (candidate * scrub.size());
        if (ScrubHome(object) != crowd_home) continue;
        // Each in a page of its own (the paged member's is freed below).
        if (!same_home.empty() && (object - same_home.back()) < 0x1000) continue;
        std::memcpy(object, ((same_home.size() >= CROWD + 2) ? second_scrub.data() : scrub.data()), scrub.size());
        same_home.push_back(object);
      }
      Expect(same_home.size() == CROWD + 4, "scrubs of one home found");
      const auto member = [&](size_t index) { return same_home[2 + index]; };
      uint8_t* third_scrub = same_home[CROWD + 2];
      uint8_t* fourth_scrub = same_home[CROWD + 3];
      uint8_t* paged_page = region + ((member(PAGED) - region) / 0x1000 * 0x1000);
      const auto holds_after_update = [&](uint8_t* object, int32_t radius, float bias) {
        grass_update(object);
        grass_update(object);
        return std::memcmp(object + SCRUB_RADIUS, &radius, 4) == 0 && std::memcmp(object + SCRUB_BIAS, &bias, 4) == 0;
      };
      const auto updates_pass = [&](uint64_t count) {
        for (uint64_t update = 0; update < count; ++update) {
          grass_update(member(0));
        }
      };
      Expect(holds_after_update(same_home[0], 200, 50.f) && holds_after_update(same_home[1], 200, 50.f),
             "two scrubs of the crowd's home at 1x");
      set_scale(shared, SCALE_GRASS_LOD, 4.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 2.f);
      bool crowd_ok = true;
      for (size_t index = 0; index < CROWD; ++index) {
        crowd_ok = crowd_ok && holds_after_update(member(index), ((index < CROWD - 2) ? 201 : 200),
                                                  ((index < CROWD - 2) ? 100.f : 50.f));
      }
      Expect(crowd_ok && Logged("grass: no state left for a grass area, it keeps the game's radius"),
             "scrubs past their window: the game's radius and bias, the line");
      // Every state but one without an update for long.
      updates_pass(STALE_SCRUB_UPDATES + 1);
      Expect(holds_after_update(member(CROWD - 2), 201, 100.f) && holds_after_update(member(CROWD - 1), 201, 100.f),
             "a stale state last written at 1x is taken (the two first scrubs')");
      Expect(holds_after_update(third_scrub, 300, 80.f) && grass_cell_once(third_scrub, {1, 1}, 40401.f, 40401.f),
             "a stale state whose scrub still holds the 2x values is not taken: the new scrub keeps the game's");
      put(member(5), SCRUB_RADIUS, int32_t{999});
      updates_pass(SCRUB_SEARCH_INTERVAL);
      Expect(holds_after_update(third_scrub, 300, 80.f), "a stale state whose scrub still holds one written value is not taken");
      // A refused scrub's window is searched again only SCRUB_SEARCH_INTERVAL update calls after the search that
      // found nothing: a state that may be taken by now is not seen before.
      put(member(5), SCRUB_BIAS, 5.f);
      updates_pass(SCRUB_SEARCH_INTERVAL - 4);
      Expect(holds_after_update(third_scrub, 300, 80.f), "a refused scrub: no new search before the interval is over");
      updates_pass(1);
      Expect(holds_after_update(third_scrub, 201, 160.f), "a stale state whose scrub holds other values is taken, at the next search");
      Expect(holds_after_update(fourth_scrub, 300, 80.f), "no other stale state may be taken");
      VirtualFree(paged_page, 0x1000, MEM_DECOMMIT);
      Expect(holds_after_update(fourth_scrub, 300, 80.f), "a refused scrub: its memory gone state is not seen before the interval either");
      updates_pass(SCRUB_SEARCH_INTERVAL);
      Expect(holds_after_update(fourth_scrub, 201, 160.f), "a stale state whose scrub's memory is gone is taken");

      // A long session: many more short-lived scrubs than the 64 states of before, each updated a few times at 2x and
      // left holding its 2x values, as a freed scrub's memory does. Every one is scaled (their homes all differ and lie
      // away from the windows used above, so that the test does not depend on where its memory is).
      constexpr size_t SESSION_SCRUBS = 200;
      std::array<bool, SCRUB_STATES> home_used = {};
      size_t session_scrubs = 0;
      bool session_ok = true;
      for (size_t candidate = 0; candidate < CANDIDATES && session_scrubs < SESSION_SCRUBS; ++candidate) {
        uint8_t* object = region + (candidate * scrub.size());
        const size_t home = ScrubHome(object);
        if (home_used[home] || !apart(home, crowd_home) || !far_from_the_two(home)
            || object - paged_page < 0x1000u) {
          continue;
        }
        home_used[home] = true;
        ++session_scrubs;
        std::memcpy(object, scrub.data(), scrub.size());
        session_ok = session_ok && holds_after_update(object, 201, 100.f) && grass_cell_once(object, {1, 1}, 40401.f, 3721.f);
      }
      Expect(session_scrubs == SESSION_SCRUBS && session_ok, "a long session: 200 scrubs one after another, every one scaled");
      // Back at 1x: a scrub that was idle all the time and kept its state comes back to the game's exact values, and
      // so do the others.
      set_scale(shared, SCALE_GRASS_LOD, 1.f);
      set_scale(shared, SCALE_GRASS_RADIUS, 1.f);
      Expect(holds_after_update(member(1), 200, 50.f) && holds_after_update(member(CROWD - 3), 200, 50.f)
                 && holds_after_update(third_scrub, 300, 80.f) && holds_after_update(fourth_scrub, 300, 80.f)
                 && holds_after_update(member(0), 200, 50.f) && holds_after_update(member(CROWD - 1), 200, 50.f),
             "after a refused take: the idle scrub is exactly the game's at 1x, as every other");
      VirtualFree(region, 0, MEM_RELEASE);
    }

    set_scale(shared, SCALE_CAMPAIGN_TREES, 4.f);
    Expect(campaign_tree_once() && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 360000.f}),
           "campaign tree: active, its model's LOD x the scale, the game's draw as it came");
    set_scale(shared, SCALE_CAMPAIGN_TREES, 1.f);
    Expect(campaign_tree_once() && lods_are({2500.f, 10000.f, 900.f, 1.0e6f, 90000.f}) && shared->scales_active.load() == 0,
           "campaign tree: back at 1x, the game's bits");
    Expect((shared->notices.load() & NOTICE_MODEL_TABLE_FULL) == 0, "grass, campaign tree: no table notice");
    shared->rows_applied = rows_applied_before;

    // The pair resolver: this image is not the game's code, so every call is the game's function with its argument,
    // and nothing of the manager is read by the row.
    {
      auto* pairs_record = reinterpret_cast<PairsRecord*>(PAIRS_RECORD);
      *pairs_record = {};
      std::array<uint8_t, 0x20> fake_manager = {};
      reinterpret_cast<PairsFn>(SITES[LABEL_PAIRS_ENTRY].address)(fake_manager.data());
      reinterpret_cast<PairsFn>(SITES[LABEL_PAIRS_ENTRY].address)(fake_manager.data());
      Expect(pairs_record->manager == fake_manager.data() && pairs_record->calls == 2
                 && Logged("renodx_attila64: PAIRS_ENTRY: first call (thread "),
             "pairs: game code the row does not know, the game's function with its argument");
      // The contact pass the same, and its own function: the pair resolver's record stays.
      auto* contact_record = reinterpret_cast<PairsRecord*>(CONTACT_RECORD);
      *contact_record = {};
      reinterpret_cast<PairsFn>(SITES[LABEL_CONTACT_ENTRY].address)(fake_manager.data());
      reinterpret_cast<PairsFn>(SITES[LABEL_CONTACT_ENTRY].address)(fake_manager.data());
      Expect(contact_record->manager == fake_manager.data() && contact_record->calls == 2 && pairs_record->calls == 2
                 && Logged("renodx_attila64: CONTACT_ENTRY: first call (thread "),
             "contact: game code the row does not know, the game's function with its argument");
    }

    // The sprite site, through its bed: the soldier's record in r13, its display tables' entries in rax and rcx, its
    // random value - 0.5 in xmm0; the game's own next instructions store the result. Neutral: the game's two
    // instructions, no call of ours. Active: the cap by the soldier's height, the dead soldiers' scale, each alone and
    // both; everything but the result as the game had it.
    {
      const auto sprite_bed = reinterpret_cast<MidBed>(SPRITE_BED);
      const std::array<float, 4> distances = {90.f, 110.f, 200.f, 1000.f};
      const std::array<float, 4> fade_widths = {22.5f, 27.5f, 50.f, 250.f};
      std::array<uint8_t, 0x400> display = {};
      std::array<uint8_t, 0x120> soldier = {};
      std::memcpy(display.data() + DISPLAY_SPRITE_DISTANCES, distances.data(), sizeof(distances));
      std::memcpy(display.data() + DISPLAY_SPRITE_DISTANCES + 0x10, fade_widths.data(), sizeof(fade_widths));
      put(soldier.data(), SOLDIER_DISPLAY, display.data());
      const uint64_t after_site_load = 0x7ab1e0000000beef;  // what the game's mov rax, [rbx] after the site reads
      // One soldier's pass over the site: true when the stored result is `expected` bit for bit and every register
      // and flag and the red zone is as it went in, but for the result in xmm0 and what the game's next instructions
      // load.
      const auto sprite_once = [&](size_t size, float dither, bool alive, float expected) {
        soldier[SOLDIER_FLAGS] = static_cast<uint8_t>(0x52 | (alive ? SOLDIER_ALIVE : 0));
        Registers in;
        for (size_t number = 0; number < in.gpr.size(); ++number) {
          in.gpr[number] = 0x0101010101010101 * (number + 1);
        }
        in.gpr[0] = reinterpret_cast<uintptr_t>(display.data() + DISPLAY_SPRITE_DISTANCES + 0x10 + (size * sizeof(float)));
        in.gpr[1] = reinterpret_cast<uintptr_t>(display.data() + DISPLAY_SPRITE_DISTANCES + (size * sizeof(float)));
        in.gpr[3] = reinterpret_cast<uintptr_t>(&after_site_load);
        in.gpr[13] = reinterpret_cast<uintptr_t>(soldier.data());
        in.flags = 0x202 | 0x8d5;  // every status flag set
        for (size_t number = 0; number < in.xmm.size(); ++number) {
          in.xmm[number].fill(static_cast<uint8_t>(0x30 + number));
        }
        std::memcpy(in.xmm[0].data(), &dither, sizeof(dither));
        Registers out;
        sprite_bed(&in, &out);
        Registers kept = in;
        kept.gpr[0] = after_site_load;
        kept.gpr[4] = out.gpr[4];  // rsp: the bed's own
        kept.gpr[6] = out.gpr[4] + 0x3d0;  // the game's lea rsi, [rsp + 0x3d0]
        kept.slot = std::bit_cast<uint32_t>(expected);
        kept.red_zone.fill(in.gpr[7]);
        std::memcpy(kept.xmm[0].data(), &expected, sizeof(expected));
        return out == kept;
      };
      const auto game_distance = [&](size_t size, float dither) { return (dither * fade_widths[size]) + distances[size]; };
      Expect(!Logged("SPRITE_DISTANCE: first call") && sprite_once(0, 0.25f, true, 95.625f) && sprite_once(3, -0.5f, false, 875.f)
                 && !Logged("SPRITE_DISTANCE: first call"),
             "sprite: neutral, the game's distance, every register and flag kept, no call of ours");
      set_scale(shared, SCALE_GRASS_LOD, 4.f);
      set_scale(shared, SCALE_UNIT_LOD, 2.f);
      shared->scales[SCALE_SPRITE_DISTANCE].store(20.f);
      shared->scales[SCALE_DEAD_UNITS].store(0.5f);
      Expect(sprite_once(1, 0.25f, false, game_distance(1, 0.25f)) && !Logged("SPRITE_DISTANCE: first call"),
             "sprite: other rows' bits and its scales without their bits change nothing");
      set_scale(shared, SCALE_GRASS_LOD, 1.f);
      set_scale(shared, SCALE_UNIT_LOD, 1.f);
      shared->scales[SCALE_DEAD_UNITS].store(1.f);

      // Small Soldiers as Sprites: 20 m of distance per metre of height, + the game's spread.
      set_scale(shared, SCALE_SPRITE_DISTANCE, 20.f);
      Expect(sprite_once(0, 0.25f, true, 41.625f) && Logged("SPRITE_DISTANCE: first call"),
             "sprite: a foot soldier turns into a sprite at 1.8 m x the scale + the spread, the first-call line");
      Expect(sprite_once(1, 0.25f, true, 58.875f) && sprite_once(2, 0.25f, true, 92.5f) && sprite_once(3, 0.25f, true, 122.5f)
                 && sprite_once(0, -0.5f, true, 24.75f),
             "sprite: each size by its own height, the spread below the middle too");
      shared->scales[SCALE_DEAD_UNITS].store(0.5f);
      Expect(sprite_once(0, 0.25f, false, 41.625f), "sprite: a dead soldier as a living one while its own scale's bit is clear");
      shared->scales[SCALE_DEAD_UNITS].store(1.f);
      // A scale below 0 (not one the add-on sends) is no cap, as in the 32-bit add-on.
      set_scale(shared, SCALE_SPRITE_DISTANCE, -20.f);
      Expect(sprite_once(0, 0.25f, true, game_distance(0, 0.25f)) && sprite_once(2, 0.25f, false, game_distance(2, 0.25f)),
             "sprite: a scale below 0 leaves the game's distance");
      set_scale(shared, SCALE_SPRITE_DISTANCE, 1000.f);
      Expect(sprite_once(0, 0.25f, true, game_distance(0, 0.25f)) && sprite_once(3, 0.25f, true, game_distance(3, 0.25f)),
             "sprite: a cap past the game's distance leaves the game's bits");
      // Dead Unit Detail with the cap, then alone.
      set_scale(shared, SCALE_SPRITE_DISTANCE, 20.f);
      set_scale(shared, SCALE_DEAD_UNITS, 0.5f);
      Expect(sprite_once(0, 0.25f, false, 20.8125f) && sprite_once(0, 0.25f, true, 41.625f),
             "sprite: a dead soldier's capped distance x its scale, a living one's not");
      set_scale(shared, SCALE_SPRITE_DISTANCE, 0.f);
      Expect(sprite_once(2, 0.25f, false, 106.25f) && sprite_once(2, 0.25f, true, game_distance(2, 0.25f))
                 && sprite_once(1, -0.25f, true, game_distance(1, -0.25f)),
             "sprite: the dead scale alone, the game's distance x it; a living soldier keeps the game's bits");
      shared->scales[SCALE_SPRITE_DISTANCE].store(20.f);
      Expect(sprite_once(0, 0.25f, true, game_distance(0, 0.25f)), "sprite: no cap from a scale whose bit is clear");
      shared->scales[SCALE_SPRITE_DISTANCE].store(0.f);
      set_scale(shared, SCALE_DEAD_UNITS, 1.f);
      Expect(shared->scales_active.load() == 0 && sprite_once(0, 0.25f, false, 95.625f), "sprite: back at neutral, the game's distance");
    }

    // The step: its bit clear, the placement does nothing and the game's step runs with its task; its bit set, one
    // step reserves a core on this process (or finds why not, on a small machine), and the bit cleared releases it.
    // The battle part alone: CORE_RENDER (in the build's default) would place the DLL's render thread by itself.
    const auto default_before = default_cpu_sets();
    const uint64_t status_before = shared->core_status.load();
    shared->core_wanted.fetch_and(~(CORE_BATTLE | CORE_RENDER));
    Expect(!Logged("STEP_ENTRY: first call") && step_once() && step_record->calls == 1 && Logged("STEP_ENTRY: first call"),
           "step: the task reaches the game's step, its result comes back, its own first-call line");
    Expect(shared->core_status.load() == status_before && default_cpu_sets() == default_before && !Logged("battle core:"),
           "step: bit clear, nothing placed");
    shared->core_wanted.store(CORE_WANTED_DEFAULT & ~CORE_RENDER);
    Expect(step_once() && step_record->calls == 2 && core_state_of(shared) != CORE_WAITING && core_state_of(shared) != 0
               && Logged("battle core:"),
           "step: bit set, the placement ran once before the game's step");
    if (core_state_of(shared) == CORE_ACTIVE) {
      Expect(default_cpu_sets() != default_before && Logged("battle core: logical"), "step: a core reserved");
      shared->core_wanted.fetch_and(~CORE_BATTLE);
      Expect(step_once() && step_record->calls == 3 && core_state_of(shared) == CORE_WAITING
                 && default_cpu_sets() == default_before && Logged("battle core: released (turned off)"),
             "step: bit cleared, released and the CPU sets put back");
    } else {
      std::printf("  step: no core on this machine (state %u): the release is not run\n", core_state_of(shared));
    }
    shared->core_wanted.store(CORE_WANTED_DEFAULT & ~CORE_RENDER);
  };

  // This exe's copy of hooks.hpp, with the soldier identity row's TLS slot taken as main.cpp takes it.
  std::printf("  hooks: the test's copy\n");
  write_game();
  soldier_id::state.submit_slot = TlsAlloc();
  Expect(soldier_id::state.submit_slot < TLS_MINIMUM_AVAILABLE, "hooks: a TLS slot among the thread's own 64");
  for (const Site& site : SITES) {
    if (site.kind == SITE_PATCH || site.kind == SITE_CHECK || site.kind == SITE_DATA || site.kind == SITE_CALL
        || site.kind == SITE_SLOT_CALL || site.kind == SITE_RAW_STUB) {
      continue;
    }
    if (site.kind == SITE_MID) {
      AppliedSite applied;
      Expect(ApplyMidSite(api, site, reinterpret_cast<trampoline::MidHandler>(REPLACEMENTS[site.label]),
                          MID_SITE_GATES[site.label], &applied)
                 == REFUSAL_NONE,
             "hooks: site hooked");
      originals[site.label] = applied.original;
    } else {
      originals[site.label] =
          api.hook(site.address, site.window.data() + SITE_MARGIN, site.length, REPLACEMENTS[site.label]);
      Expect(originals[site.label] != nullptr, "hooks: site hooked");
    }
  }
  expect_hook_bodies(&block);
  // The pass draw hook names the render core's drawing thread before it reads the row's bit (battle_core.hpp).
  battle_core::state.drawing_tid = 0;
  block.hooks_wanted.store(0);
  Expect(draw_once() && battle_core::state.drawing_tid == GetCurrentThreadId(),
         "draw: bit clear, the drawing thread still named");

  // Drain: two game threads (a pack and a measured pass) while the add-on unregisters as plugin_block.h says: store
  // nullptr (the bits stay set here, so the hooks keep entering the guard), then wait for the first 0. On x86 this would
  // also pass with a release store; the seq_cst rule is the header's, this shows the first-zero wait.
  {
    block.hooks_wanted.store(RowBit(ROW_BONE_FLUSH) | RowBit(ROW_PASS_DRAW));
    next_action = PASS_DRAW_MEASURED;
    std::atomic_bool running = true;
    std::thread pack_thread([&] {
      while (running.load()) {
        pack_once();
      }
    });
    std::thread draw_thread([&] {
      while (running.load()) {
        draw_once();
      }
    });
    int undrained = 0;
    for (int cycle = 0; cycle < 200; ++cycle) {
      drained.store(false);
      block.callbacks.store(&CALLBACKS);
      std::this_thread::sleep_for(std::chrono::microseconds(200));
      block.callbacks.store(nullptr);
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
      bool zero_seen = false;
      while (!zero_seen && std::chrono::steady_clock::now() < deadline) {
        zero_seen = (block.calls_in_flight.load() == 0);
        if (!zero_seen) {
          Sleep(0);
        }
      }
      if (!zero_seen) {
        ++undrained;
      }
      drained.store(true);
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    running.store(false);
    pack_thread.join();
    draw_thread.join();
    Expect(undrained == 0, "drain: every wait ended within 1 s");
    Expect(calls_after_drain.load() == 0, "drain: no callback after the wait");
    std::printf("  drain: %u before_pack, %u pass_begin, %u pass_end calls over 200 cycles\n", before_pack_calls.load(),
                pass_begin_calls.load(), pass_end_calls.load());
    drained.store(false);
    block.hooks_wanted.store(0);
  }

  // The built DLL: copies under dll_cases\<case>\ (each its own module and globals).
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\dll_cases";
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  const auto copy_plugin = [&](const wchar_t* folder, const wchar_t* file_name) {
    const std::wstring directory = cases_dir + L"\\" + folder;
    CreateDirectoryW(directory.c_str(), nullptr);
    std::wstring target = directory + L"\\" + file_name;
    Expect(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    return target;
  };
  const auto set_ini_key_off = [&](const wchar_t* key) {
    DeleteFileW(ini_path.c_str());
    // These cases count, refuse and read the fake loader's page (the test key OwnNearCodeArm 0).
    WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
    for (uint32_t row = 0; row < ROW_COUNT; ++row) {
      if ((HELD_ROWS & RowBit(static_cast<Row>(row))) != 0) {
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[row], L"0", ini_path.c_str());
      }
    }
    if (key != nullptr) {
      WritePrivateProfileStringW(INI_SECTION, key, L"0", ini_path.c_str());
    }
  };
  const auto init_copy = [&](const wchar_t* folder, const wchar_t* file_name, const LoaderApi& case_api) {
    // The load's own error is read before anything prints. A copy that does not load (seen: the fresh file not found
    // right after its copy) leaves no block to read, and every case after it reads one: the run ends here, with its
    // FAIL lines flushed and the failures as the exit code.
    const std::wstring dll_path = copy_plugin(folder, file_name);
    const HMODULE loaded = LoadLibraryW(dll_path.c_str());
    const DWORD load_error = (loaded != nullptr) ? DWORD{ERROR_SUCCESS} : GetLastError();
    const Plugin plugin = (loaded != nullptr) ? LoadUnpinnedPlugin(dll_path.c_str()) : Plugin{};
    if (loaded != nullptr) {
      FreeLibrary(loaded);  // LoadPlugin holds its own reference
    }
    if (plugin.init == nullptr) {
      Expect(false, "dll: a copy of the plugin DLL loads with its three exports");
      std::printf("FAIL: plugin DLL %ls, load error %lu: the run stops here\n", dll_path.c_str(), load_error);
      std::printf("FAIL: %d checks, %d failure(s)\n", checks, failures);
      std::fflush(stdout);
      std::exit(failures);
    }
    log_lines.clear();
    loader_sites.clear();
    // Freed when the caller's binding of it goes out of scope.
    return CaseCopy(plugin, ((plugin.init != nullptr) ? plugin.init(&case_api) : -1));
  };
  const auto status_of = [](const Plugin& plugin) {
    return (plugin.block != nullptr) ? plugin.block->status.load(std::memory_order_acquire) : uint32_t{STATUS_LOADING};
  };
  set_ini_key_off(nullptr);

  // The DLL file holds the render part's reserve text as one whole string of its own (a zero byte before and after):
  // the batch tool looks for exactly that and refuses a render-core arm on a DLL without it.
  {
    using std::string_view_literals::operator""sv;
    std::ifstream dll_file(argv[1], std::ios::binary);
    const std::string dll_bytes{std::istreambuf_iterator<char>(dll_file), std::istreambuf_iterator<char>()};
    Expect(dll_bytes.find("\0render core: logical %u + %u (render thread %lu), scheduling class %u\0"sv) != std::string::npos,
           "dll: the file holds the render core's reserve text as a whole string");
    Expect(dll_bytes.find("\0renodx_attila64: render thread %lu\0"sv) != std::string::npos,
           "dll: the file holds the render thread's line as a whole string");
    // The particle sum row's value key as the DLL reads it (UTF-16, a zero before and after) and its line's text: the
    // batch tool refuses the row's check run on a DLL without the key and reads the counters from that line.
    std::string wide_key(2, '\0');
    for (const wchar_t letter : INI_CACHED_PARTICLE_COUNT) {
      wide_key += static_cast<char>(letter);
      wide_key += '\0';
    }
    Expect(dll_bytes.find(wide_key) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: cached particle count: epochs %llu, frames %llu, hits %llu, misses %llu, "
                                 "mismatches %llu, nodes %td%s\0"sv)
                      != std::string::npos
               && dll_bytes.find("\0, saved %.4f ms/f\0"sv) != std::string::npos
               && dll_bytes.find("\0, ahead %llu, late %llu, cancelled %llu, fence waits %llu (longest %lld us)\0"sv)
                      != std::string::npos,
           "dll: the file holds the CachedParticleCount key and the particle sum row's line as whole strings");
    // The game code row's word, for the batch tool's game-code arm (tests\game_code_test.cpp has the row itself).
    Expect(dll_bytes.find("\0game code\0"sv) != std::string::npos,
           "dll: the file holds the row's word \"game code\" as a whole string");
    Expect(dll_bytes.find("\0renodx_attila64: site %s %#x: applied\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: site %s %#x: applied (game's bytes kept)\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: shadow map %u: patched\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: shadow map: game's size\0"sv) != std::string::npos,
           "dll: the file holds the two applied lines and the shadow row's two lines as whole strings");
    // The animation pages row: its word and its four value lines, for the batch tool's arms.
    Expect(dll_bytes.find("\0animation pages\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: animation pages %u: written\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: animation pages: game's count\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: animation pages: game's count (AnimationPages=%d not written: not DX11)\0"sv)
                      != std::string::npos
               && dll_bytes.find("\0renodx_attila64: animation pages: game's count (AnimationPages=%d out of range)\0"sv)
                      != std::string::npos,
           "dll: the file holds the animation pages row's word and its four value lines as whole strings");
    // The contact split's test key: its line as a whole string (the batch tool's check of a ContactCores arm), and
    // the key's name (a wide string).
    const std::wstring_view cores_key(INI_CONTACT_CORES);
    Expect(dll_bytes.find("\0renodx_attila64: contact split: test key ContactCores=%d\0"sv) != std::string::npos
               && dll_bytes.find(std::string_view(reinterpret_cast<const char*>(cores_key.data()),
                                                  (cores_key.size() + 1) * sizeof(wchar_t)))
                      != std::string::npos,
           "dll: the file holds the contact split's test-key line as a whole string, and the ContactCores key");
    // The parallel effects row's word marks a DLL that reads the EffectsMode key: a whole string of its own (no line
    // of the row ends in it), and the key's name is in the file too (a wide string).
    const std::wstring_view mode_key(INI_EFFECTS_MODE);
    Expect(dll_bytes.find("\0parallel effects\0"sv) != std::string::npos
               && dll_bytes.find(std::string_view(reinterpret_cast<const char*>(mode_key.data()),
                                                  (mode_key.size() + 1) * sizeof(wchar_t)))
                      != std::string::npos,
           "dll: the file holds the parallel effects row's word as a whole string, and the EffectsMode key");
    // The unit copy row: its word, its two on lines and its check line's start for the batch tool, and both keys.
    const std::wstring_view copy_key(INI_UNIT_COPY);
    const std::wstring_view copy_check_key(INI_UNIT_COPY_CHECK);
    Expect(dll_bytes.find("\0unit copy\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: unit copy: on (soldiers and objects)\0"sv) != std::string::npos
               && dll_bytes.find("\0renodx_attila64: unit copy: on (objects only: list warm row out)\0"sv)
                      != std::string::npos
               && dll_bytes.find("\0renodx_attila64: unit copy: check: %u tasks (soldier %u, objects %u), record sizes"sv)
                      != std::string::npos
               && dll_bytes.find("\0renodx_attila64: unit copy: test key UnitCopyCheck=%d\0"sv) != std::string::npos
               && dll_bytes.find(std::string_view(reinterpret_cast<const char*>(copy_key.data()),
                                                  (copy_key.size() + 1) * sizeof(wchar_t)))
                      != std::string::npos
               && dll_bytes.find(std::string_view(reinterpret_cast<const char*>(copy_check_key.data()),
                                                  (copy_check_key.size() + 1) * sizeof(wchar_t)))
                      != std::string::npos,
           "dll: the file holds the unit copy row's word, its on and check lines and its two keys");
  }

  const auto render_state_of = [](const Block* shared) {
    return (shared->render_core_status.load() >> CORE_STATE_SHIFT) & CORE_FIELD_MASK;
  };
  const auto selected_count = [] {
    ULONG count = 0;
    GetThreadSelectedCpuSets(GetCurrentThread(), nullptr, 0, &count);
    return count;
  };

  std::printf("  hooks: the DLL's own\n");
  write_game();
  // The test's game image holds the sites' windows only: the battle step row's check of the game's code refuses it,
  // with its one line, and the row's hook passes every call on. The contact split row the same, and its line names
  // its first range (the lowest address) and that range's first block.
  const Plugin main_plugin = ExpectPluginDll(api, copy_plugin(L"main", MODULE_NAME).c_str(), true, ENGINE_CODE_DIFFERS,
                                             ENGINE_CODE_DIFFERS, ENGINE_CODE_DIFFERS);
  Expect(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("battle step: ") != std::string::npos; }) == 1
             && Logged("renodx_attila64: battle step: game code differs (") && Logged(", battle step on")
             && Logged("renodx_attila64: site PAIRS_ENTRY 0x79a690: applied"),
         "battle step: one line for the game code it does not know");
  {
    char differs_line[96];
    std::snprintf(differs_line, sizeof(differs_line), "renodx_attila64: contact split: off (game code differs at 0x%x+0x0)",
                  battle_step::CONTACT_RANGES.front().start);
    Expect(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("contact split: ") != std::string::npos; }) == 1
               && Logged(differs_line) && Logged(", contact split on"),
           "contact split: one line for the game code it does not know, with the place");
  }
  if (main_plugin.block != nullptr) {
    // This thread ran the DLL's game start, so it is the DLL's render thread: its steps are never selected onto the
    // battle core (the test's own copy above, with no render thread, selects this thread). With no RenderCore key the
    // init keeps the build's default, CORE_RENDER included; expect_hook_bodies leaves the bit clear, else the render core
    // holds this thread.
    Expect((main_plugin.block->core_wanted.load() & CORE_RENDER) != 0,
           "dll: no RenderCore key, the render part's bit from the build's default");
    expect_hook_bodies(main_plugin.block);
    Expect(step_once() && (core_state_of(main_plugin.block) != CORE_ACTIVE || selected_count() == 0),
           "step: the render thread is not selected onto the battle core");
    main_plugin.block->core_wanted.fetch_and(~CORE_BATTLE);
    Expect(step_once() && core_state_of(main_plugin.block) != CORE_ACTIVE, "step: released again");
    main_plugin.block->core_wanted.store(CORE_WANTED_DEFAULT);
  }

  // The RenderCore key. 1: the render part's bit is set at init (the build's default holds it already, so this case
  // cannot show the key; battle_core_test's new_session does), and one step reserves both cores (this thread is the
  // render thread and holds the render core). 0: off for the process, whatever the bit says later.
  WritePrivateProfileStringW(INI_SECTION, INI_RENDER_CORE, L"1", ini_path.c_str());
  write_game();
  if (const auto [plugin, result] = init_copy(L"render_on", MODULE_NAME, api); result == 0) {
    Expect(plugin.block->core_wanted.load() == (CORE_WANTED_DEFAULT | CORE_RENDER) && render_state_of(plugin.block) == CORE_NO_THREAD,
           "dll: RenderCore=1 sets the render part's bit at init");
    plugin.game_started(&api);
    Expect(render_state_of(plugin.block) == CORE_WAITING && Logged("renodx_attila64: render thread "),
           "dll: RenderCore=1, the render thread is captured at the game's start");
    const auto default_before = default_cpu_sets();
    Expect(step_once() && core_state_of(plugin.block) != CORE_WAITING, "dll: RenderCore=1, a step places");
    if (core_state_of(plugin.block) == CORE_ACTIVE && render_state_of(plugin.block) == CORE_ACTIVE) {
      char render_piece[64];
      std::snprintf(render_piece, sizeof(render_piece), " (render thread %lu), scheduling class ", GetCurrentThreadId());
      Expect(selected_count() == 2 && default_cpu_sets() != default_before
                 && Logged("renodx_attila64: battle core: logical ") && Logged(", render core: logical ") && Logged(render_piece),
             "dll: RenderCore=1, both cores reserved in one line, this thread on the render core");
      plugin.block->core_wanted.fetch_and(~(CORE_BATTLE | CORE_RENDER));
      Expect(step_once() && core_state_of(plugin.block) == CORE_WAITING && render_state_of(plugin.block) == CORE_WAITING
                 && selected_count() == 0 && default_cpu_sets() == default_before,
             "dll: RenderCore=1, released: the render thread cleared, the CPU sets put back");
    } else {
      std::printf("  dll: no render core on this machine (states %u / %u)\n", core_state_of(plugin.block),
                  render_state_of(plugin.block));
      plugin.block->core_wanted.fetch_and(~(CORE_BATTLE | CORE_RENDER));
      step_once();
    }
  } else {
    Expect(false, "dll: init for the RenderCore=1 case");
  }
  set_ini_key_off(INI_RENDER_CORE);
  write_game();
  if (const auto [plugin, result] = init_copy(L"render_off", MODULE_NAME, api); result == 0) {
    Expect(plugin.block->core_wanted.load() == (CORE_WANTED_DEFAULT & ~CORE_RENDER) && render_state_of(plugin.block) == CORE_OFF_INI,
           "dll: RenderCore=0 is off at init");
    plugin.game_started(&api);
    plugin.block->core_wanted.fetch_or(CORE_RENDER);
    Expect(step_once() && render_state_of(plugin.block) == CORE_OFF_INI && !Logged("renodx_attila64: render thread ")
               && Logged("render core: off in ReShade.ini, RenderCore=0 (render thread 0, error 0)") && !Logged("render core: logical"),
           "dll: RenderCore=0, nothing captured and no render core even with its bit set later");
    plugin.block->core_wanted.fetch_and(~(CORE_BATTLE | CORE_RENDER));
    Expect(step_once() && core_state_of(plugin.block) != CORE_ACTIVE, "dll: RenderCore=0, released again");
  } else {
    Expect(false, "dll: init for the RenderCore=0 case");
  }
  set_ini_key_off(nullptr);

  write_game();
  if (const auto [plugin, result] = init_copy(L"changed", MODULE_NAME, api); result == 0) {
    Expect(plugin.block != main_plugin.block, "dll: each copy has its own block");
    *at(SITES[ROW_PASS_DRAW].address + 1) ^= 1;
    plugin.game_started(&api);
    char others_unchanged[64];
    std::snprintf(others_unchanged, sizeof(others_unchanged), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 1);
    Expect(plugin.block->rows_changed.load() == RowBit(ROW_PASS_DRAW) && Logged("VIEW_DRAW_ENTRY changed after we patched it")
               && Logged(others_unchanged),
           "dll: game start finds a site changed after init");
  } else {
    Expect(false, "dll: init for the changed-later case");
  }
  // The model detail row's site changed after init: the soldier parts row, whose scale that row's hook applies, stops
  // with it, with its own line once.
  write_game();
  if (const auto [plugin, result] = init_copy(L"parts_model_changed", MODULE_NAME, api); result == 0) {
    *at(SITES[LABEL_MODEL_LOD_ENTRY].address + 1) ^= 1;
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == (RowBit(ROW_MODEL_DETAIL) | RowBit(ROW_SOLDIER_PARTS))
               && Logged("MODEL_LOD_ENTRY changed after we patched it")
               && std::ranges::count(log_lines,
                                     std::string("renodx_attila64: soldier parts: the model detail row's site changed, "
                                                 "the soldier parts row stops too"))
                      == 1
               && !Logged("PARTS_PROLOGUE changed") && !Logged("PARTS_CALL changed"),
           "dll: the model detail row's site changed after init stops the soldier parts row too");
  } else {
    Expect(false, "dll: init for the model-detail-changed-later case");
  }

  // The ContactCores test key: its line once with the contact split's site in, whatever the row's code check said
  // (this image is game code it does not know: the row's one other line). No line with the key 0, or with the row's
  // own key 0 (its site left out). Without the key: the main case's one "contact split: " line above.
  for (const auto& [case_name, split_key, cores_key] :
       {std::tuple{L"contact_cores_16", L"1", L"16"}, std::tuple{L"contact_cores_0", L"1", L"0"},
        std::tuple{L"contact_cores_no_site", L"0", L"16"}}) {
    set_ini_key_off(nullptr);
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_CONTACT_SPLIT], split_key, ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_CONTACT_CORES, cores_key, ini_path.c_str());
    write_game();
    const auto [plugin, result] = init_copy(case_name, MODULE_NAME, api);
    const bool site_in = split_key[0] == L'1';
    const bool key_line = site_in && cores_key[0] != L'0';
    Expect(result == 0 && std::ranges::count(log_lines, std::string("renodx_attila64: contact split: test key ContactCores=16")) == (key_line ? 1 : 0)
               && std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("contact split: ") != std::string::npos; })
                      == (site_in ? 1 : 0) + (key_line ? 1 : 0)
               && Logged("renodx_attila64: contact split: off (game code differs at ") == site_in,
           "dll: the ContactCores key's line comes once with the contact split's site in and a count of 1 or more, else not");
  }

  // The ContactPrefetchPartsArm test key, with the contact split's site in: 6 puts parts 6 in the split's field (its
  // line says the field), 8 and -1 are said and change nothing, ContactPrefetch 0 wins over it. No key: no line (parts 7).
  for (const auto& [case_name, parts_key, prefetch_key, key_line] :
       {std::tuple{L"contact_parts_arm_absent", static_cast<const wchar_t*>(nullptr), static_cast<const wchar_t*>(nullptr),
                   static_cast<const char*>(nullptr)},
        std::tuple{L"contact_parts_arm_6", L"6", static_cast<const wchar_t*>(nullptr),
                   "renodx_attila64: contact split: ContactPrefetchPartsArm 6, prefetch parts 6"},
        std::tuple{L"contact_parts_arm_8", L"8", static_cast<const wchar_t*>(nullptr),
                   "renodx_attila64: contact split: ContactPrefetchPartsArm=8 is not 1..7 (no change)"},
        std::tuple{L"contact_parts_arm_minus_1", L"-1", static_cast<const wchar_t*>(nullptr),
                   "renodx_attila64: contact split: ContactPrefetchPartsArm=-1 is not 1..7 (no change)"},
        std::tuple{L"contact_parts_arm_6_prefetch_0", L"6", L"0",
                   "renodx_attila64: contact split: ContactPrefetch 0, nothing is prefetched"}}) {
    set_ini_key_off(nullptr);
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_CONTACT_SPLIT], L"1", ini_path.c_str());
    if (parts_key != nullptr) {
      WritePrivateProfileStringW(INI_SECTION, INI_CONTACT_PREFETCH_PARTS_ARM, parts_key, ini_path.c_str());
    }
    if (prefetch_key != nullptr) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_CONTACT_PREFETCH, prefetch_key, ini_path.c_str());
    }
    write_game();
    const auto [plugin, result] = init_copy(case_name, MODULE_NAME, api);
    const auto prefetch_lines = std::ranges::count_if(log_lines, [](const std::string& line) {
      return line.find("contact split: ContactPrefetch") != std::string::npos;
    });
    Expect(result == 0 && prefetch_lines == ((key_line != nullptr) ? 1 : 0)
               && (key_line == nullptr || std::ranges::count(log_lines, std::string(key_line)) == 1),
           "dll: ContactPrefetchPartsArm=6 puts parts 6 in the contact split's field with its line once; no key, no line");
  }
  set_ini_key_off(nullptr);

  // The EffectsMode key: the two effect bits at init with the mode's line, and the DLL's walk hook through the site.
  // 2 (On): the first walk stores 1 in the game's flag; 0 then puts the loader's value back, once.
  for (const int mode_key : {1, 2, 0, 7}) {
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_EFFECTS_MODE, std::to_wstring(mode_key).c_str(), ini_path.c_str());
    if (mode_key == 1) {  // the two test keys beside it, in the case that walks no node
      WritePrivateProfileStringW(INI_SECTION, INI_EFFECTS_LIMIT, L"3000", ini_path.c_str());
      WritePrivateProfileStringW(INI_SECTION, INI_EFFECTS_TIMES, L"1", ini_path.c_str());
    } else if (mode_key == 2) {  // no value of the key: the walk below reads no node
      WritePrivateProfileStringW(INI_SECTION, INI_EFFECTS_TIMES, L"2", ini_path.c_str());
    }
    write_game();
    const auto [plugin, result] = init_copy((std::wstring(L"effects_mode_") + std::to_wstring(mode_key)).c_str(), MODULE_NAME, api);
    if (result != 0) {
      Expect(false, "dll: init for an EffectsMode case");
      continue;
    }
    const uint32_t effect_bits = ((mode_key == 1) ? (CORE_EFFECTS | CORE_EFFECTS_AUTO) : ((mode_key == 2) ? CORE_EFFECTS : 0));
    char mode_line[96];
    std::snprintf(mode_line, sizeof(mode_line), "renodx_attila64: parallel effects mode %s (ini EffectsMode)",
                  EFFECTS_MODE_WORDS[EffectsModeOf(effect_bits)]);
    Expect(plugin.block->core_wanted.load() == (CORE_WANTED_DEFAULT | effect_bits) && Logged(mode_line)
               && Logged("EffectsMode=7 is not 0, 1 or 2 (no change)") == (mode_key == 7),
           "dll: the EffectsMode key sets the two effect bits at init and says the mode");
    Expect(Logged("parallel effects: Automatic on from 3000, off below 2400 (test key EffectsLimit, only with EffectKindLimit 0)") == (mode_key == 1)
               && Logged("effects times: on (test key EffectsTimes)") == (mode_key == 1),
           "dll: the test keys EffectsLimit and EffectsTimes are read at init, and silent without them");
    plugin.game_started(&api);
    if (mode_key == 1) continue;  // Automatic reads a node's table: effect_guard_test
    const auto walk_site = reinterpret_cast<EffectWalkFn>(uintptr_t{SITES[LABEL_EFFECT_WALK_ENTRY].address});
    *at(EFFECT_FLAG) = 0;
    walk_site(nullptr, 0.f, 0.f);
    Expect(Logged("renodx_attila64: parallel effects: offered (loader guards in place)")
               && Logged("renodx_attila64: EFFECT_WALK_ENTRY: first call (thread ") && *at(EFFECT_FLAG) == ((mode_key == 2) ? 1 : 0),
           "dll: the walk's first call says so, and On stores 1 in the game's flag");
    plugin.block->core_wanted.fetch_xor(CORE_EFFECTS);
    walk_site(nullptr, 0.f, 0.f);
    Expect(*at(EFFECT_FLAG) == ((mode_key == 2) ? 0 : 1), "dll: the add-on's change of the mode shows at the next walk");
    WriteTweakObjects();
  }
  set_ini_key_off(nullptr);

  // The game's parallel effect flag is offered only behind the loader's guards: with one guard entry that is not the
  // loader's hook, or with the game's read of the flag changed, its slot is ABSENT (the row's hook is in and inert).
  for (const bool guard_case : {true, false}) {
    uint8_t* changed = at(guard_case ? EFFECT_GUARD_ENTRIES[1] : (EFFECT_FLAG_READ_ADDRESS + 2));
    write_game();
    *changed ^= 1;
    const auto [plugin, result] = init_copy((guard_case ? L"effect_guard" : L"effect_flag_read"), MODULE_NAME, api);
    if (result == 0) {
      plugin.game_started(&api);
    }
    *changed ^= 1;
    char absent_line[96];
    std::snprintf(absent_line, sizeof(absent_line), "renodx_attila64: tweaks: %zu checked, %zu ok, 3 absent", TWEAKS.size() - 3,
                  TWEAKS.size() - 3);
    Expect(result == 0 && (plugin.block->rows_applied & RowBit(ROW_PARALLEL_EFFECTS)) != 0
               && plugin.block->tweaks[tweaks::LOADER_FLAG_TWEAK].verdict == VERDICT_ABSENT
               && plugin.block->tweaks[tweaks::LOADER_FLAG_TWEAK].value_address == 0 && Logged(absent_line)
               && Logged(guard_case ? "renodx_attila64: parallel effects: not offered (0x34e0170 not the loader's)"
                                    : "renodx_attila64: parallel effects: not offered (flag read differs)")
               && !Logged("parallel effects: offered"),
           "dll: the parallel effect flag is not offered without the loader's guards or with another flag read");
  }

  // The hand-over row: its two entry hooks, its two points' mid-function sites and the 1000-tick line. In by default
  // with its switch on (the first point's; the second's off). This image is not the game's code, so the row's code
  // check fails at every init with the row in (lane "code differs", one line) and the row's switch can never act here:
  // tests\hand_over_test.cpp has the points.
  {
    const Site& check_site = SITES[LABEL_CHECK_ENTRY];
    const Site& tick_site = SITES[LABEL_TICK_ENTRY];
    const Site& point_site = SITES[LABEL_HANDOVER_POINT_1];
    const Site& late_point_site = SITES[LABEL_HANDOVER_POINT_2];
    const uint32_t hand_over = RowBit(ROW_HAND_OVER);
    const auto tick = reinterpret_cast<TickFn>(uintptr_t{tick_site.address});
    const auto model_update = reinterpret_cast<ModelUpdateFn>(uintptr_t{check_site.address});
    // A battle in beside mode with a tick task (the fake tick function reads its mode byte, as the game's does).
    std::vector<uint8_t> battle(hand_over::BATTLE_TICK_TASK + sizeof(uint64_t));
    battle[hand_over::BATTLE_BESIDE] = 1;
    battle[hand_over::BATTLE_TICK_TASK] = 1;
    int tick_record = 0;
    const auto all_in = [&] {
      return *at(check_site.address) == 0xe9 && *at(tick_site.address) == 0xe9 && *at(point_site.address) == 0xe9
             && *at(late_point_site.address) == 0xe9;
    };
    const auto all_untouched = [&] {
      return site_untouched(check_site) && site_untouched(tick_site) && site_untouched(point_site)
             && site_untouched(late_point_site);
    };
    const auto hand_over_lines = [] {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(
          log_lines, [](const std::string& line) { return line.find("hand-over: ") != std::string::npos; });
    };
    // The lines that name one of the four sites (its site line, its first call).
    const auto site_lines = [] {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines, [](const std::string& line) {
        return line.find("CHECK_ENTRY") != std::string::npos || line.find("TICK_ENTRY") != std::string::npos
               || line.find("HANDOVER_POINT_1") != std::string::npos
               || line.find("HANDOVER_POINT_2") != std::string::npos;
      });
    };
    const auto lane_of = [](const Plugin& plugin) {
      return (plugin.block->engine_status.load() >> ENGINE_HAND_OVER_SHIFT) & ENGINE_LANE_MASK;
    };
    constexpr const char* CODE_LINE = "renodx_attila64: hand-over: game code differs (0x571090+0x21d)";
    // Whose code the game's step returned to last: this exe's (the hook passed the step on with a tail call), or the
    // DLL's (its hook called the step and stamped its end).
    const auto step_returned_here = [&] {
      HMODULE owner = nullptr;
      GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         *reinterpret_cast<LPCWSTR*>(STEP_RETURN), &owner);
      return owner == GetModuleHandleW(nullptr);
    };
    // An init with `keys` 1 and `off_key` 0 (nullptr: none), and one byte of `changed`'s site changed (LABEL_COUNT:
    // none).
    const auto hand_over_case = [&](const wchar_t* folder, std::initializer_list<const wchar_t*> keys,
                                    const wchar_t* off_key, SiteLabel changed) {
      set_ini_key_off(off_key);
      for (const wchar_t* key : keys) {
        WritePrivateProfileStringW(INI_SECTION, key, L"1", ini_path.c_str());
      }
      write_game();
      if (changed != LABEL_COUNT) {
        *at(SITES[changed].address + SITES[changed].length - 1) ^= 1;
      }
      return init_copy(folder, MODULE_NAME, api);
    };
    // The battle core's parts off: this thread ran the game's start, and a step here would hold the render core.
    const auto start_game = [&](const Plugin& plugin) {
      plugin.game_started(&api);
      plugin.block->core_wanted.fetch_and(~(CORE_BATTLE | CORE_RENDER));
    };

    // No key: the row is in, its switch on (the first point's bit in the build's default, ATN 12-15; the second's
    // not), nothing measures.
    {
      const auto [plugin, result] = hand_over_case(L"hand_over_default", {}, nullptr, LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_tried == ALL_ROWS
                 && (ALL_ROWS & hand_over) != 0 && plugin.block->rows_refused == OFF_ROWS
                 && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT
                 && (CORE_WANTED_DEFAULT & (CORE_HAND_OVER_POINT | CORE_HAND_OVER_POINT_2)) == CORE_HAND_OVER_POINT
                 && all_in()
                 && Logged("renodx_attila64: site CHECK_ENTRY 0xce75f0: applied")
                 && Logged("renodx_attila64: site TICK_ENTRY 0xb99870: applied")
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: applied")
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: applied") && site_lines() == 4
                 && Logged(", hand over on") && lane_of(plugin) == ENGINE_CODE_DIFFERS && Logged(CODE_LINE)
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)") && hand_over_lines() == 2
                 && !Logged("test key HandOverPoints"),
             "hand-over: without a key the row's four sites are in, the first point's switch on and the second's off "
             "(no test key line), the lane and the line for this image's code");
      // The node clears row is in here too, and its init check fails on this image: the game's start takes init's
      // result, so it neither checks again (no second line) nor makes a pool.
      const auto node_clears_lines = [] {
        const std::shared_lock lock(log_mutex);
        return std::ranges::count_if(
            log_lines, [](const std::string& line) { return line.find("node clears: ") != std::string::npos; });
      };
      const auto node_clears_at_init = node_clears_lines();
      start_game(plugin);
      Expect((ALL_ROWS & RowBit(ROW_NODE_CLEARS)) != 0 && node_clears_at_init >= 1
                 && Logged("renodx_attila64: node clears: game code differs (")
                 && node_clears_lines() == node_clears_at_init && !Logged("renodx_attila64: node clears: pool")
                 && !Logged("renodx_attila64: node clears: no pool"),
             "node clears: init's check failed, so the game's start neither checks again nor makes a pool");
      char sites_in[64];
      std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT);
      Expect(hand_over_lines() == 3 && Logged("renodx_attila64: hand-over: task fetch 0x6e88f0: ") && site_lines() == 4
                 && Logged(sites_in) && step_once() && step_returned_here(),
             "hand-over: without a key the game's start writes the task fetch line, and the step is passed on with a "
             "tail call");
    }
    // HandOver=0 alone: the row's own key 0, so its four sites say skipped (OFF) as every row's do.
    {
      const auto [plugin, result] = hand_over_case(L"hand_over_off", {}, ROW_INI_KEYS[ROW_HAND_OVER], LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_tried == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && all_untouched()
                 && Logged("renodx_attila64: site CHECK_ENTRY 0xce75f0: skipped (OFF)")
                 && Logged("renodx_attila64: site TICK_ENTRY 0xb99870: skipped (OFF)")
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: skipped (OFF)")
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: skipped (OFF)") && site_lines() == 4
                 && Logged(", hand over off") && lane_of(plugin) == ENGINE_OFF_INI && hand_over_lines() == 0,
             "hand-over: HandOver=0 leaves the sites out, each with its skipped (OFF) line; the lane says so, no code "
             "line");
    }
    // HandOverMeasure=1: the 1000-tick line from the DLL's own hooks; the task fetch holds other bytes.
    {
      constexpr std::array<uint8_t, 5> OTHER_FETCH = {0x48, 0x89, 0x5c, 0x24, 0x08};
      std::memcpy(at(hand_over::FETCH_ENTRY), OTHER_FETCH.data(), OTHER_FETCH.size());
      const auto [plugin, result] = hand_over_case(L"hand_over_measure", {INI_HAND_OVER_MEASURE}, nullptr, LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_tried == ALL_ROWS
                 && plugin.block->rows_refused == OFF_ROWS && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT
                 && all_in() && Logged(", hand over on") && Logged(CODE_LINE)
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure on)") && hand_over_lines() == 2,
             "hand-over: HandOverMeasure=1 only turns the measuring on: the sites in, the switch at its default (on)");
      start_game(plugin);
      Expect(Logged("renodx_attila64: hand-over: task fetch 0x6e88f0: other bytes 48 89 5c 24 08")
                 && hand_over_lines() == 3,
             "hand-over: the game's start says what stands at the task fetch (other bytes)");
      bool passed_on = true;
      for (int call = 0; call < 1000; ++call) {
        if (call >= 1 && call <= 3) {
          passed_on = step_once() && !step_returned_here() && passed_on;
        }
        if (call == 999) {
          Expect(hand_over_lines() == 3, "hand-over: no 1000-tick line before the 1000th tick");
        }
        passed_on = tick(battle.data(), &tick_record) == TICK_SITE_RESULT && passed_on;
      }
      const bool line_holds = [] {
        constexpr std::string_view LINE_START =
            "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 0, wait mean ";
        const std::shared_lock lock(log_mutex);
        const std::string_view line = log_lines.back();
        return line.starts_with(LINE_START) && line.find(" ms (n 3), h mean ") != std::string_view::npos
               && line.ends_with(" ms (n 3)");
      }();
      Expect(passed_on && line_holds && hand_over_lines() == 4,
             "hand-over: measuring, the DLL's line at the 1000th tick, with three steps called between their stamps");
      std::array<uint8_t, 0x28> update_result = {};
      Expect(model_update(update_result.data(), &tick_record) == update_result.data()
                 && Logged("renodx_attila64: CHECK_ENTRY: first call (thread ")
                 && Logged("renodx_attila64: TICK_ENTRY: first call (thread ")
                 && !Logged("HANDOVER_POINT_1: first call"),
             "hand-over: the model update's hook passes the call on; both hooks say their first call");
    }
    // HandOver=1 alone: the row's switch on (the build's default holds its bit), no measuring; the task fetch holds the
    // game's bytes. The code check fails on this image, so the lane is "code differs" and the hooks pass every call on.
    {
      std::memcpy(at(hand_over::FETCH_ENTRY), hand_over::FETCH_ENTRY_BYTES.data(), hand_over::FETCH_ENTRY_BYTES.size());
      const auto [plugin, result] =
          hand_over_case(L"hand_over_on", {ROW_INI_KEYS[ROW_HAND_OVER]}, nullptr, LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && all_in()
                 && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT
                 && lane_of(plugin) == ENGINE_CODE_DIFFERS && Logged(CODE_LINE)
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)") && hand_over_lines() == 2,
             "hand-over: HandOver=1 keeps the row's switch on (the build's default), without measuring");
      start_game(plugin);
      bool passed_on = step_once() && step_returned_here();
      for (int call = 0; call < 1000; ++call) {
        passed_on = tick(battle.data(), &tick_record) == TICK_SITE_RESULT && passed_on;
      }
      std::array<uint8_t, 0x28> update_result = {};
      Expect(passed_on && model_update(update_result.data(), &tick_record) == update_result.data()
                 && Logged("renodx_attila64: hand-over: task fetch 0x6e88f0: the game's bytes")
                 && hand_over_lines() == 3 && lane_of(plugin) == ENGINE_CODE_DIFFERS,
             "hand-over: not measuring, 1000 ticks write no line and the step is passed on with a tail call; the task "
             "fetch holds the game's bytes; the switch on changes nothing where the code is not the game's");
    }
    // HandOver=0 wins over the test key.
    {
      const auto [plugin, result] =
          hand_over_case(L"hand_over_off_measure", {INI_HAND_OVER_MEASURE}, ROW_INI_KEYS[ROW_HAND_OVER], LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_tried == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && all_untouched()
                 && Logged("renodx_attila64: site CHECK_ENTRY 0xce75f0: skipped (OFF)")
                 && Logged("renodx_attila64: site TICK_ENTRY 0xb99870: skipped (OFF)")
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: skipped (OFF)")
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: skipped (OFF)") && site_lines() == 4
                 && Logged(", hand over off")
                 && Logged("renodx_attila64: hand-over: HandOverMeasure=1, but the row is not in: no lines")
                 && hand_over_lines() == 1,
             "hand-over: HandOver=0 with HandOverMeasure=1 leaves the sites out and says so");
      start_game(plugin);
      Expect(hand_over_lines() == 1, "hand-over: the row out, no task fetch line at the game's start");
    }
    // One changed byte in any of the four sites: the row is refused whole, no site is written; the code check is not
    // run for a row that is not in.
    constexpr std::array<SiteLabel, 4> ROW_LABELS = {LABEL_CHECK_ENTRY, LABEL_TICK_ENTRY, LABEL_HANDOVER_POINT_1,
                                                     LABEL_HANDOVER_POINT_2};
    for (const SiteLabel changed : ROW_LABELS) {
      const wchar_t* folder = L"hand_over_point_2_differs";
      switch (changed) {
        case LABEL_CHECK_ENTRY:      folder = L"hand_over_check_differs"; break;
        case LABEL_TICK_ENTRY:       folder = L"hand_over_tick_differs"; break;
        case LABEL_HANDOVER_POINT_1: folder = L"hand_over_point_differs"; break;
        default:                     break;
      }
      const auto [plugin, result] = hand_over_case(folder, {}, nullptr, changed);
      bool others_untouched = true;
      for (const SiteLabel label : ROW_LABELS) {
        others_untouched = others_untouched && *at(SITES[label].address) != 0xe9
                           && (label == changed || site_untouched(SITES[label]));
      }
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over) && plugin.block->rows_tried == ALL_ROWS
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && others_untouched
                 && Logged("CHECK_ENTRY 0xce75f0: skipped (") && Logged("TICK_ENTRY 0xb99870: skipped (")
                 && Logged("HANDOVER_POINT_1 0x574c7f: skipped (") && Logged("HANDOVER_POINT_2 0x574c8c: skipped (")
                 && Logged(", hand over off") && lane_of(plugin) == ENGINE_CODE_DIFFERS && hand_over_lines() == 0,
             "hand-over: one changed byte in any of its sites refuses the row, all four stay unwritten, no code line");
      start_game(plugin);
      Expect(hand_over_lines() == 0, "hand-over: the row refused, no task fetch line at the game's start");
    }
    // The loader refuses the second hook: the first one stays in (a hook cannot come out) and passes its calls on; the
    // row is out, so nothing measures: the step is still passed on with a tail call.
    {
      set_ini_key_off(nullptr);
      WritePrivateProfileStringW(INI_SECTION, INI_HAND_OVER_MEASURE, L"1", ini_path.c_str());
      write_game();
      // TICK_ENTRY's hook call: the number of this start's hook calls before it.
      failing_hook_calls = uint64_t{1} << static_cast<uint32_t>(std::ranges::count_if(
          SITES.begin(), SITES.begin() + LABEL_TICK_ENTRY, [](const Site& site) {
            return site.kind == SITE_HOOK && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0;
          }));
      const auto [plugin, result] = init_copy(L"hand_over_second_hook", MODULE_NAME, api);
      Expect(result == 0 && failing_hook_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && *at(check_site.address) == 0xe9
                 && site_untouched(tick_site) && site_untouched(point_site) && site_untouched(late_point_site)
                 && Logged("renodx_attila64: site TICK_ENTRY 0xb99870: skipped (NO_MEMORY)")
                 && Logged("renodx_attila64: hand-over: HandOverMeasure=1, but the row is not in: no lines")
                 && lane_of(plugin) == ENGINE_CODE_DIFFERS && hand_over_lines() == 1,
             "hand-over: the second hook refused, the row is out and says so");
      start_game(plugin);
      std::array<uint8_t, 0x28> update_result = {};
      Expect(step_once() && step_returned_here()
                 && model_update(update_result.data(), &tick_record) == update_result.data() && hand_over_lines() == 1,
             "hand-over: the row refused, nothing measures (the step keeps its tail call), the hook left in passes on");
    }
    // No memory for the first point's stub: both hooks stay in and pass their calls on, both points keep the game's
    // bytes (the second as its row's site: skipped (ROW)), the row is out.
    {
      set_ini_key_off(nullptr);
      write_game();
      // The code memory asked for before the point's: the stub of each hook and of the sprite site before it.
      failing_code_calls = uint64_t{1} << static_cast<uint32_t>(std::ranges::count_if(
          SITES.begin(), SITES.begin() + LABEL_HANDOVER_POINT_1, [](const Site& site) {
            return (site.kind == SITE_HOOK || site.kind == SITE_MID)
                   && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0;
          }));
      const auto [plugin, result] = init_copy(L"hand_over_point_memory", MODULE_NAME, api);
      Expect(result == 0 && failing_code_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && *at(check_site.address) == 0xe9
                 && *at(tick_site.address) == 0xe9 && site_untouched(point_site) && site_untouched(late_point_site)
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: skipped (NO_MEMORY)")
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: skipped (ROW)")
                 && Logged(", hand over off") && lane_of(plugin) == ENGINE_CODE_DIFFERS && hand_over_lines() == 0,
             "hand-over: no memory for the first point's stub, the row is out (no init line, no code line), its hooks "
             "stay in, the second point is not tried");
      start_game(plugin);
      std::array<uint8_t, 0x28> update_result = {};
      Expect(hand_over_lines() == 0 && tick(battle.data(), &tick_record) == TICK_SITE_RESULT
                 && model_update(update_result.data(), &tick_record) == update_result.data(),
             "hand-over: the row out for its point, no task fetch line, both hooks left in pass their calls on");
    }
    // No memory for the second point's stub: both hooks and the first point's stub stay in (a mid-function site cannot
    // come out), the second point keeps the game's bytes, the row is out.
    {
      set_ini_key_off(nullptr);
      write_game();
      failing_code_calls = uint64_t{1} << static_cast<uint32_t>(std::ranges::count_if(
          SITES.begin(), SITES.begin() + LABEL_HANDOVER_POINT_2, [](const Site& site) {
            return (site.kind == SITE_HOOK || site.kind == SITE_MID)
                   && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0;
          }));
      const auto [plugin, result] = init_copy(L"hand_over_point_2_memory", MODULE_NAME, api);
      Expect(result == 0 && failing_code_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over)
                 && plugin.block->rows_refused == (OFF_ROWS | hand_over) && *at(check_site.address) == 0xe9
                 && *at(tick_site.address) == 0xe9 && *at(point_site.address) == 0xe9
                 && site_untouched(late_point_site)
                 && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: applied")
                 && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: skipped (NO_MEMORY)")
                 && Logged(", hand over off") && lane_of(plugin) == ENGINE_CODE_DIFFERS && hand_over_lines() == 0,
             "hand-over: no memory for the second point's stub, the row is out (no init line, no code line), its hooks "
             "and its first point's stub stay in");
      start_game(plugin);
      std::array<uint8_t, 0x28> update_result = {};
      Expect(hand_over_lines() == 0 && lane_of(plugin) == ENGINE_CODE_DIFFERS
                 && tick(battle.data(), &tick_record) == TICK_SITE_RESULT
                 && model_update(update_result.data(), &tick_record) == update_result.data(),
             "hand-over: the row out for its second point, no task fetch line, both hooks left in pass their calls on");
    }
    // The test key HandOverPoints: only 2 sets the second point's bit, only with the row in, and says so once.
    {
      // An init with the install key `hand_over_key` (nullptr: none) and the test key `points_key`.
      const auto points_case = [&](const wchar_t* folder, const wchar_t* hand_over_key, const wchar_t* points_key) {
        set_ini_key_off(nullptr);
        if (hand_over_key != nullptr) {
          WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_HAND_OVER], hand_over_key, ini_path.c_str());
        }
        WritePrivateProfileStringW(INI_SECTION, INI_HAND_OVER_POINTS, points_key, ini_path.c_str());
        write_game();
        return init_copy(folder, MODULE_NAME, api);
      };
      const auto key_lines = [] {
        const std::shared_lock lock(log_mutex);
        return std::ranges::count(log_lines, std::string("renodx_attila64: hand-over: test key HandOverPoints=2"));
      };
      {
        const auto [plugin, result] = points_case(L"hand_over_points_on", L"1", L"2");
        Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && all_in()
                   && plugin.block->core_wanted.load() == (CORE_WANTED_DEFAULT | CORE_HAND_OVER_POINT_2)
                   && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)") && key_lines() == 1
                   && hand_over_lines() == 3,
               "hand-over: HandOver=1 with HandOverPoints=2 holds both points' bits, the key's line once");
      }
      {
        const auto [plugin, result] = points_case(L"hand_over_points_alone", nullptr, L"2");
        Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && all_in()
                   && plugin.block->core_wanted.load() == (CORE_WANTED_DEFAULT | CORE_HAND_OVER_POINT_2)
                   && Logged("renodx_attila64: hand-over: sites in (switch on, measure off)") && key_lines() == 1
                   && hand_over_lines() == 3,
               "hand-over: HandOverPoints=2 alone adds only the second point's bit: the row's switch stays at its "
               "default (on)");
      }
      for (const auto& [folder, points_key] :
           {std::pair<const wchar_t*, const wchar_t*>{L"hand_over_points_0", L"0"},
            std::pair<const wchar_t*, const wchar_t*>{L"hand_over_points_1", L"1"},
            std::pair<const wchar_t*, const wchar_t*>{L"hand_over_points_3", L"3"}}) {
        const auto [plugin, result] = points_case(folder, L"1", points_key);
        Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && all_in()
                   && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT
                   && key_lines() == 0 && hand_over_lines() == 2,
               "hand-over: HandOverPoints 0, 1 or 3 changes nothing: no bit, no line");
      }
      {
        const auto [plugin, result] = points_case(L"hand_over_points_off", L"0", L"2");
        Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~hand_over) && all_untouched()
                   && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT && key_lines() == 0
                   && Logged("renodx_attila64: site HANDOVER_POINT_1 0x574c7f: skipped (OFF)")
                   && Logged("renodx_attila64: site HANDOVER_POINT_2 0x574c8c: skipped (OFF)") && site_lines() == 4
                   && hand_over_lines() == 0,
               "hand-over: HandOver=0 wins over HandOverPoints=2: the four sites out, no bit, no line");
      }
    }
    // Without the battle core row no step is stamped; the task fetch holds the loader's hook (the fake loader's, once
    // for this game image: its entry stays hooked).
    {
      const auto [plugin, result] =
          hand_over_case(L"hand_over_no_core", {INI_HAND_OVER_MEASURE}, ROW_INI_KEYS[ROW_CPU_PLACEMENT], LABEL_COUNT);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_CPU_PLACEMENT)) && all_in()
                 && Logged("renodx_attila64: hand-over: sites in (switch on, measure on)")
                 && Logged("renodx_attila64: hand-over: the battle core row is not in: wait, h and other threads print -")
                 && hand_over_lines() == 3,
             "hand-over: measuring without the battle core row says what the line will lack");
      Expect(FakeHook(hand_over::FETCH_ENTRY, at(hand_over::FETCH_ENTRY), 5, reinterpret_cast<void*>(&FakeLog))
                 != nullptr,
             "the fake loader hooks the task fetch");
      plugin.game_started(&api);
      Expect(Logged("renodx_attila64: hand-over: task fetch 0x6e88f0: the loader's hook") && hand_over_lines() == 4,
             "hand-over: the game's start finds the loader's hook at the task fetch");
    }
    set_ini_key_off(nullptr);
  }

  set_ini_key_off(INI_ENABLED);
  write_game();
  {
    const auto [plugin, result] = init_copy(L"off", MODULE_NAME, api);
    Expect(result == 1 && status_of(plugin) == STATUS_OFF && Logged("Enabled=0") && every_site_untouched()
               && !Logged("loader frame cap"),
           "dll: Enabled=0 refuses and writes nothing");
  }
  // The soldier parts row's own refusal line (main.cpp), counted: it is logged once for the row, not per site.
  const auto soldier_parts_lines = [] {
    const std::shared_lock lock(log_mutex);
    return std::ranges::count(
        log_lines,
        std::string("renodx_attila64: soldier parts: the model detail row is not in, the soldier parts row stays out"));
  };
  // Every row of the fake game (the sites table says which).
  for (uint32_t row_index = 0; row_index < ROW_COUNT; ++row_index) {
    const auto row = static_cast<Row>(row_index);
    if ((ALL_ROWS & RowBit(row)) == 0) continue;
    set_ini_key_off(ROW_INI_KEYS[row]);
    write_game();
    const auto [plugin, result] = init_copy(ROW_INI_KEYS[row], MODULE_NAME, api);
    // The soldier parts row needs the model detail row, whose hook applies its scale.
    const uint32_t dependents = ((row == ROW_MODEL_DETAIL) ? RowBit(ROW_SOLDIER_PARTS) : 0);
    const uint32_t others = ALL_ROWS & ~RowBit(row) & ~dependents;
    // A patch, check or data site keeps the game's bytes without a key, in or out; so does the sky cube row's
    // mid-function site off the DirectX 11 route.
    bool only_its_site_untouched = true;
    for (const Site& site : SITES) {
      only_its_site_untouched = only_its_site_untouched
                                && site_untouched(site)
                                       == (site.row == row || (OFF_ROWS & RowBit(static_cast<Row>(site.row))) != 0
                                           || site.kind == SITE_PATCH || site.row == ROW_SKY_CUBE
                                           || site.kind == SITE_CHECK
                                           || site.kind == SITE_DATA);
    }
    Expect(result == 0 && status_of(plugin) == STATUS_READY && plugin.block->rows_applied == others
               && plugin.block->rows_refused == (RowBit(row) | dependents | OFF_ROWS)
               && plugin.block->rows_tried == (others | dependents) && Logged("skipped (OFF)") && only_its_site_untouched,
           "dll: a row's install key 0 leaves that row out, and out of the rows tried");
    Expect(soldier_parts_lines() == ((row == ROW_MODEL_DETAIL) ? 1 : 0)
               && Logged("PARTS_PROLOGUE 0x33f2690: skipped (ROW)") == (row == ROW_MODEL_DETAIL)
               && Logged("PARTS_CALL 0x33f2cb8: skipped (ROW)") == (row == ROW_MODEL_DETAIL)
               && Logged(", soldier parts off") == (row == ROW_MODEL_DETAIL || row == ROW_SOLDIER_PARTS)
               && Logged(", model detail off") == (row == ROW_MODEL_DETAIL),
           "dll: the model detail row's key 0 refuses the soldier parts row too (tried, its own line once, both check "
           "sites skipped by the row); no other row's key does");
    // The battle step row's own key 0 is its lane's word, with the game's code not read; with the row in, this image
    // is game code it does not know.
    // The contact split row's the same, in its own lane.
    Expect(plugin.block->engine_status.load()
                   == ((uint32_t{(row == ROW_BATTLE_STEP) ? ENGINE_OFF_INI : ENGINE_CODE_DIFFERS} << ENGINE_STEP_SHIFT)
                       | (uint32_t{(row == ROW_CONTACT_SPLIT) ? ENGINE_OFF_INI : ENGINE_CODE_DIFFERS} << ENGINE_SPLIT_SHIFT)
                       | (uint32_t{(row == ROW_HAND_OVER) ? ENGINE_OFF_INI : ENGINE_CODE_DIFFERS} << ENGINE_HAND_OVER_SHIFT))
               && Logged("battle step: ") == (row != ROW_BATTLE_STEP) && Logged("contact split: ") == (row != ROW_CONTACT_SPLIT)
               && Logged("hand-over: ") == (row != ROW_HAND_OVER),
           "dll: an engine row's key 0 is its lane's off, without a line");
    Expect(Logged("renodx_attila64: site CONTACT_ENTRY 0x5df300: skipped (OFF)") == (row == ROW_CONTACT_SPLIT)
               && Logged(", contact split off") == (row == ROW_CONTACT_SPLIT)
               && Logged(", contact split on") == (row != ROW_CONTACT_SPLIT)
               && plugin.block->core_wanted.load() == CORE_WANTED_DEFAULT,
           "dll: the contact split row's key 0 is its site's skipped (OFF) line and its word off in the rows line");
    Expect(Logged("renodx_attila64: site LIST_WARM_ENTRY 0x354ca10: skipped (OFF)") == (row == ROW_LIST_WARM)
               && Logged("renodx_attila64: site LIST_WARM_ENTRY 0x354ca10: applied") == (row != ROW_LIST_WARM)
               && Logged(", list warm off") == (row == ROW_LIST_WARM)
               && Logged(", list warm on") == (row != ROW_LIST_WARM),
           "dll: the list warm row's key 0 is its site's skipped (OFF) line and its word off in the rows line");
    Expect(Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: skipped (OFF)") == (row == ROW_UNIT_COPY)
               && Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: applied") == (row != ROW_UNIT_COPY)
               && Logged(", unit copy off") == (row == ROW_UNIT_COPY) && Logged(", unit copy on") == (row != ROW_UNIT_COPY)
               && Logged("renodx_attila64: unit copy: UnitCopy 0 in [Attila64Plugin.Values], the game's copies run")
                      == (row != ROW_UNIT_COPY),
           "dll: the unit copy row's key 0 is its site's skipped (OFF) line and its word off in the rows line; with "
           "the row in and no value key, its one line says the game's copies run");
    Expect(Logged("renodx_attila64: site SOLDIER_COLOUR_LOOP 0x354ba30: skipped (OFF)") == (row == ROW_SOLDIER_RUNS)
               && Logged("renodx_attila64: site SOLDIER_DEPTH_LOOP 0x354b670: applied") == (row != ROW_SOLDIER_RUNS)
               && Logged(", soldier runs off") == (row == ROW_SOLDIER_RUNS)
               && Logged(", soldier runs on") == (row != ROW_SOLDIER_RUNS) && !Logged("renodx_attila64: soldier runs: "),
           "dll: the soldier runs row's key 0 is its sites' skipped (OFF) lines and its word off in the rows line; init "
           "itself says nothing about the row");
    Expect(Logged("renodx_attila64: site PAIRS_ENTRY 0x79a690: skipped (OFF)") == (row == ROW_BATTLE_STEP)
               && Logged(", battle step off") == (row == ROW_BATTLE_STEP)
               && Logged(", battle step on") == (row != ROW_BATTLE_STEP),
           "dll: the battle step row's key 0 is its site's skipped (OFF) line and its word off in the rows line");
    Expect(Logged("renodx_attila64: site EFFECT_WALK_ENTRY 0x32fbf60: skipped (OFF)") == (row == ROW_PARALLEL_EFFECTS)
               && Logged(", parallel effects off") == (row == ROW_PARALLEL_EFFECTS)
               && Logged("parallel effects mode ") == (row != ROW_PARALLEL_EFFECTS),
           "dll: without the parallel effects row its site is skipped, its row is off and the mode key is not read");
    // Both core status words are built only with the row in (without it the RenderCore key is not read either).
    const bool built = (row != ROW_CPU_PLACEMENT);
    Expect(plugin.block->core_status.load() == (built ? (uint64_t{CORE_WAITING} << CORE_STATE_SHIFT) : 0)
               && plugin.block->render_core_status.load() == (built ? (uint32_t{CORE_NO_THREAD} << CORE_STATE_SHIFT) : 0),
           "dll: the core status words are built only with the CPU row applied");
    plugin.game_started(&api);
    Expect(Logged("renodx_attila64: parallel effects: not offered (its row is off)") == (row == ROW_PARALLEL_EFFECTS)
               && Logged("parallel effects: offered") == (row != ROW_PARALLEL_EFFECTS)
               && (plugin.block->tweaks[tweaks::LOADER_FLAG_TWEAK].verdict == VERDICT_ABSENT) == (row == ROW_PARALLEL_EFFECTS),
           "dll: without the parallel effects row the game's flag is not offered");
    Expect(Logged("renodx_attila64: render thread ") == built
               && plugin.block->render_core_status.load() == (built ? (uint32_t{CORE_WAITING} << CORE_STATE_SHIFT) : 0),
           "dll: the render thread is captured only with the CPU row applied");
  }
  set_ini_key_off(nullptr);

  // The camera cut row, off by default (every case above: its site the game's): in by its key 1 alone, its one site
  // hooked and unchanged at the game's start; with another party's byte there it is out, the byte kept, named once.
  for (const bool taken : {false, true}) {
    const Site& site = SITES[LABEL_CAMERA_CHANGE_ENTRY];
    constexpr uint32_t CUT = RowBit(ROW_CAMERA_CUT);
    set_ini_key_off(nullptr);
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_CAMERA_CUT], L"1", ini_path.c_str());
    write_game();
    if (taken) {
      *at(site.address) = 0xe9;
    }
    const auto [plugin, result] = init_copy((taken ? L"camera_cut_taken" : L"camera_cut"), MODULE_NAME, api);
    Expect(result == 0 && plugin.block->rows_applied == (taken ? ALL_ROWS : (ALL_ROWS | CUT))
               && plugin.block->rows_refused == (taken ? OFF_ROWS : (OFF_ROWS & ~CUT))
               && plugin.block->rows_tried == (ALL_ROWS | CUT) && *at(site.address) == 0xe9
               && (!taken || *at(site.address + 1) == site.window[SITE_MARGIN + 1])
               && Logged("renodx_attila64: site CAMERA_CHANGE_ENTRY 0xb6c190: applied") == !taken
               && Logged("renodx_attila64: site CAMERA_CHANGE_ENTRY 0xb6c190: skipped (DIFFERS)") == taken
               && Logged(", camera cut on") == !taken && Logged(", camera cut off") == taken,
           "camera cut: its key 1 puts the row in, its hook written; another party's byte keeps it out");
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == 0, "camera cut: the game's start finds the hook unchanged");
  }
  set_ini_key_off(nullptr);

  // The soldier identity row, off by default: in by its key 1 alone, its two sites hooked and the memory there for its
  // test arm; with another party's byte at either site both stay the game's and the site is named once; without the pass
  // draw row, whose hook hands its table over, out with a line of its own; without its memory out with another line.
  // Its two rigid part sites are a group of their own, off without the test arm SoldierIdRigid=1: with it another party's
  // byte at either keeps both the game's, and the row stays in with a line.
  {
    const Site& submit_site = SITES[LABEL_SOLDIER_SUBMIT_ENTRY];
    const Site& add_site = SITES[LABEL_SKINNED_ADD_ENTRY];
    const Site& rigid_site_1 = SITES[LABEL_RIGID_PART_ADD_1];
    const Site& rigid_site_2 = SITES[LABEL_RIGID_PART_ADD_2];
    const auto soldier_case = [&](const wchar_t* folder, const wchar_t* log_text, const wchar_t* other_key_off,
                                  const Site* changed, bool rigid_parts = false) {
      set_ini_key_off(other_key_off);
      WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_SOLDIER_ID], L"1", ini_path.c_str());
      if (log_text != nullptr) {
        WritePrivateProfileStringW(INI_SECTION, INI_SOLDIER_ID_LOG, log_text, ini_path.c_str());
      }
      if (rigid_parts) {
        WritePrivateProfileStringW(INI_SECTION, INI_SOLDIER_ID_RIGID, L"1", ini_path.c_str());
      }
      write_game();
      if (changed != nullptr) {
        *at(changed->address) = 0xe9;
      }
      return init_copy(folder, MODULE_NAME, api);
    };
    const auto lines_with = [](std::string_view text) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    constexpr uint32_t SOLDIER = RowBit(ROW_SOLDIER_ID);
    // The process's commit (the copy's image and what its init commits), for the case without the row's memory.
    const auto commit = [] {
      PROCESS_MEMORY_COUNTERS_EX counters = {.cb = sizeof(counters)};
      GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
      return uint64_t{counters.PrivateUsage};
    };
    uint64_t case_commit = 0;
    {
      const uint64_t commit_before = commit();
      const auto [plugin, result] = soldier_case(L"soldier_id", nullptr, nullptr, nullptr);
      case_commit = commit() - commit_before;
      Expect(result == 0 && plugin.block->version == VERSION && plugin.block->rows_applied == (ALL_ROWS | SOLDIER)
                 && plugin.block->rows_refused == (OFF_ROWS & ~SOLDIER) && *at(submit_site.address) == 0xe9
                 && *at(add_site.address) == 0xe9 && site_untouched(rigid_site_1) && site_untouched(rigid_site_2)
                 && Logged("renodx_attila64: site SOLDIER_SUBMIT_ENTRY 0xa56ad0: applied")
                 && Logged("renodx_attila64: site SKINNED_ADD_ENTRY 0x34185f0: applied")
                 && Logged("renodx_attila64: site RIGID_PART_ADD_1 0x33f3445: skipped (OFF)")
                 && Logged("renodx_attila64: site RIGID_PART_ADD_2 0x33f3bc2: skipped (OFF)") && Logged(", soldier id on")
                 && !Logged("renodx_attila64: soldier id: "),
             "soldier id: its key 1 puts the row in with its two hooks; the rigid parts' sites keep the game's bytes, no line more");
      *at(rigid_site_1.address) = 0xe9;
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && !Logged("RIGID_PART_ADD_1 changed after we patched it"),
             "soldier id: the game's start finds both hooks unchanged; another party's byte at a rigid part site, written "
             "after the init, is not the row's concern");
    }
    {
      const auto [plugin, result] = soldier_case(L"soldier_id_rigid", nullptr, nullptr, nullptr, true);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS | SOLDIER) && *at(submit_site.address) == 0xe9
                 && *at(add_site.address) == 0xe9 && *at(rigid_site_1.address) == 0xe9 && *at(rigid_site_2.address) == 0xe9
                 && Logged("renodx_attila64: site RIGID_PART_ADD_1 0x33f3445: applied")
                 && Logged("renodx_attila64: site RIGID_PART_ADD_2 0x33f3bc2: applied") && Logged(", soldier id on")
                 && !Logged("renodx_attila64: soldier id: "),
             "soldier id: the test arm SoldierIdRigid=1 writes the two rigid part stubs as well");
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0, "soldier id: with the rigid parts the game's start finds all four unchanged");
    }
    for (const Site* changed : {&submit_site, &add_site}) {
      const auto [plugin, result] = soldier_case(
          ((changed == &submit_site) ? L"soldier_id_submit_taken" : L"soldier_id_add_taken"), nullptr, nullptr, changed);
      const std::string taken = std::string("site ") + LABEL_WORDS[changed->label];
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_refused == OFF_ROWS
                 && plugin.block->rows_tried == (ALL_ROWS | SOLDIER) && *at(changed->address + 1) == changed->window[SITE_MARGIN + 1]
                 && site_untouched((changed == &submit_site) ? add_site : submit_site) && lines_with(taken) == 1
                 && lines_with("skipped (DIFFERS)") == 1 && Logged(", soldier id off"),
             "soldier id: another party's byte at one site: named once, neither site written, the row out");
    }
    {
      const auto [plugin, result] = soldier_case(L"soldier_id_rigid_off_taken", nullptr, nullptr, &rigid_site_2);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS | SOLDIER)
                 && plugin.block->rows_refused == (OFF_ROWS & ~SOLDIER) && site_untouched(rigid_site_1)
                 && std::memcmp(at(rigid_site_2.address) + 1, rigid_site_2.window.data() + SITE_MARGIN + 1,
                                rigid_site_2.length - 1) == 0
                 && lines_with("skipped (DIFFERS)") == 0 && !Logged("renodx_attila64: soldier id: ")
                 && Logged(", soldier id on"),
             "soldier id: without the test arm another party's byte at a rigid part site refuses nothing");
    }
    for (const Site* changed : {&rigid_site_1, &rigid_site_2}) {
      const auto [plugin, result] = soldier_case(
          ((changed == &rigid_site_1) ? L"soldier_id_rigid_1_taken" : L"soldier_id_rigid_2_taken"), nullptr, nullptr,
          changed, true);
      const Site& other = ((changed == &rigid_site_1) ? rigid_site_2 : rigid_site_1);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS | SOLDIER)
                 && plugin.block->rows_refused == (OFF_ROWS & ~SOLDIER) && *at(submit_site.address) == 0xe9
                 && *at(add_site.address) == 0xe9 && *at(changed->address + 1) == changed->window[SITE_MARGIN + 1]
                 && site_untouched(other) && lines_with(std::string("site ") + LABEL_WORDS[changed->label]) == 1
                 && lines_with("skipped (DIFFERS)") == 1
                 && lines_with(std::string("renodx_attila64: site ") + LABEL_WORDS[other.label] + " "
                               + ((other.label == LABEL_RIGID_PART_ADD_1) ? "0x33f3445" : "0x33f3bc2")
                               + ": skipped (GROUP)")
                        == 1
                 && lines_with("renodx_attila64: soldier id: the rigid parts' sites are out, the soldiers keep their "
                               "identity without them")
                        == 1
                 && Logged(", soldier id on"),
             "soldier id: another party's byte at a rigid part site: both stay the game's, the row in with its line");
    }
    {
      const auto [plugin, result] = soldier_case(L"soldier_id_no_pass_draw", L"1", ROW_INI_KEYS[ROW_PASS_DRAW], nullptr);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_PASS_DRAW))
                 && plugin.block->rows_refused == (OFF_ROWS | RowBit(ROW_PASS_DRAW)) && site_untouched(submit_site)
                 && site_untouched(add_site)
                 && lines_with("renodx_attila64: soldier id: the pass draw row is not in, the soldier id row stays out") == 1
                 && Logged("SOLDIER_SUBMIT_ENTRY 0xa56ad0: skipped (ROW)")
                 && Logged("SKINNED_ADD_ENTRY 0x34185f0: skipped (ROW)") && !Logged("SoldierIdLog"),
             "soldier id: without the pass draw row it stays out, its line once, its test arm not read");
    }
    {
      const auto [plugin, result] = soldier_case(L"soldier_id_log", L"100", nullptr, nullptr);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS | SOLDIER)
                 && Logged("renodx_attila64: soldier id: test arm SoldierIdLog=100: 600 frames of submits from that one on "
                           "are written beside the exe"),
             "soldier id: its test arm says what it writes");
    }
    // No TLS slot among the TEB's own 64 left for the init (this process holds them all): its stubs' gate would have no
    // slot to read, so the row is out with its line and none of its four sites is written.
    {
      std::vector<DWORD> held_slots;
      for (DWORD slot = TlsAlloc(); slot != TLS_OUT_OF_INDEXES; slot = TlsAlloc()) {
        held_slots.push_back(slot);
        if (slot >= TLS_MINIMUM_AVAILABLE) break;
      }
      const auto [plugin, result] = soldier_case(L"soldier_id_no_tls_slot", nullptr, nullptr, nullptr);
      for (const DWORD slot : held_slots) {
        TlsFree(slot);
      }
      Expect(!held_slots.empty() && held_slots.back() >= TLS_MINIMUM_AVAILABLE && result == 0
                 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_refused == OFF_ROWS
                 && plugin.block->rows_tried == (ALL_ROWS | SOLDIER) && site_untouched(submit_site)
                 && site_untouched(add_site) && site_untouched(rigid_site_1) && site_untouched(rigid_site_2)
                 && lines_with("renodx_attila64: soldier id: no TLS slot among the thread's own 64") == 1
                 && Logged("renodx_attila64: site SOLDIER_SUBMIT_ENTRY 0xa56ad0: skipped (ROW)")
                 && Logged("renodx_attila64: site SKINNED_ADD_ENTRY 0x34185f0: skipped (ROW)")
                 && Logged("renodx_attila64: site RIGID_PART_ADD_1 0x33f3445: skipped (OFF)")
                 && Logged("renodx_attila64: site RIGID_PART_ADD_2 0x33f3bc2: skipped (OFF)")
                 && Logged(", soldier id off"),
             "soldier id: no TLS slot among the thread's own 64: the row out with its line, its four sites skipped");
    }
    // The row's memory not there: a job's commit limit over the case, 16 MiB under what the same case took above (the
    // tables commit 33 MiB at once, nothing behind them more than a few pages), lifted after it. The process stays in
    // the job, without a limit.
    {
      JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit = {};
      limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
      limit.ProcessMemoryLimit = static_cast<SIZE_T>(commit() + case_commit - (uint64_t{16} << 20));
      const HANDLE job = CreateJobObjectW(nullptr, nullptr);
      const bool limited = job != nullptr && AssignProcessToJobObject(job, GetCurrentProcess()) != FALSE
                           && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit)) != FALSE;
      const auto [plugin, result] = soldier_case(L"soldier_id_no_memory", nullptr, nullptr, nullptr);
      limit.BasicLimitInformation.LimitFlags = 0;
      const bool lifted =
          limited && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit)) != FALSE;
      if (job != nullptr) {
        CloseHandle(job);
      }
      std::printf("  soldier id: the case took %llu MiB of commit; the next one ran under a limit 16 MiB lower\n",
                  case_commit >> 20);
      Expect(limited && lifted && case_commit > soldier_id::MEMORY_BYTES && result == 0
                 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_refused == OFF_ROWS
                 && plugin.block->rows_tried == (ALL_ROWS | SOLDIER) && *at(submit_site.address) == 0xe9
                 && *at(add_site.address) == 0xe9
                 && lines_with("renodx_attila64: soldier id: no memory for its tables, its hooks pass every call on") == 1
                 && Logged(", soldier id off"),
             "soldier id: without its memory the row is out with its line; its hooks stay in and pass every call on");
    }
  }
  set_ini_key_off(nullptr);

  // The three value keys that keep a row in and its work off: ListWarm, ParallelNodeClears and ContactPrefetch of
  // [Attila64Plugin.Values]. 0 is said in one line of the key's own row; any other number, or no key, says nothing.
  // Every row stays in either way (the add-on's page offers a row only while it is in).
  {
    constexpr const char* LIST_WARM_LINE =
        "renodx_attila64: list warm: ListWarm 0 in [Attila64Plugin.Values], nothing is prefetched";
    constexpr const char* NODE_CLEARS_LINE =
        "renodx_attila64: node clears: ParallelNodeClears 0, the game's own clears run";
    constexpr const char* CONTACT_PREFETCH_LINE =
        "renodx_attila64: contact split: ContactPrefetch 0, nothing is prefetched";
    const auto value_key_case = [&](const wchar_t* folder, const wchar_t* key, const wchar_t* key_text,
                                    bool list_warm_line, bool node_clears_line, bool contact_prefetch_line) {
      set_ini_key_off(nullptr);
      if (key != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, key, key_text, ini_path.c_str());
      }
      write_game();
      const auto [plugin, result] = init_copy(folder, MODULE_NAME, api);
      return result == 0 && plugin.block->rows_applied == ALL_ROWS && Logged(", node clears on")
             && Logged(", list warm on") && Logged(LIST_WARM_LINE) == list_warm_line
             && Logged(NODE_CLEARS_LINE) == node_clears_line && Logged(CONTACT_PREFETCH_LINE) == contact_prefetch_line;
    };
    Expect(value_key_case(L"work_keys_absent", nullptr, nullptr, false, false, false),
           "dll: without the three value keys no row says its work is off");
    Expect(value_key_case(L"list_warm_value_0", INI_LIST_WARM, L"0", true, false, false),
           "dll: ListWarm=0 keeps the list warm row in, with its line; the other rows say nothing");
    Expect(value_key_case(L"list_warm_value_2", INI_LIST_WARM, L"2", false, false, false),
           "dll: ListWarm=2 is on, as no key");
    Expect(value_key_case(L"node_clears_value_0", INI_PARALLEL_NODE_CLEARS, L"0", false, true, false),
           "dll: ParallelNodeClears=0 keeps the node clears row in, with its line; the other rows say nothing");
    Expect(value_key_case(L"node_clears_value_2", INI_PARALLEL_NODE_CLEARS, L"2", false, false, false),
           "dll: ParallelNodeClears=2 is on, as no key");
    Expect(value_key_case(L"contact_prefetch_value_0", INI_CONTACT_PREFETCH, L"0", false, false, true),
           "dll: ContactPrefetch=0 keeps every row in, with its line; the other rows say nothing");
    Expect(value_key_case(L"contact_prefetch_value_2", INI_CONTACT_PREFETCH, L"2", false, false, false),
           "dll: ContactPrefetch=2 is on, as no key");
    // FormationSort the same way, with the code check's line on this image where it is not 0.
    for (const wchar_t* key_text : {static_cast<const wchar_t*>(nullptr), L"0", L"2"}) {
      const bool off = key_text != nullptr && key_text[0] == L'0';
      const bool in = value_key_case((off ? L"formation_sort_0" : ((key_text == nullptr) ? L"formation_sort_absent" : L"formation_sort_2")),
                                     ((key_text == nullptr) ? nullptr : INI_FORMATION_SORT), key_text, false, false, false);
      Expect(in && Logged(", formation sort on")
                 && Logged("renodx_attila64: formation sort: FormationSort 0 in [Attila64Plugin.Values], the game's own sort runs") == off
                 && Logged("renodx_attila64: formation sort: game code differs (") == !off,
             "dll: FormationSort keeps its row in; 0 is said in one line and reads no code");
    }
    set_ini_key_off(nullptr);
  }

  // The particle sum row: its value key CachedParticleCount of [Attila64Plugin.Values] (on without it) and the check
  // mode's variable, each said in the row's one line, with the row and its three hooks in either way; then its three
  // sites, which go in whole or not at all.
  {
    constexpr std::array<SiteLabel, 3> PARTICLE_LABELS = {LABEL_PARTICLE_PASS, LABEL_PARTICLE_EPOCH, LABEL_PARTICLE_SUM};
    const std::string off_line = "renodx_attila64: cached particle count: off, the game's own sum runs (CachedParticleCount "
                                 "in [Attila64Plugin.Values])";
    const std::string on_line =
        "renodx_attila64: cached particle count: on (CachedParticleCount in [Attila64Plugin.Values])";
    const auto key_case = [&](const wchar_t* folder, const wchar_t* key_text, const wchar_t* check_variable,
                              const std::string& line) {
      set_ini_key_off(nullptr);
      if (key_text != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_CACHED_PARTICLE_COUNT, key_text, ini_path.c_str());
      }
      SetEnvironmentVariableW(L"RENODX_TW_COUNT_CHECK", check_variable);
      write_game();
      const auto [plugin, result] = init_copy(folder, MODULE_NAME, api);
      SetEnvironmentVariableW(L"RENODX_TW_COUNT_CHECK", nullptr);
      const bool hooks_in = std::ranges::all_of(PARTICLE_LABELS, [&](SiteLabel label) {
        return *at(SITES[label].address) == 0xe9;
      });
      const std::shared_lock lock(log_mutex);
      return result == 0 && plugin.block->rows_applied == ALL_ROWS && hooks_in && std::ranges::count(log_lines, line) == 1
             && std::ranges::count_if(log_lines, [](const std::string& logged) {
                  return logged.starts_with("renodx_attila64: cached particle count:");
                }) == 1;
    };
    Expect(key_case(L"particle_sum_absent", nullptr, nullptr, on_line),
           "dll: without CachedParticleCount the particle sum row is in, its hooks in, and its line says on");
    Expect(key_case(L"particle_sum_0", L"0", L"1", off_line),
           "dll: CachedParticleCount=0 is off, also with the check mode's variable set");
    Expect(key_case(L"particle_sum_1", L"1", nullptr, on_line), "dll: CachedParticleCount=1 is on");
    Expect(key_case(L"particle_sum_2", L"2", nullptr, on_line), "dll: CachedParticleCount=2 is on, as 1");
    Expect(key_case(L"particle_sum_check", L"1", L"1", on_line + ", check mode (RENODX_TW_COUNT_CHECK)"),
           "dll: CachedParticleCount=1 with RENODX_TW_COUNT_CHECK set is on in check mode");
    // Its thread (particle_ahead.hpp): only with the key on, only on the game's code as read (this fake game holds none
    // of it), and not with RENODX_TW_COUNT_AHEAD=0.
    const auto ahead_line = [&](const wchar_t* folder, const wchar_t* key_text, const wchar_t* ahead_variable) {
      SetEnvironmentVariableW(L"RENODX_TW_COUNT_AHEAD", ahead_variable);
      const bool in = key_case(folder, key_text, nullptr, ((key_text[0] == L'0') ? off_line : on_line));
      SetEnvironmentVariableW(L"RENODX_TW_COUNT_AHEAD", nullptr);
      std::string found = (in ? "" : "the row is not as its key says");
      const std::shared_lock lock(log_mutex);
      for (const std::string& logged : log_lines) {
        if (logged.starts_with("renodx_attila64: particles ahead: ")) found += logged;
      }
      return found;
    };
    Expect(ahead_line(L"particles_ahead_key_0", L"0", nullptr).empty(),
           "dll: CachedParticleCount=0 makes no thread and says nothing of it");
    Expect(ahead_line(L"particles_ahead_other_code", L"1", nullptr)
               == "renodx_attila64: particles ahead: game code differs (0x34ace20+0xa4)",
           "dll: on other game code the row is on without its thread, one line");
    Expect(ahead_line(L"particles_ahead_off", L"1", L"0") == "renodx_attila64: particles ahead: off (RENODX_TW_COUNT_AHEAD=0)",
           "dll: RENODX_TW_COUNT_AHEAD=0 leaves the row on without its thread");
    Expect(ahead_line(L"particles_ahead_1", L"1", L"1")
               == "renodx_attila64: particles ahead: game code differs (0x34ace20+0xa4)",
           "dll: any other value of the variable leaves the thread in");
    // T9: one site of the three with a changed byte: that site says so, the other two stay the game's (skipped by the
    // row), and the row is out without its line.
    const auto site_line = [](SiteLabel label, const char* words) {
      char line[128];
      std::snprintf(line, sizeof(line), "renodx_attila64: site %s %#x: %s", LABEL_WORDS[label], SITES[label].address, words);
      return std::string(line);
    };
    for (const SiteLabel changed : PARTICLE_LABELS) {
      set_ini_key_off(nullptr);
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_CACHED_PARTICLE_COUNT, L"1", ini_path.c_str());
      write_game();
      *at(SITES[changed].address) ^= 1;
      const std::wstring folder = L"particle_sum_site_" + std::to_wstring(changed);
      const auto [plugin, result] = init_copy(folder.c_str(), MODULE_NAME, api);
      const bool others_out = std::ranges::all_of(PARTICLE_LABELS, [&](SiteLabel label) {
        return label == changed
               || (site_untouched(SITES[label]) && Logged(site_line(label, "skipped (ROW)").c_str()));
      });
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_PARTICLE_SUM))
                 && plugin.block->rows_refused == (RowBit(ROW_PARTICLE_SUM) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
                 && Logged(site_line(changed, "skipped (DIFFERS)").c_str()) && others_out && Logged(", particle sum off")
                 && !Logged("cached particle count:"),
             "T9 dll: a changed byte at one of the particle sum row's three sites keeps all three out, the row off");
    }
    // The sum's hook refused by the loader after both epochs went in (a hook cannot come out): the sum's site stays
    // the game's and the row is out; the two epochs left in only count. The sum's site is the row's last for this.
    {
      const auto hooks_before = static_cast<uint32_t>(std::ranges::count_if(SITES, [](const Site& site) {
        return site.kind == SITE_HOOK && (ALL_ROWS & RowBit(static_cast<Row>(site.row))) != 0
               && site.label < LABEL_PARTICLE_SUM;
      }));
      set_ini_key_off(nullptr);
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_CACHED_PARTICLE_COUNT, L"1", ini_path.c_str());
      write_game();
      failing_hook_calls = uint64_t{1} << hooks_before;
      const auto [plugin, result] = init_copy(L"particle_sum_no_hook", MODULE_NAME, api);
      Expect(hooks_before < 32 && failing_hook_calls == 0 && result == 0
                 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_PARTICLE_SUM))
                 && site_untouched(SITES[LABEL_PARTICLE_SUM]) && *at(SITES[LABEL_PARTICLE_PASS].address) == 0xe9
                 && *at(SITES[LABEL_PARTICLE_EPOCH].address) == 0xe9
                 && Logged(site_line(LABEL_PARTICLE_SUM, "skipped (NO_MEMORY)").c_str()) && Logged(", particle sum off")
                 && !Logged("cached particle count:"),
             "dll: the sum's hook refused behind both epochs leaves the sum the game's and the row out");
      failing_hook_calls = 0;
    }
    set_ini_key_off(nullptr);
  }

  // The unit copy row (hooks.hpp CopyRecords): when its two hooks copy, seen through the sites themselves. The fake
  // game holds both write tasks' executes as the game file does (fake_loader.hpp), so the row's code check passes at
  // init and at the game's start; a case changes one byte of a copy call, a site or a key. After the start each
  // execute's code behind its hook's five bytes is replaced by a fake that counts its call and returns null (the check
  // no longer reads it), and each site is called on a fake task of two records: live = the ring holds both records
  // and the fake execute was not called; passed on = the fake execute was called once and the ring is untouched.
  {
    constexpr uintptr_t SOLDIER_EXECUTE = 0x354ca15;
    constexpr uintptr_t RIGID_EXECUTE = 0x354cfe5;
    constexpr uintptr_t SOLDIER_WRITE_RECORD = 0x6f0020;  // a PairsRecord each: the task and the calls
    constexpr uintptr_t RIGID_WRITE_RECORD = 0x6f0030;
    constexpr uintptr_t SOLDIER_COPY_CALL = SOLDIER_EXECUTE + 0x3e;
    constexpr uintptr_t RIGID_COPY_CALL = RIGID_EXECUTE + 0x2f;
    constexpr uintptr_t RIGID_COPY_CALL_2 = RIGID_EXECUTE + 0x6a;
    Expect(SOLDIER_EXECUTE == SITES[LABEL_LIST_WARM_ENTRY].address + 5 && RIGID_EXECUTE == SITES[LABEL_RIGID_WRITE_ENTRY].address + 5
               && SOLDIER_WRITE_CODE[0x3e] == 0xe8 && RIGID_WRITE_CODE[0x2f] == 0xe8 && RIGID_WRITE_CODE[0x6a] == 0xe8
               && UNIT_COPY_CODE_RANGES[0].address == SOLDIER_EXECUTE && UNIT_COPY_CODE_RANGES[0].length == SOLDIER_WRITE_CODE.size()
               && UNIT_COPY_CODE_RANGES[1].address == RIGID_EXECUTE && UNIT_COPY_CODE_RANGES[1].length == RIGID_WRITE_CODE.size(),
           "unit copy: the fake executes are the two ranges the row checks, with the three copy calls where the cases "
           "change them");
    const auto write_executes = [&] {
      std::memcpy(at(SOLDIER_EXECUTE), SOLDIER_WRITE_CODE.data(), SOLDIER_WRITE_CODE.size());
      std::memcpy(at(RIGID_EXECUTE), RIGID_WRITE_CODE.data(), RIGID_WRITE_CODE.size());
    };
    // mov rax, record; mov [rax], rdi; inc dword [rax+8]; pop r14 / r15 / rbp (the site's three pushes); xor eax, eax;
    // ret.
    const auto write_fake_execute = [&](uintptr_t execute, uintptr_t record) {
      uint8_t* code = at(execute);
      const auto emit = [&](std::initializer_list<uint8_t> bytes) { code = std::copy(bytes.begin(), bytes.end(), code); };
      emit({0x48, 0xb8});
      std::memcpy(code, &record, sizeof(record));
      code += sizeof(record);
      emit({0x48, 0x89, 0x38, 0xff, 0x40, 0x08, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0x31, 0xc0, RET});
    };
    // The fake task of each site: the range [0, 2), two sources whose bytes differ everywhere, the soldier task's
    // records 120 bytes at +0x88 of its instances, the rigid task's 112 bytes; a ring of two records.
    std::array<std::array<uint8_t, 0x108>, 2> instances = {};
    for (size_t instance = 0; instance < instances.size(); ++instance) {
      for (size_t place = 0; place < instances[instance].size(); ++place) {
        instances[instance][place] = static_cast<uint8_t>((instance * 97) + (place * 13) + 1);
      }
    }
    const std::array<const uint8_t*, 2> sources = {instances[0].data(), instances[1].data()};
    alignas(8) std::array<uint8_t, 0x48> task = {};
    alignas(8) std::array<uint8_t, 0x18> body = {};
    alignas(8) std::array<uint8_t, 0x10> list = {};
    alignas(8) std::array<uint8_t, 0xd8> target = {};
    std::array<uint8_t, 2 * 120> ring = {};
    const auto store = [](uint8_t* base, size_t offset, auto value) { std::memcpy(base + offset, &value, sizeof(value)); };
    store(task.data(), 0x30, uint32_t{0});
    store(task.data(), 0x34, uint32_t{2});
    store(task.data(), 0x40, body.data());
    store(body.data(), 0x0, target.data());
    store(body.data(), 0x8, list.data());
    store(list.data(), 0x8, sources.data());
    store(target.data(), 0x78, ring.data());
    store(target.data(), 0xd0, sources.data());
    enum Seen { SEEN_LIVE, SEEN_PASSED_ON, SEEN_OTHER };
    const auto call_site = [&](bool soldier) {
      const uint32_t record_bytes = (soldier ? 120 : 112);
      store(target.data(), 0x74, record_bytes);
      ring.fill(0xee);
      auto* record = reinterpret_cast<PairsRecord*>(soldier ? SOLDIER_WRITE_RECORD : RIGID_WRITE_RECORD);
      *record = {};
      const SiteLabel label = (soldier ? LABEL_LIST_WARM_ENTRY : LABEL_RIGID_WRITE_ENTRY);
      const void* const result = reinterpret_cast<TaskExecuteFn>(uintptr_t{SITES[label].address})(task.data());
      const size_t source_offset = (soldier ? 0x88 : 0);
      const bool copied = std::memcmp(ring.data(), sources[0] + source_offset, record_bytes) == 0
                          && std::memcmp(ring.data() + record_bytes, sources[1] + source_offset, record_bytes) == 0
                          && std::ranges::all_of(std::span(ring).subspan(2 * size_t{record_bytes}),
                                                 [](uint8_t byte) { return byte == 0xee; });
      const bool untouched = std::ranges::all_of(ring, [](uint8_t byte) { return byte == 0xee; });
      if (result != nullptr) return SEEN_OTHER;
      if (copied && record->calls == 0) return SEEN_LIVE;
      if (untouched && record->calls == 1 && record->manager == task.data()) return SEEN_PASSED_ON;
      return SEEN_OTHER;
    };
    const auto lines_with = [](const char* text) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines,
                                   [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    constexpr const char* ON_BOTH = "renodx_attila64: unit copy: on (soldiers and objects)";
    constexpr const char* ON_RIGID = "renodx_attila64: unit copy: on (objects only: list warm row out)";
    constexpr const char* DIFFERS = "renodx_attila64: unit copy: game code differs (";
    constexpr const char* VALUE_0 =
        "renodx_attila64: unit copy: UnitCopy 0 in [Attila64Plugin.Values], the game's copies run";
    constexpr const char* SITE_CHANGED = "renodx_attila64: unit copy: off (site changed after we patched it)";
    // What a case sets before its init (`value`: the UnitCopy value key's text, nullptr none; `off_key`: an install
    // key at 0; `init_byte`: a byte of the game's code changed before init) and between init and the game's start
    // (`start_byte`; restored behind the start, so that a changed site can be called again).
    struct CopyCase {
      const wchar_t* folder = nullptr;
      const wchar_t* value = nullptr;
      const wchar_t* off_key = nullptr;
      const wchar_t* check = nullptr;
      uintptr_t init_byte = 0;
      uintptr_t start_byte = 0;
    };
    // What the case's start left: the row's lines so far, and what each site does when called; the case's copy, which
    // the caller still calls.
    struct CopySeen {
      CaseCopy copy;
      bool init_ok = false;
      int64_t lines_at_init = 0;
      int64_t differs_at_init = 0;
      Seen soldier = SEEN_OTHER;
      Seen rigid = SEEN_OTHER;
    };
    const auto fake_executes = [&] {
      write_fake_execute(SOLDIER_EXECUTE, SOLDIER_WRITE_RECORD);
      write_fake_execute(RIGID_EXECUTE, RIGID_WRITE_RECORD);
    };
    const auto copy_case = [&](const CopyCase& copy) {
      set_ini_key_off(copy.off_key);
      if (copy.value != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_UNIT_COPY, copy.value, ini_path.c_str());
      }
      if (copy.check != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_UNIT_COPY_CHECK, copy.check, ini_path.c_str());
      }
      write_game();
      write_executes();
      if (copy.init_byte != 0) {
        *at(copy.init_byte) ^= 1;
      }
      CopySeen seen = {.copy = init_copy(copy.folder, MODULE_NAME, api)};
      const Plugin& plugin = seen.copy.plugin;
      seen.init_ok = seen.copy.result == 0 && status_of(plugin) == STATUS_READY;
      seen.lines_at_init = lines_with("unit copy: ");
      seen.differs_at_init = lines_with(DIFFERS);
      if (copy.start_byte != 0) {
        *at(copy.start_byte) ^= 1;
      }
      plugin.game_started(&api);
      if (copy.start_byte != 0) {
        *at(copy.start_byte) ^= 1;
      }
      fake_executes();
      seen.soldier = call_site(true);
      seen.rigid = call_site(false);
      return seen;
    };
    const uint32_t copy_row = RowBit(ROW_UNIT_COPY);

    // P1 on: the value key 1 on the game's code. One on line, at the start; both sites copy. A second start changes
    // nothing and says nothing.
    {
      const CopySeen seen = copy_case({.folder = L"unit_copy_on", .value = L"1"});
      const bool no_line_at_init = seen.lines_at_init == 0;
      write_executes();
      seen.copy.plugin.game_started(&api);
      fake_executes();
      Expect(seen.init_ok && (seen.copy.plugin.block->rows_applied & copy_row) != 0 && no_line_at_init && Logged(", unit copy on")
                 && Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: applied") && lines_with(ON_BOTH) == 1
                 && lines_with("unit copy: ") == 2 && seen.soldier == SEEN_LIVE && seen.rigid == SEEN_LIVE
                 && call_site(true) == SEEN_LIVE && call_site(false) == SEEN_LIVE
                 && Logged("renodx_attila64: unit copy: ring memory protect ")
                 && Logged("renodx_attila64: RIGID_WRITE_ENTRY: first call (thread ")
                 && Logged("renodx_attila64: LIST_WARM_ENTRY: first call (thread "),
             "unit copy P1: UnitCopy=1 on the game's code goes live at the game's start, with one line; both sites "
             "copy, the ring's line comes once, and a second start changes nothing");
    }
    // P2 a copy call changed before init (the soldier task's, then the rigid task's first): the differs line at init,
    // none at the start (init's result is taken), no on line; both sites pass on.
    for (const CopyCase& copy : {CopyCase{.folder = L"unit_copy_init_differs", .value = L"1", .init_byte = SOLDIER_COPY_CALL + 1},
                                 CopyCase{.folder = L"unit_copy_init_differs_2", .value = L"1", .init_byte = RIGID_COPY_CALL + 1}}) {
      const CopySeen seen = copy_case(copy);
      Expect(seen.init_ok && seen.differs_at_init == 1 && lines_with(DIFFERS) == 1 && lines_with("unit copy: ") == 1
                 && Logged(", unit copy on") && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON,
             "unit copy P2: a copy call that is not the game's at init keeps the game's copies, with one line; the "
             "start does not check again");
    }
    // P3 a copy call changed between init and the start (each of the three): the differs line at the start, no on
    // line; both sites pass on.
    for (const CopyCase& copy : {CopyCase{.folder = L"unit_copy_start_differs", .value = L"1", .start_byte = RIGID_COPY_CALL + 1},
                                 CopyCase{.folder = L"unit_copy_start_differs_2", .value = L"1", .start_byte = RIGID_COPY_CALL_2 + 1},
                                 CopyCase{.folder = L"unit_copy_start_differs_3", .value = L"1", .start_byte = SOLDIER_COPY_CALL + 1}}) {
      const CopySeen seen = copy_case(copy);
      Expect(seen.init_ok && seen.lines_at_init == 0 && lines_with(DIFFERS) == 1 && lines_with("unit copy: ") == 1
                 && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON,
             "unit copy P3: a copy call changed after init is found at the game's start, with the row's line, and the "
             "game's copies run");
    }
    // P4 the value key 0, and no value key (the default is 0): the row is in, its line says so, both sites pass on.
    for (const CopyCase& copy : {CopyCase{.folder = L"unit_copy_value_0", .value = L"0"}, CopyCase{.folder = L"unit_copy_no_value"}}) {
      const CopySeen seen = copy_case(copy);
      Expect(seen.init_ok && (seen.copy.plugin.block->rows_applied & copy_row) != 0 && lines_with(VALUE_0) == 1
                 && lines_with("unit copy: ") == 1 && Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: applied")
                 && Logged(", unit copy on") && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON
                 && UNIT_COPY_DEFAULT == 0,
             "unit copy P4: UnitCopy=0, or no value key, keeps the row in and the game's copies running, with its line");
    }
    // P5 the list warm row out (its install key 0): the rigid task alone is copied, and the on line says so.
    {
      const CopySeen seen = copy_case({.folder = L"unit_copy_list_warm_out", .value = L"1", .off_key = ROW_INI_KEYS[ROW_LIST_WARM]});
      Expect(seen.init_ok && Logged("renodx_attila64: site LIST_WARM_ENTRY 0x354ca10: skipped (OFF)") && lines_with(ON_RIGID) == 1
                 && lines_with("unit copy: ") == 2 && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_LIVE,
             "unit copy P5: without the list warm row the rigid site alone copies, and the on line says objects only");
    }
    // P6 a hook site of the two changed between init and the start (the last byte of our jump): the row's off line,
    // no on line; both sites pass on (the changed byte is put back behind the start, so the site can be called).
    for (const SiteLabel label : {LABEL_RIGID_WRITE_ENTRY, LABEL_LIST_WARM_ENTRY}) {
      const CopySeen seen = copy_case({.folder = ((label == LABEL_RIGID_WRITE_ENTRY) ? L"unit_copy_site_changed" : L"unit_copy_site_changed_2"),
                                       .value = L"1",
                                       .start_byte = uintptr_t{SITES[label].address} + 4});
      char changed_line[96];
      std::snprintf(changed_line, sizeof(changed_line), "renodx_attila64: site %s changed after we patched it", LABEL_WORDS[label]);
      Expect(seen.init_ok && Logged(changed_line) && lines_with(SITE_CHANGED) == 1 && lines_with("unit copy: ") == 1
                 && (seen.copy.plugin.block->rows_changed.load() & (copy_row | RowBit(ROW_LIST_WARM))) == RowBit(static_cast<Row>(SITES[label].row))
                 && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON,
             "unit copy P6: a hook site of the two changed after we patched it keeps the game's copies in both, with "
             "the row's line");
    }
    // P7 the row's own install key 0 with the value key 1: its site is skipped, the row says nothing, and the soldier
    // site (the list warm row's hook, in) passes on.
    {
      const CopySeen seen = copy_case({.folder = L"unit_copy_row_out", .value = L"1", .off_key = ROW_INI_KEYS[ROW_UNIT_COPY]});
      Expect(seen.init_ok && (seen.copy.plugin.block->rows_applied & copy_row) == 0
                 && Logged("renodx_attila64: site RIGID_WRITE_ENTRY 0x354cfe0: skipped (OFF)") && Logged(", unit copy off")
                 && Logged("renodx_attila64: site LIST_WARM_ENTRY 0x354ca10: applied") && lines_with("unit copy: ") == 0
                 && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON,
             "unit copy P7: with the row's install key 0 nothing copies, whatever the value key says");
    }
    // P8 the test key and a second start: UnitCopyCheck=1 checks the first task against the game's execute, here the
    // fake one, which writes nothing: a difference, with its line, and the copy is off. A second start on the game's
    // code does not turn it on again (live is set at the first start only).
    {
      const CopySeen seen = copy_case({.folder = L"unit_copy_check_differs", .value = L"1", .check = L"1"});
      const bool key_line = Logged("renodx_attila64: unit copy: test key UnitCopyCheck=1");
      const bool check_line =
          Logged("renodx_attila64: unit copy: check: differs (size 120, record 0 of a soldier task), the game's copies run");
      const auto* soldier_record = reinterpret_cast<const PairsRecord*>(SOLDIER_WRITE_RECORD);
      write_executes();
      seen.copy.plugin.game_started(&api);
      fake_executes();
      Expect(seen.init_ok && key_line && check_line && seen.soldier == SEEN_PASSED_ON && seen.rigid == SEEN_PASSED_ON
                 && soldier_record->calls == 1 && lines_with(ON_BOTH) == 1 && call_site(true) == SEEN_PASSED_ON
                 && call_site(false) == SEEN_PASSED_ON && lines_with("unit copy: check: ") == 1,
             "unit copy P8: a checked task that differs from the game's execute ends the copy with its line, and a "
             "second start does not turn it on again");
    }
    set_ini_key_off(nullptr);
  }

  // The soldier runs row (soldier_runs.hpp) and another party's hook at one of its two sites. This fake game holds
  // none of the code the row checks, so it never goes live here (elf_sites_test has that part). Behind each site's five
  // bytes, from after init on (the site check reads there), stands a fake of the game's function that keeps its
  // arguments; the colour loop is called at its site.
  {
    struct LoopCall {
      std::array<uintptr_t, 6> arguments = {};
      uint32_t calls = 0;
    };
    static LoopCall loop_call;
    struct FakeLoop {
      static ATTILA64_GAME_CALL void Run(uintptr_t first, uintptr_t second, uintptr_t third, uintptr_t fourth, uintptr_t fifth,
                                         uintptr_t sixth) {
        loop_call = {.arguments = {first, second, third, fourth, fifth, sixth}, .calls = loop_call.calls + 1};
      }
    };
    const std::array<const Site*, 2> sites = {&SITES[LABEL_SOLDIER_COLOUR_LOOP], &SITES[LABEL_SOLDIER_DEPTH_LOOP]};
    // pop r14 / r15 / rbp (each site's three pushes); mov rax, FakeLoop::Run; jmp rax.
    const auto write_loops = [&] {
      for (const Site* site : sites) {
        constexpr std::array<uint8_t, 5> POPS = {0x41, 0x5e, 0x41, 0x5f, 0x5d};
        std::memcpy(at(site->address + site->length), POPS.data(), POPS.size());
        WriteJump(site->address + site->length + POPS.size(), reinterpret_cast<void*>(&FakeLoop::Run));
      }
    };
    // The colour loop called at its site as its driver does: the game's function got the call once, as it was made.
    const auto passes_on = [&] {
      loop_call = {};
      reinterpret_cast<SoldierColourFn>(uintptr_t{sites[0]->address})(
          reinterpret_cast<void*>(uintptr_t{0x11}), reinterpret_cast<void*>(uintptr_t{0x12}),
          reinterpret_cast<void*>(uintptr_t{0x13}), reinterpret_cast<void*>(uintptr_t{0x14}), 0x15, 0x16);
      return loop_call.calls == 1 && loop_call.arguments[0] == 0x11 && loop_call.arguments[1] == 0x12
             && loop_call.arguments[2] == 0x13 && loop_call.arguments[3] == 0x14
             && static_cast<uint32_t>(loop_call.arguments[4]) == 0x15 && static_cast<uint32_t>(loop_call.arguments[5]) == 0x16;
    };
    const auto lines_with = [](std::string_view text) {
      const std::shared_lock lock(log_mutex);
      return std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    constexpr uint32_t RUNS = RowBit(ROW_SOLDIER_RUNS);
    // S1 the other hook first: at our init the site holds its jump. The row is out whole, and no site is written.
    for (const Site* taken : sites) {
      write_game();
      *at(taken->address) = 0xe9;
      const std::array<uint8_t, 5> theirs = {*at(taken->address), *at(taken->address + 1), *at(taken->address + 2),
                                             *at(taken->address + 3), *at(taken->address + 4)};
      const auto [plugin, result] =
          init_copy((L"soldier_runs_taken_" + std::to_wstring(taken->label)).c_str(), MODULE_NAME, api);
      plugin.game_started(&api);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RUNS) && plugin.block->rows_refused == (OFF_ROWS | RUNS)
                 && std::memcmp(at(taken->address), theirs.data(), theirs.size()) == 0
                 && std::ranges::all_of(sites, [&](const Site* site) { return site == taken || site_untouched(*site); })
                 && lines_with(std::string("site ") + LABEL_WORDS[taken->label]) == 1 && lines_with("skipped (DIFFERS)") == 1
                 && Logged(", soldier runs off") && lines_with("renodx_attila64: soldier runs: ") == 0,
             "soldier runs S1: another party's hook at one of the two sites before our init: the row out, neither of the "
             "two written, no line of the row's own");
    }
    // S2 the other hook later: written over ours between init and the game's start. The start finds it, the row stays
    // off with its line, and our hook under it passes the call on (the jump is put back so the site can be called).
    for (const Site* taken : sites) {
      write_game();
      const auto [plugin, result] =
          init_copy((L"soldier_runs_late_" + std::to_wstring(taken->label)).c_str(), MODULE_NAME, api);
      write_loops();
      const bool all_written = std::ranges::all_of(sites, [&](const Site* site) { return *at(site->address) == 0xe9; });
      *at(taken->address + 1) ^= 0x40;
      plugin.game_started(&api);
      *at(taken->address + 1) ^= 0x40;
      char changed_line[96];
      std::snprintf(changed_line, sizeof(changed_line), "renodx_attila64: site %s changed after we patched it",
                    LABEL_WORDS[taken->label]);
      Expect(result == 0 && all_written && (plugin.block->rows_applied & RUNS) != 0 && plugin.block->rows_changed.load() == RUNS
                 && lines_with(changed_line) == 1
                 && lines_with("renodx_attila64: soldier runs: off (site changed after we patched it)") == 1
                 && lines_with("renodx_attila64: soldier runs: ") == 1 && passes_on(),
             "soldier runs S2: another party's jump over one of our two hooks after init is found at the game's start: "
             "the row stays off with its line, and the game's loop gets the call as it was made");
    }
    // S3 the game's start on code that is not the one read: the row's line, and the call passed on. S4 its value key 0:
    // that line alone, and no hook at either site. S5 without the list warm row, whose hook makes the marks.
    struct RunsCase {
      const wchar_t* folder;
      const wchar_t* value;
      const wchar_t* off_key;
      const char* line;
    };
    for (const RunsCase& runs :
         {RunsCase{L"soldier_runs_code", nullptr, nullptr, "renodx_attila64: soldier runs: game code differs (0x354ba35+0x13b)"},
          RunsCase{L"soldier_runs_value_0", L"0", nullptr,
                   "renodx_attila64: soldier runs: SoldierRuns 0 in [Attila64Plugin.Values], no hook, the game's loops run"},
          RunsCase{L"soldier_runs_alone", nullptr, ROW_INI_KEYS[ROW_LIST_WARM],
                   "renodx_attila64: soldier runs: off (list warm row out)"}}) {
      set_ini_key_off(runs.off_key);
      if (runs.value != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_RUNS, runs.value, ini_path.c_str());
      }
      write_game();
      const auto [plugin, result] = init_copy(runs.folder, MODULE_NAME, api);
      const bool hooked = std::ranges::none_of(sites, [&](const Site* site) { return site_untouched(*site); });
      const bool plain = std::ranges::all_of(sites, [&](const Site* site) { return site_untouched(*site); });
      write_loops();
      plugin.game_started(&api);
      plugin.game_started(&api);
      Expect(result == 0 && ((runs.value != nullptr) ? (plain && lines_with(" applied (game's bytes kept)") >= 2) : hooked)
                 && (plugin.block->rows_applied & RUNS) != 0 && plugin.block->rows_changed.load() == 0
                 && lines_with(runs.line) == 1 && lines_with("renodx_attila64: soldier runs: ") == 1 && passes_on(),
             runs.line);
    }
    set_ini_key_off(nullptr);
    // S6 the test key SoldierRunsCheck: read at init, with a line of its own; 0 is a count too, without the key or with a
    // number below 0 there is no line.
    struct CheckCase {
      const wchar_t* folder;
      const wchar_t* value;
      const char* line;
    };
    for (const CheckCase& check : {CheckCase{L"soldier_runs_check_5", L"5", "renodx_attila64: soldier runs: test key SoldierRunsCheck=5"},
                                   CheckCase{L"soldier_runs_check_0", L"0", "renodx_attila64: soldier runs: test key SoldierRunsCheck=0"},
                                   CheckCase{L"soldier_runs_check_none", nullptr, nullptr},
                                   CheckCase{L"soldier_runs_check_below", L"-3", nullptr}}) {
      set_ini_key_off(nullptr);
      if (check.value != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, L"SoldierRunsCheck", check.value, ini_path.c_str());
      }
      write_game();
      const auto [plugin, result] = init_copy(check.folder, MODULE_NAME, api);
      Expect(result == 0 && lines_with("soldier runs: ") == ((check.line != nullptr) ? 1 : 0)
                 && (check.line == nullptr || lines_with(check.line) == 1),
             "soldier runs S6: SoldierRunsCheck is read at init and said once; no key or a number below 0 says nothing");
    }
    set_ini_key_off(nullptr);
  }

  // The soldier parts row's second check site has its window 18 bytes after another party's place at 0x33f2c96 (the
  // foreign table's 9 bytes and their return). A longer write there: 18 changed bytes still end in front of the
  // window; a 19th is the window's first byte, and the row stays out (the neighbour word: the site's own bytes are the
  // game's), its other site with it.
  {
    const Site& parts_call = SITES[LABEL_PARTS_CALL];
    constexpr uintptr_t OTHER_PARTY = 0x33f2c96;
    write_game();
    *at(OTHER_PARTY + 17) ^= 1;
    Expect(parts_call.address - SITE_MARGIN == OTHER_PARTY + 18 && CheckSite(parts_call, FOREIGN).refusal == REFUSAL_NONE,
           "soldier parts: 18 changed bytes at the other party's place end in front of the window");
    *at(OTHER_PARTY + 18) ^= 1;
    Expect(CheckSite(parts_call, FOREIGN).refusal == REFUSAL_NEIGHBOUR, "soldier parts: a 19th byte refuses the site");
    const auto [plugin, result] = init_copy(L"parts_neighbour", MODULE_NAME, api);
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SOLDIER_PARTS))
               && plugin.block->rows_refused == (RowBit(ROW_SOLDIER_PARTS) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("PARTS_CALL 0x33f2cb8: skipped (NEIGHBOUR)") && Logged("PARTS_PROLOGUE 0x33f2690: skipped (ROW)")
               && Logged("soldier parts off"),
           "dll: another party's longer extent in front of the second check site keeps the soldier parts row out");
    write_game();
    *at(parts_call.address) ^= 1;
    Expect(CheckSite(parts_call, FOREIGN).refusal == REFUSAL_DIFFERS, "soldier parts: a changed byte of the site itself");
    const auto [differs_plugin, differs_result] = init_copy(L"parts_differs", MODULE_NAME, api);
    Expect(differs_result == 0 && differs_plugin.block->rows_refused == (RowBit(ROW_SOLDIER_PARTS) | OFF_ROWS)
               && Logged("PARTS_CALL 0x33f2cb8: skipped (DIFFERS)"),
           "dll: a changed check site keeps the soldier parts row out");
  }

  // The loader refuses the model detail row's hook (no memory for it): that row is out, and the soldier parts row,
  // whose two check sites are the game's, is refused with it; a refused row's check sites are not re-checked.
  write_game();
  failing_hook_calls = uint64_t{1} << static_cast<uint32_t>(std::ranges::count_if(
      SITES.begin(), SITES.begin() + LABEL_MODEL_LOD_ENTRY, [](const Site& site) { return site.kind == SITE_HOOK; }));
  {
    constexpr uint32_t REFUSED = RowBit(ROW_MODEL_DETAIL) | RowBit(ROW_SOLDIER_PARTS);
    const auto [plugin, result] = init_copy(L"parts_no_model_hook", MODULE_NAME, api);
    Expect(result == 0 && failing_hook_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~REFUSED)
               && plugin.block->rows_refused == (REFUSED | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("site MODEL_LOD_ENTRY 0x33ee910: skipped (NO_MEMORY)") && soldier_parts_lines() == 1
               && Logged("PARTS_PROLOGUE 0x33f2690: skipped (ROW)") && Logged("PARTS_CALL 0x33f2cb8: skipped (ROW)")
               && !Logged("PARTS_PROLOGUE 0x33f2690: applied") && !Logged("PARTS_CALL 0x33f2cb8: applied")
               && Logged("model detail off") && Logged("soldier parts off")
               && site_untouched(SITES[LABEL_MODEL_LOD_ENTRY]),
           "dll: the model detail row's hook refused by the loader keeps the soldier parts row out, with its own line");
    plugin.game_started(&api);
    char sites_in[64];
    std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 3);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(sites_in),
           "soldier parts: the refused row's two check sites are not re-checked");
  }

  write_game();
  *at(SITES[ROW_BONE_FLUSH].address) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"differs", MODULE_NAME, api);
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_BONE_FLUSH))
               && plugin.block->rows_refused == (RowBit(ROW_BONE_FLUSH) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("PACK_ENTRY 0x3416d50: skipped (DIFFERS)"),
           "dll: a site whose bytes differ is left out (still tried)");
  }

  write_game();
  *at(SITES[ROW_CPU_PLACEMENT].address + SITES[ROW_CPU_PLACEMENT].length) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"step_neighbour", MODULE_NAME, api);
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_CPU_PLACEMENT))
               && plugin.block->rows_refused == (RowBit(ROW_CPU_PLACEMENT) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && plugin.block->core_status.load() == 0 && plugin.block->render_core_status.load() == 0
               && site_untouched(SITES[ROW_CPU_PLACEMENT])
               && Logged("STEP_ENTRY 0xbb4e00: skipped (NEIGHBOUR)"),
           "dll: a patch next to the step site leaves the battle core out (tried, status not built)");
  }

  // Another party's patch inside the same function, past the site's window (a probe's place in the battle step's task):
  // no byte the site's check reads, so the step hook goes in beside it and the other patch stays.
  {
    const Site& step_site = SITES[LABEL_STEP_ENTRY];
    constexpr uintptr_t OTHER_PATCH = 0xbb4e2a;
    static_assert(OTHER_PATCH >= SITES[LABEL_STEP_ENTRY].address + SITES[LABEL_STEP_ENTRY].length + SITE_MARGIN);
    write_game();
    *at(OTHER_PATCH) ^= 1;
    const uint8_t patched = *at(OTHER_PATCH);
    const auto [plugin, result] = init_copy(L"step_beside_other_patch", MODULE_NAME, api);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_refused == OFF_ROWS
               && !site_untouched(step_site) && *at(OTHER_PATCH) == patched
               && Logged("STEP_ENTRY 0xbb4e00: applied"),
           "dll: another party's patch in the step's function past the site's window: the step hook goes in");
    // The last byte of the window: the first place where the other patch refuses the site.
    write_game();
    *at(step_site.address + step_site.length + SITE_MARGIN - 1) ^= 1;
    Expect(CheckSite(step_site, FOREIGN).refusal == REFUSAL_NEIGHBOUR, "the window's last byte refuses the step site");
    write_game();
    *at(step_site.address + step_site.length + SITE_MARGIN) ^= 1;
    Expect(CheckSite(step_site, FOREIGN).refusal == REFUSAL_NONE, "the byte behind the window does not");
  }

  write_game();
  hook_mode = HOOK_NO_MEMORY;
  {
    const auto [plugin, result] = init_copy(L"no_memory", MODULE_NAME, api);
    // The sound guard row stands aside on the fake game (no sound mix there): in, its sites only checked. The step pieces
    // row's site too: the code it stands on is not there. The sky cube row's: another route than DirectX 11.
    constexpr uint32_t NO_CODE_ROWS =
        RowBit(ROW_SHADOW_MAP) | RowBit(ROW_ANIM_PAGES) | RowBit(ROW_SOUND_GUARD) | RowBit(ROW_STEP_PIECES_FIRST)
        | RowBit(ROW_SKY_CUBE);
    Expect(result == 0 && status_of(plugin) == STATUS_READY && plugin.block->rows_applied == NO_CODE_ROWS
               && plugin.block->rows_refused == ((ALL_ROWS & ~NO_CODE_ROWS) | OFF_ROWS) && plugin.block->core_status.load() == 0
               && Logged("PACK_ENTRY 0x3416d50: skipped (NO_MEMORY)") && Logged("SPRITE_DISTANCE 0xa5049c: skipped (NO_MEMORY)")
               && site_untouched(SITES[LABEL_SPRITE_DISTANCE]) && soldier_parts_lines() == 1
               && Logged("PARTS_CALL 0x33f2cb8: skipped (ROW)"),
           "dll: no memory near the game leaves every hook and stub row out (the patch row and the data row need none; "
           "the check row needs none either, but is out with the model detail row's hook)");
    // An engine row whose site is not in reads no game code: its lane says so without the row's code line.
    Expect(plugin.block->engine_status.load()
                   == ((uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_STEP_SHIFT) | (uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_SPLIT_SHIFT)
                       | (uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_HAND_OVER_SHIFT))
               && !Logged("battle step: ") && !Logged("contact split: ") && !Logged("hand-over: "),
           "dll: an engine row without its site is off, with no code line");
  }
  hook_mode = HOOK_NORMAL;

  // Every hook call fails with the site's first byte changed under it (the fake loader's stand-in for another
  // party's write in between): a row's first hook site says WRITE_FAILED and holds that byte, its later one is skipped
  // for the row; the rows without a hook go in, but for the soldier parts row, out with the model detail row's hook.
  write_game();
  hook_mode = HOOK_WRITE_FAILS;
  {
    const auto [plugin, result] = init_copy(L"hook_write_fails", MODULE_NAME, api);
    hook_mode = HOOK_NORMAL;
    constexpr uint32_t NO_HOOK_ROWS = RowBit(ROW_SHADOW_MAP) | RowBit(ROW_SPRITES) | RowBit(ROW_ANIM_PAGES)
                                      | RowBit(ROW_SOUND_GUARD) | RowBit(ROW_STEP_PIECES_FIRST) | RowBit(ROW_SKY_CUBE);
    Expect(result == 0 && status_of(plugin) == STATUS_READY && plugin.block->rows_applied == NO_HOOK_ROWS
               && plugin.block->rows_refused == ((ALL_ROWS & ~NO_HOOK_ROWS) | OFF_ROWS)
               && Logged("site PACK_ENTRY 0x3416d50: skipped (WRITE_FAILED)") && !Logged("skipped (NO_MEMORY)")
               && Logged("PARTS_CALL 0x33f2cb8: skipped (ROW)"),
           "dll: a hook whose bytes changed under the loader's write leaves every hook row out (WRITE_FAILED)");
    uint32_t rows_seen = 0;
    bool hook_lines = true;
    for (const Site& site : SITES) {
      const uint32_t row = RowBit(static_cast<Row>(site.row));
      if (site.kind != SITE_HOOK || (ALL_ROWS & row) == 0) continue;
      char line[96];
      std::snprintf(line, sizeof(line), "renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address,
                    (((rows_seen & row) == 0) ? "WRITE_FAILED" : "ROW"));
      const uint8_t first_byte = site.window[SITE_MARGIN] ^ (((rows_seen & row) == 0) ? 0xff : 0);
      hook_lines = hook_lines && Logged(line) && *at(site.address) == first_byte;
      rows_seen |= row;
    }
    Expect(hook_lines && rows_seen == (ALL_ROWS & ~NO_HOOK_ROWS & ~RowBit(ROW_SOLDIER_PARTS)),
           "dll: each row's first hook site has its WRITE_FAILED line, a later one its row's");
  }

  // The loader says it hooked the first site (the bone flush row's) and left the game's bytes there: a failed write,
  // that row is out and the other rows go in.
  write_game();
  lying_hook_calls = 1;
  {
    const auto [plugin, result] = init_copy(L"hook_lies", MODULE_NAME, api);
    Expect(result == 0 && lying_hook_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_BONE_FLUSH))
               && plugin.block->rows_refused == (RowBit(ROW_BONE_FLUSH) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("site PACK_ENTRY 0x3416d50: skipped (WRITE_FAILED)") && !Logged("PACK_ENTRY 0x3416d50: applied")
               && site_untouched(SITES[LABEL_PACK_ENTRY]) && Logged("rows: bone flush off, pass draw on"),
           "dll: a hook the loader only claims is a failed write, its row out and the other rows in");
    plugin.game_started(&api);
    char sites_in[64];
    std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 1);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(sites_in), "dll: the claimed hook's site is not re-checked");
  }

  // The loader refuses the sprite site's jump (the only write of this init: the shadow sizes stay the game's): the
  // site keeps the game's bytes, its row is out and the other rows go in.
  write_game();
  failing_patch_calls = 1;
  {
    const auto [plugin, result] = init_copy(L"sprite_write", MODULE_NAME, api);
    Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SPRITES))
               && plugin.block->rows_refused == (RowBit(ROW_SPRITES) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("site SPRITE_DISTANCE 0xa5049c: skipped (WRITE_FAILED)") && Logged("campaign trees on, sprites off")
               && site_untouched(SITES[LABEL_SPRITE_DISTANCE]),
           "sprite: its jump refused leaves the game's bytes and the row out, the other rows in");
    plugin.game_started(&api);
    char sites_in[64];
    std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 1);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(sites_in), "sprite: a refused site is not re-checked");
  }

  // The grass row's second hook finds no memory: its first one is in and stays in (a hook cannot come out), the row is
  // refused, and the hook that stayed does nothing whatever the scales say. The other rows go in.
  write_game();
  failing_hook_calls = uint64_t{1} << static_cast<uint32_t>(std::ranges::count_if(
      SITES.begin(), SITES.begin() + LABEL_GRASS_DRAW_ENTRY, [](const Site& site) { return site.kind == SITE_HOOK; }));
  {
    const auto [plugin, result] = init_copy(L"grass_second_hook", MODULE_NAME, api);
    Expect(result == 0 && failing_hook_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_GRASS))
               && plugin.block->rows_refused == (RowBit(ROW_GRASS) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && Logged("site GRASS_UPDATE_ENTRY 0x33fb140: applied")
               && Logged("site GRASS_DRAW_ENTRY 0x33f3e00: skipped (NO_MEMORY)")
               && Logged("grass off, grass cells on, campaign trees on"),
           "grass: its second hook refused leaves the row out, the other rows in");
    Expect(*at(SITES[LABEL_GRASS_UPDATE_ENTRY].address) == 0xe9 && site_untouched(SITES[LABEL_GRASS_DRAW_ENTRY]),
           "grass: the first hook stays in, the second site is the game's");
    reset_scrub();
    *grass_update_record = {};
    *grass_cell_record = {};
    for (const uint32_t scale : {SCALE_GRASS_LOD, SCALE_GRASS_RADIUS, SCALE_GRASS_DENSITY}) {
      set_scale(plugin.block, scale, 4.f);
    }
    Expect(grass_update_once() && grass_update_record->calls == 1 && scrub_holds(200, 200.f) && lods_are(GAME_LODS)
               && grass_cell_once(scrub.data(), {1, 1}, 40401.f, 40401.f),
           "grass: the hook of a refused row writes nothing with its scales active, and no cell is cut");
    plugin.game_started(&api);
    char sites_in[64];
    std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 1);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(sites_in), "grass: the hook that stayed in is still re-checked");
  }

  // One byte of the grass draw's code is not the game's (not in the site's window): init says so once, and with the row
  // in and its scales active the hook scales the model and leaves no draw out.
  write_game();
  *at(SITES[LABEL_GRASS_DRAW_ENTRY].address + GRASS_DRAW_NO_LOD_BYTES - 8) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"grass_draw_code", MODULE_NAME, api);
    reset_scrub();
    *grass_update_record = {};
    *grass_draw_record = {};
    set_scale(plugin.block, SCALE_GRASS_LOD, 4.f);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS
               && Logged("grass draw: the game's code is not the code that was read, every draw goes to the game"),
           "grass draw: a patched byte at init leaves its line");
    Expect(grass_update_once() && grass_draw_once(1, 50.f, 0.f, true) && lods_are({10000.f, 40000.f, 1600.f, 4.0e6f, 90000.f})
               && grass_draw_once(1, 30.f, 0.f, true),
           "grass draw: a patched byte at init, the model scaled and every draw reaches the game");
    set_scale(plugin.block, SCALE_GRASS_LOD, 1.f);
    Expect(grass_update_once() && lods_are(GAME_LODS), "grass draw: a patched byte at init, back at 1x");
  }
  // The same byte written after init (the loader's late writes): game start finds it.
  write_game();
  {
    const auto [plugin, result] = init_copy(L"grass_draw_code_late", MODULE_NAME, api);
    reset_scrub();
    *grass_update_record = {};
    *grass_draw_record = {};
    set_scale(plugin.block, SCALE_GRASS_LOD, 4.f);
    Expect(result == 0 && !Logged("grass draw: ") && grass_update_once() && grass_draw_once(1, 50.f, 0.f, false),
           "grass draw: the code as read at init, a draw past the last LOD is left out");
    *at(SITES[LABEL_GRASS_DRAW_ENTRY].address + GRASS_DRAW_NO_LOD_BYTES - 8) ^= 1;
    plugin.game_started(&api);
    char sites_in[64];
    std::snprintf(sites_in, sizeof(sites_in), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT);
    Expect(Logged(GRASS_DRAW_CODE_LINE) && Logged(sites_in) && grass_draw_once(1, 50.f, 0.f, true),
           "grass draw: a byte patched before game start leaves the line, every draw reaches the game");
    set_scale(plugin.block, SCALE_GRASS_LOD, 1.f);
    Expect(grass_update_once() && lods_are(GAME_LODS), "grass draw: a byte patched before game start, back at 1x");
  }

  // Shadow Map Size: the ShadowMapSize key of [Attila64Plugin.Values] on the DirectX 11 route (the loader's test
  // switch here). The three size sites get the game's floats x 2^key; the four cascade sites are never written.
  const auto shadow_sizes = [&](float max_and_high, float medium) {
    const auto holds = [&](SiteLabel label, float size) {
      const std::array<float, 2> pair = {size, size};
      return std::memcmp(at(SITES[label].address), pair.data(), sizeof(pair)) == 0;
    };
    bool cascades_untouched = true;
    for (const SiteLabel label : {LABEL_SHADOW_COUNT_HIGH, LABEL_SHADOW_EXTRA_HIGH, LABEL_SHADOW_COUNT_MAX, LABEL_SHADOW_EXTRA_MAX}) {
      cascades_untouched = cascades_untouched && site_untouched(SITES[label]);
    }
    return holds(LABEL_SHADOW_SIZE_HIGH, max_and_high) && holds(LABEL_SHADOW_SIZE_MAX, max_and_high)
           && holds(LABEL_SHADOW_SIZE_MEDIUM, medium) && cascades_untouched;
  };
  // `install_key`: a key of the install section set to 1 for this init only (nullptr: none).
  const auto shadow_case = [&](const wchar_t* folder, const wchar_t* key_text, bool dx11,
                               const wchar_t* install_key = nullptr) {
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, (dx11 ? "1" : nullptr));
    set_ini_key_off(nullptr);
    if (install_key != nullptr) {
      WritePrivateProfileStringW(INI_SECTION, install_key, L"1", ini_path.c_str());
    }
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_MAP_SIZE, key_text, ini_path.c_str());
    write_game();
    return init_copy(folder, MODULE_NAME, api);
  };
  char every_site_unchanged[64];
  std::snprintf(every_site_unchanged, sizeof(every_site_unchanged), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT);
  Expect(shadow_sizes(2048.f, 1024.f), "shadow: the fake game holds the game's sizes");
  {
    const size_t near_code_before = near_code_used;
    const auto [plugin, result] = shadow_case(L"shadow_1", L"1", true, INI_HAND_OVER_MEASURE);
    // Every site in (the hand-over row measuring, by its test key): the hooks' stubs and the two mid-function sites'
    // own, with 1 KB left of the loader's page for the loader.
    std::printf("  near code: %zu of %zu bytes with every site in\n", near_code_used - near_code_before,
                LOADER_NEAR_CODE_BYTES);
    Expect(near_code_used - near_code_before <= LOADER_NEAR_CODE_BYTES - 0x400,
           "dll: one game run's code near the game fits the loader's page");
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS | RowBit(ROW_HAND_OVER))
               && plugin.block->rows_refused == OFF_ROWS && *at(SITES[LABEL_CHECK_ENTRY].address) == 0xe9
               && *at(SITES[LABEL_TICK_ENTRY].address) == 0xe9 && shadow_sizes(4096.f, 2048.f)
               && Logged("renodx_attila64: shadow map 4096: patched")
               && Logged("renodx_attila64: site SHADOW_SIZE_MAX 0x30e46eb: applied")
               && !Logged("site SHADOW_SIZE_MAX 0x30e46eb: applied (")
               && Logged("renodx_attila64: site SHADOW_EXTRA_MAX 0x30e4717: applied (game's bytes kept)")
               && !Logged("game's size"),
           "shadow: ShadowMapSize=1 doubles the three sizes, the cascade sites are only checked");
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(every_site_unchanged),
           "shadow: game start finds the written sizes unchanged");
    *at(SITES[LABEL_SHADOW_SIZE_MEDIUM].address + 3) ^= 1;
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == RowBit(ROW_SHADOW_MAP) && Logged("SHADOW_SIZE_MEDIUM changed after we patched it"),
           "shadow: a later change of a written size is seen");
  }
  {
    const auto [plugin, result] = shadow_case(L"shadow_2", L"2", true);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(8192.f, 4096.f)
               && Logged("renodx_attila64: shadow map 8192: patched"),
           "shadow: ShadowMapSize=2 makes them four times the game's");
  }
  {
    const auto [plugin, result] = shadow_case(L"shadow_0", L"0", true);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow map: game's size") && !Logged("game's size ("),
           "shadow: ShadowMapSize=0 writes nothing, the row is in");
  }
  {
    const auto [plugin, result] = shadow_case(L"shadow_not_dx11", L"1", false);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow map: game's size (ShadowMapSize=1 not written: not DX11)"),
           "shadow: nothing is written off the DirectX 11 route");
  }
  for (const auto& [folder, key_text] : {std::pair{L"shadow_3", L"3"}, std::pair{L"shadow_minus_1", L"-1"}}) {
    const auto [plugin, result] = shadow_case(folder, key_text, true);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow map: game's size (ShadowMapSize=") && Logged(" out of range)"),
           "shadow: a key outside 0..2 writes nothing");
  }
  // Animation pages: the AnimationPages key of [Attila64Plugin.Values] on the DirectX 11 route. A count in
  // ANIMATION_PAGES_MIN..ANIMATION_PAGES_MAX is stored at the data site, at init only; anything else stores nothing.
  // `value_before`: what the game's value holds before the init (the game's own: 0).
  {
    const Site& pages_site = SITES[LABEL_ANIM_PAGES];
    constexpr uint32_t PAGES_ROW = RowBit(ROW_ANIM_PAGES);
    constexpr const char* SITE_STORED = "renodx_attila64: site ANIM_PAGES 0x526e79c: applied";
    constexpr const char* SITE_KEPT = "renodx_attila64: site ANIM_PAGES 0x526e79c: applied (game's bytes kept)";
    constexpr const char* VALUE_LINES = "renodx_attila64: animation pages";
    const auto pages_stored = [&] {
      uint32_t pages = 0;
      std::memcpy(&pages, at(pages_site.address), sizeof(pages));
      return pages;
    };
    // The store is ours, never the loader's: its patch or hook may refuse a data page in the game.
    const auto loader_left_pages_alone = [&] {
      return !loader_sites.empty() && std::ranges::find(loader_sites, pages_site.address) == loader_sites.end();
    };
    const auto pages_case = [&](const wchar_t* folder, const wchar_t* key_text, bool dx11, uint32_t value_before = 0,
                                bool install_key_off = false) {
      SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, (dx11 ? "1" : nullptr));
      set_ini_key_off(install_key_off ? ROW_INI_KEYS[ROW_ANIM_PAGES] : nullptr);
      if (key_text != nullptr) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_ANIMATION_PAGES, key_text, ini_path.c_str());
      }
      write_game();
      std::memcpy(at(pages_site.address), &value_before, sizeof(value_before));
      return init_copy(folder, MODULE_NAME, api);
    };
    Expect(pages_site.kind == SITE_DATA && pages_site.address == 0x526e79c && ANIMATION_PAGES_MIN == 11
               && ANIMATION_PAGES_MAX == 64 && std::wstring_view(ROW_INI_KEYS[ROW_ANIM_PAGES]) == L"AnimPages"
               && std::wstring_view(INI_ANIMATION_PAGES) == L"AnimationPages" && ROW_ANIM_PAGES == 17,
           "pages: the row's site, keys and bounds");
    {
      const auto [plugin, result] = pages_case(L"pages_16", L"16", true);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && pages_stored() == 16 && Logged(SITE_STORED)
                 && loader_left_pages_alone() && !Logged(SITE_KEPT) && Logged("renodx_attila64: animation pages 16: written")
                 && !Logged("animation pages: game's count") && Logged(", animation pages on"),
             "pages: AnimationPages=16 is stored at init, the row is in");
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && Logged(every_site_unchanged),
             "pages: game start counts the stored value's site as unchanged");
      // Restart-only: a key written after the init changes nothing in this run.
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_ANIMATION_PAGES, L"32", ini_path.c_str());
      log_lines.clear();
      plugin.game_started(&api);
      Expect(pages_stored() == 16 && plugin.block->rows_changed.load() == 0 && Logged(every_site_unchanged),
             "pages: a key rewritten after the init is not read again, the value stays");
      // The game's own handler (a typed console command) storing after our init: seen, never rewritten.
      const uint32_t typed = 20;
      std::memcpy(at(pages_site.address), &typed, sizeof(typed));
      plugin.game_started(&api);
      Expect(pages_stored() == typed && plugin.block->rows_changed.load() == PAGES_ROW
                 && Logged("renodx_attila64: site ANIM_PAGES changed after we patched it"),
             "pages: a value changed after the init is seen and left alone");
    }
    for (const auto& [folder, key_text, pages] :
         {std::tuple{L"pages_11", L"11", 11u}, std::tuple{L"pages_64", L"64", 64u}}) {
      const auto [plugin, result] = pages_case(folder, key_text, true);
      char written[64];
      std::snprintf(written, sizeof(written), "renodx_attila64: animation pages %u: written", pages);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && pages_stored() == pages && Logged(SITE_STORED)
                 && loader_left_pages_alone() && !Logged(SITE_KEPT) && Logged(written),
             "pages: both ends of the range are stored");
    }
    for (const auto& [folder, key_text] : {std::pair<const wchar_t*, const wchar_t*>{L"pages_0", L"0"},
                                           std::pair<const wchar_t*, const wchar_t*>{L"pages_no_key", nullptr}}) {
      const auto [plugin, result] = pages_case(folder, key_text, true);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && pages_stored() == 0 && Logged(SITE_KEPT)
                 && Logged("renodx_attila64: animation pages: game's count")
                 && !Logged("animation pages: game's count (")
                 && Logged(", animation pages on"),
             "pages: 0 or no key stores nothing, the row is in");
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0 && Logged(every_site_unchanged),
             "pages: game start counts the kept value's site as unchanged");
    }
    for (const auto& [folder, key_text, line] :
         {std::tuple{L"pages_10", L"10", "renodx_attila64: animation pages: game's count (AnimationPages=10 out of range)"},
          std::tuple{L"pages_65", L"65", "renodx_attila64: animation pages: game's count (AnimationPages=65 out of range)"},
          std::tuple{L"pages_minus_1", L"-1",
                     "renodx_attila64: animation pages: game's count (AnimationPages=-1 out of range)"}}) {
      const auto [plugin, result] = pages_case(folder, key_text, true);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && pages_stored() == 0 && Logged(SITE_KEPT)
                 && Logged(line) && !Logged(": written"),
             "pages: a count outside 11..64 stores nothing and says so");
    }
    {
      const auto [plugin, result] = pages_case(L"pages_not_dx11", L"16", false);
      Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && pages_stored() == 0 && Logged(SITE_KEPT)
                 && Logged("renodx_attila64: animation pages: game's count (AnimationPages=16 not written: not DX11)")
                 && !Logged(": written"),
             "pages: nothing is stored off the DirectX 11 route");
    }
    {
      // Someone set the value before us: the row is refused and the value is theirs.
      const auto [plugin, result] = pages_case(L"pages_differs", L"16", true, 5);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~PAGES_ROW)
                 && plugin.block->rows_refused == (OFF_ROWS | PAGES_ROW) && (plugin.block->rows_tried & PAGES_ROW) != 0
                 && pages_stored() == 5 && Logged("renodx_attila64: site ANIM_PAGES 0x526e79c: skipped (DIFFERS)")
                 && !Logged(SITE_STORED) && !Logged(VALUE_LINES) && Logged(", animation pages off"),
             "pages: a value that is not 0 before the init refuses the row, nothing is stored");
      plugin.game_started(&api);
      char without_pages[64];
      std::snprintf(without_pages, sizeof(without_pages), "game started: %zu sites unchanged", FAKE_GAME_SITE_COUNT - 1);
      Expect(plugin.block->rows_changed.load() == 0 && Logged(without_pages),
             "pages: a refused value's site is not counted at the game's start");
    }
    {
      const auto [plugin, result] = pages_case(L"pages_off", L"16", true, 0, true);
      Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~PAGES_ROW)
                 && plugin.block->rows_refused == (OFF_ROWS | PAGES_ROW) && (plugin.block->rows_tried & PAGES_ROW) == 0
                 && pages_stored() == 0 && Logged("renodx_attila64: site ANIM_PAGES 0x526e79c: skipped (OFF)")
                 && !Logged(SITE_STORED) && !Logged(VALUE_LINES) && Logged(", animation pages off"),
             "pages: AnimPages=0 leaves the row out, nothing is stored");
    }
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, nullptr);
    set_ini_key_off(nullptr);
  }
  // Two Shadow Cascades Under Rays: the ShadowCascades key of the same section on the DirectX 11 route. 1 writes
  // Medium's numbers (2 cascades, 0) over High's (3, 1) and Max's (4, 2); the sizes follow their own key.
  constexpr std::array<SiteLabel, 4> CASCADE_LABELS = {LABEL_SHADOW_COUNT_HIGH, LABEL_SHADOW_EXTRA_HIGH, LABEL_SHADOW_COUNT_MAX,
                                                       LABEL_SHADOW_EXTRA_MAX};
  const auto cascades_are = [&](const std::array<uint32_t, 4>& numbers) {
    bool match = true;
    for (size_t index = 0; index < CASCADE_LABELS.size(); ++index) {
      match = match && std::memcmp(at(SITES[CASCADE_LABELS[index]].address), &numbers[index], sizeof(uint32_t)) == 0;
    }
    return match;
  };
  constexpr std::array<uint32_t, 4> GAME_CASCADES = {3, 1, 4, 2};
  constexpr std::array<uint32_t, 4> TWO_CASCADES = {2, 0, 2, 0};
  const auto cascade_case = [&](const wchar_t* folder, const wchar_t* cascades_text, const wchar_t* size_text, bool dx11,
                                uintptr_t changed_byte) {
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, (dx11 ? "1" : nullptr));
    set_ini_key_off(nullptr);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_CASCADES, cascades_text, ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_MAP_SIZE, size_text, ini_path.c_str());
    write_game();
    if (changed_byte != 0) {
      *at(changed_byte) ^= 1;
    }
    return init_copy(folder, MODULE_NAME, api);
  };
  Expect(cascades_are(GAME_CASCADES), "cascades: the fake game holds the game's counts");
  {
    const auto [plugin, result] = cascade_case(L"cascades_1", L"1", L"0", true, 0);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && plugin.block->rows_refused == OFF_ROWS
               && cascades_are(TWO_CASCADES) && site_untouched(SITES[LABEL_SHADOW_SIZE_HIGH])
               && site_untouched(SITES[LABEL_SHADOW_SIZE_MAX]) && site_untouched(SITES[LABEL_SHADOW_SIZE_MEDIUM]),
           "cascades: ShadowCascades=1 writes 2, 0, 2, 0 at the four cascade sites, the sizes stay the game's");
    Expect(Logged("renodx_attila64: shadow cascades 2: patched") && Logged("renodx_attila64: shadow map: game's size")
               && Logged("renodx_attila64: site SHADOW_EXTRA_MAX 0x30e4717: applied")
               && !Logged("site SHADOW_EXTRA_MAX 0x30e4717: applied (") && !Logged("site SHADOW_COUNT_HIGH 0x30e46d8: applied (")
               && Logged("renodx_attila64: site SHADOW_SIZE_MAX 0x30e46eb: applied (game's bytes kept)") && !Logged("game's counts"),
           "cascades: the row's line and each written site's");
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(every_site_unchanged),
           "cascades: game start finds the written counts unchanged");
    *at(SITES[LABEL_SHADOW_EXTRA_MAX].address) ^= 1;
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == RowBit(ROW_SHADOW_MAP) && Logged("SHADOW_EXTRA_MAX changed after we patched it"),
           "cascades: a later change of a written count is seen");
    *at(SITES[LABEL_SHADOW_EXTRA_MAX].address) ^= 1;
    plugin.block->rows_changed.store(0);
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == 0 && !Logged("Medium's own writes changed"),
           "cascades: Medium's writes unchanged at the game's start, no line");
    *at(MEDIUM_CASCADES_ADDRESS + MEDIUM_COUNT_OFFSET) ^= 1;
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == RowBit(ROW_SHADOW_MAP)
               && Logged("renodx_attila64: shadow cascades: Medium's own writes changed after we patched the counts"),
           "cascades: Medium's writes changed after the counts were written are seen at the game's start");
  }
  {
    const auto [plugin, result] = cascade_case(L"cascades_1_size_1", L"1", L"1", true, 0);
    const std::array<float, 2> doubled = {4096.f, 4096.f};
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && cascades_are(TWO_CASCADES)
               && std::memcmp(at(SITES[LABEL_SHADOW_SIZE_MAX].address), doubled.data(), sizeof(doubled)) == 0
               && Logged("renodx_attila64: shadow cascades 2: patched") && Logged("renodx_attila64: shadow map 4096: patched")
               && std::ranges::none_of(SITES, [](const Site& site) {
                    char kept_line[96];
                    std::snprintf(kept_line, sizeof(kept_line), "site %s %#x: applied (game's bytes kept)",
                                  LABEL_WORDS[site.label], site.address);
                    return site.row == ROW_SHADOW_MAP && Logged(kept_line);
                  }),
           "cascades: with ShadowMapSize=1 too all seven sites are written");
  }
  {
    const auto [plugin, result] = cascade_case(L"cascades_0", L"0", L"0", true, 0);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f) && cascades_are(GAME_CASCADES)
               && Logged("renodx_attila64: shadow cascades: game's counts") && !Logged("game's counts (")
               && Logged("renodx_attila64: site SHADOW_EXTRA_MAX 0x30e4717: applied (game's bytes kept)"),
           "cascades: ShadowCascades=0 keeps the game's bytes, the row is in");
    *at(MEDIUM_CASCADES_ADDRESS + MEDIUM_COUNT_OFFSET) ^= 1;
    plugin.game_started(&api);
    Expect(plugin.block->rows_changed.load() == 0 && !Logged("Medium's own writes changed"),
           "cascades: with nothing written Medium's writes are not watched at the game's start");
  }
  {
    const auto [plugin, result] = cascade_case(L"cascades_not_dx11", L"1", L"0", false, 0);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow cascades: game's counts (ShadowCascades=1 not written: not DX11)"),
           "cascades: nothing is written off the DirectX 11 route");
  }
  for (const auto& [folder, key_text] : {std::pair{L"cascades_2", L"2"}, std::pair{L"cascades_minus_1", L"-1"}}) {
    const auto [plugin, result] = cascade_case(folder, key_text, L"0", true, 0);
    Expect(result == 0 && plugin.block->rows_applied == ALL_ROWS && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow cascades: game's counts (ShadowCascades=") && Logged(" out of range)"),
           "cascades: a key other than 0 or 1 writes nothing");
  }
  // The fourth cascade site is not the game's: the row is refused, none of its seven sites is written.
  {
    const auto [plugin, result] = cascade_case(L"cascades_differs", L"1", L"1", true, SITES[LABEL_SHADOW_EXTRA_MAX].address);
    *at(SITES[LABEL_SHADOW_EXTRA_MAX].address) ^= 1;
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f)
               && Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (DIFFERS)") && Logged("site SHADOW_COUNT_HIGH 0x30e46d8: skipped (ROW)")
               && !Logged("renodx_attila64: shadow cascades") && !Logged("renodx_attila64: shadow map") && !Logged("withdrawn"),
           "cascades: the fourth cascade site differs, the whole row stays out with the game's bytes");
  }
  // Medium's own cascade writes are not 2 and 0: the row is refused whatever the keys say.
  for (const auto& [folder, key_text, offset] :
       {std::tuple{L"cascades_medium_count", L"1", MEDIUM_COUNT_OFFSET}, std::tuple{L"cascades_medium_extra", L"1", MEDIUM_EXTRA_OFFSET},
        std::tuple{L"cascades_medium_key_0", L"0", MEDIUM_COUNT_OFFSET}}) {
    const auto [plugin, result] = cascade_case(folder, key_text, L"1", true, MEDIUM_CASCADES_ADDRESS + offset);
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f)
               && Logged("renodx_attila64: shadow cascades: Medium's own writes at 0x30e4751 are not the game's, the shadow map row stays out")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: skipped (ROW)") && Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (ROW)")
               && !Logged("patched") && !Logged("game's counts") && !Logged("withdrawn"),
           "cascades: Medium's writes are not the game's, the whole row stays out");
  }
  // The loader refuses the fourth cascade write: the three counts written before it go back, the sizes come out too.
  {
    SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, "1");
    set_ini_key_off(nullptr);
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_CASCADES, L"1", ini_path.c_str());
    write_game();
    failing_patch_calls = 1u << 3;
    const auto [plugin, result] = init_copy(L"cascades_write_fails", MODULE_NAME, api);
    Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f)
               && !Logged("renodx_attila64: shadow cascades") && !Logged("renodx_attila64: shadow map"),
           "cascades: a refused fourth write rolls the row back to the game's bytes");
    Expect(Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (WRITE_FAILED)") && Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (ROW)")
               && Logged("site SHADOW_COUNT_HIGH 0x30e46d8: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_EXTRA_HIGH 0x30e46e3: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_COUNT_MAX 0x30e470c: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: withdrawn") && Logged("site SHADOW_SIZE_MAX 0x30e46eb: withdrawn")
               && !Logged("could not be put back"),
           "cascades: each site that was in has its withdrawn line");
  }
  // The fifth of the seven is not the game's: nothing of the row is written, the other rows go in.
  SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, "1");
  set_ini_key_off(nullptr);
  WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SHADOW_MAP_SIZE, L"1", ini_path.c_str());
  write_game();
  *at(SITES[LABEL_SHADOW_COUNT_MAX].address) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"shadow_differs", MODULE_NAME, api);
    *at(SITES[LABEL_SHADOW_COUNT_MAX].address) ^= 1;
    Expect(result == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && plugin.block->rows_tried == ALL_ROWS
               && shadow_sizes(2048.f, 1024.f) && !Logged("renodx_attila64: shadow map"),
           "shadow: one site that differs leaves the whole row out, nothing written");
    Expect(Logged("site SHADOW_COUNT_MAX 0x30e470c: skipped (DIFFERS)") && Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (NEIGHBOUR)")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: skipped (ROW)") && Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (ROW)")
               && !Logged("withdrawn"),
           "shadow: the site's own refusal, and the row's for its other sites");
    plugin.game_started(&api);
    char hooks_unchanged[64];
    std::snprintf(hooks_unchanged, sizeof(hooks_unchanged), "game started: %u sites unchanged", REST_SITE_COUNT);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(hooks_unchanged), "shadow: a refused row's sites are not re-checked");
  }
  // The loader refuses the third write: the two sizes already written go back.
  write_game();
  failing_patch_calls = 1u << 2;
  {
    const auto [plugin, result] = init_copy(L"shadow_write_fails", MODULE_NAME, api);
    Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f) && !Logged("renodx_attila64: shadow map"),
           "shadow: a refused write rolls the row back to the game's bytes");
    Expect(Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (WRITE_FAILED)")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_SIZE_MAX 0x30e46eb: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_EXTRA_MAX 0x30e4717: withdrawn (a later site of its row failed)")
               && !Logged("could not be put back"),
           "shadow: each site that was in has its withdrawn line");
  }
  // The loader refuses the second write: the sites after it are left out for their row, only the three before it
  // were in and come out.
  write_game();
  failing_patch_calls = 1u << 1;
  {
    const auto [plugin, result] = init_copy(L"shadow_second_write_fails", MODULE_NAME, api);
    Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f) && !Logged("renodx_attila64: shadow map"),
           "shadow: a refused second write leaves the game's bytes everywhere");
    Expect(Logged("site SHADOW_SIZE_MAX 0x30e46eb: skipped (WRITE_FAILED)") && Logged("site SHADOW_COUNT_MAX 0x30e470c: skipped (ROW)")
               && Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (ROW)") && Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (ROW)")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: withdrawn") && Logged("site SHADOW_COUNT_HIGH 0x30e46d8: withdrawn")
               && Logged("site SHADOW_EXTRA_HIGH 0x30e46e3: withdrawn") && !Logged("_MAX 0x30e46eb: withdrawn")
               && !Logged("_MAX 0x30e470c: withdrawn") && !Logged("_MAX 0x30e4717: withdrawn") && !Logged("_MEDIUM 0x30e4737: withdrawn")
               && !Logged("could not be put back"),
           "shadow: after a refused write the row's later sites are skipped for the row, only the earlier ones withdrawn");
  }
  // The loader says it wrote the second size and wrote nothing: the same as a refused write, the game's bytes
  // everywhere and no size reported as patched.
  write_game();
  lying_patch_calls = 1u << 1;
  {
    const auto [plugin, result] = init_copy(L"shadow_second_write_lies", MODULE_NAME, api);
    Expect(result == 0 && lying_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && shadow_sizes(2048.f, 1024.f)
               && !Logged("renodx_attila64: shadow map"),
           "shadow: a second write the loader only claims leaves the row out and the game's bytes everywhere");
    Expect(Logged("site SHADOW_SIZE_MAX 0x30e46eb: skipped (WRITE_FAILED)") && Logged("site SHADOW_COUNT_MAX 0x30e470c: skipped (ROW)")
               && Logged("site SHADOW_EXTRA_MAX 0x30e4717: skipped (ROW)") && Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (ROW)")
               && Logged("site SHADOW_SIZE_HIGH 0x30e46b7: withdrawn") && Logged("site SHADOW_COUNT_HIGH 0x30e46d8: withdrawn")
               && Logged("site SHADOW_EXTRA_HIGH 0x30e46e3: withdrawn") && !Logged("_MAX 0x30e46eb: withdrawn")
               && !Logged("could not be put back"),
           "shadow: after a claimed write the row's later sites are skipped for the row, the earlier ones withdrawn");
  }
  // The loader refuses the third write and then the second put-back (the sprite site's, the two hand-over points' and the
  // sky cube row's five writes come between them; the sites come out last first, so the first put-back is the other written size's): that
  // size keeps our bytes, its line says so, the row stays out and none of its sites is re-checked at the game's start.
  write_game();
  failing_patch_calls = (1u << 2) | (1u << (3 + 1 + hand_over::POINT_COUNT + SKY_PATCHES.size() + 1 + 1));
  {
    const auto [plugin, result] = init_copy(L"shadow_put_back_fails", MODULE_NAME, api);
    Expect(result == 0 && failing_patch_calls == 0 && plugin.block->rows_applied == (ALL_ROWS & ~RowBit(ROW_SHADOW_MAP))
               && plugin.block->rows_refused == (RowBit(ROW_SHADOW_MAP) | OFF_ROWS) && !Logged("renodx_attila64: shadow map"),
           "shadow: a refused put-back leaves the row refused");
    const std::array<float, 2> doubled = {4096.f, 4096.f};
    Expect(std::memcmp(at(SITES[LABEL_SHADOW_SIZE_HIGH].address), doubled.data(), sizeof(doubled)) == 0
               && site_untouched(SITES[LABEL_SHADOW_SIZE_MAX]) && site_untouched(SITES[LABEL_SHADOW_SIZE_MEDIUM]),
           "shadow: only the size whose put-back was refused keeps our bytes");
    Expect(Logged("site SHADOW_SIZE_HIGH 0x30e46b7: its bytes could not be put back")
               && !Logged("site SHADOW_SIZE_HIGH 0x30e46b7: withdrawn")
               && Logged("site SHADOW_SIZE_MAX 0x30e46eb: withdrawn (a later site of its row failed)")
               && Logged("site SHADOW_SIZE_MEDIUM 0x30e4737: skipped (WRITE_FAILED)"),
           "shadow: the put-back's own line names the site");
    plugin.game_started(&api);
    char hooks_unchanged[64];
    std::snprintf(hooks_unchanged, sizeof(hooks_unchanged), "game started: %u sites unchanged", REST_SITE_COUNT);
    Expect(plugin.block->rows_changed.load() == 0 && Logged(hooks_unchanged),
           "shadow: a site that could not be put back counts as out at the game's start");
  }

  // Clean Sky: the CleanSky key of [Attila64Plugin.Values] on the DirectX 11 route. The four rewrites and the format
  // site's jump go in together, and NOTICE_CLEAN_SKY, the add-on's answer and that site's gate, only with all of them.
  {
    struct SkyCase {
      const wchar_t* folder;
      const wchar_t* key_text;  // nullptr: no key
      bool dx11;
      uint32_t failing_write;  // the init's write the loader refuses, counted from 0; NONE_FAILS: none
      bool lying;              // the loader says it wrote it
      bool clean;
      bool row_in;
    };
    constexpr uint32_t NONE_FAILS = UINT32_MAX;
    // The init's writes in front of the four rewrites: the sprite site's, the hand-over points' and the format site's jump.
    constexpr uint32_t FIRST_SKY_PATCH = 1 + hand_over::POINT_COUNT + 1;
    for (const SkyCase& sky : {
             SkyCase{L"sky_no_key", nullptr, true, NONE_FAILS, false, true, true},
             SkyCase{L"sky_1", L"1", true, NONE_FAILS, false, true, true},
             SkyCase{L"sky_0", L"0", true, NONE_FAILS, false, false, true},
             SkyCase{L"sky_2", L"2", true, NONE_FAILS, false, false, true},
             SkyCase{L"sky_not_dx11", nullptr, false, NONE_FAILS, false, false, true},
             SkyCase{L"sky_format_write_fails", nullptr, true, FIRST_SKY_PATCH - 1, false, false, false},
             SkyCase{L"sky_first_write_fails", nullptr, true, FIRST_SKY_PATCH, false, false, false},
             SkyCase{L"sky_last_write_fails", nullptr, true, FIRST_SKY_PATCH + 3, false, false, false},
             SkyCase{L"sky_last_write_lies", nullptr, true, FIRST_SKY_PATCH + 3, true, false, false},
         }) {
      SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, (sky.dx11 ? "1" : nullptr));
      set_ini_key_off(nullptr);
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_CLEAN_SKY, sky.key_text, ini_path.c_str());
      write_game();
      if (sky.failing_write != NONE_FAILS) {
        (sky.lying ? lying_patch_calls : failing_patch_calls) = 1u << sky.failing_write;
      }
      const auto [plugin, result] = init_copy(sky.folder, MODULE_NAME, api);
      const bool sites_hold = std::ranges::all_of(SKY_PATCHES, [&](const CodePatch& patch) {
        const Site& site = SITES[patch.label];
        return (sky.clean ? (std::memcmp(at(site.address), patch.bytes.data(), site.length) == 0) : site_untouched(site));
      });
      const uint32_t row_out = (sky.row_in ? 0 : RowBit(ROW_SKY_CUBE));
      const uint32_t notices = plugin.block->notices.load();
      Expect(result == 0 && failing_patch_calls == 0 && lying_patch_calls == 0
                 && plugin.block->rows_applied == (ALL_ROWS & ~row_out) && plugin.block->rows_refused == (OFF_ROWS | row_out)
                 && sites_hold && ((notices & NOTICE_CLEAN_SKY) != 0) == sky.clean
                 && Logged("renodx_attila64: clean sky: on,") == sky.clean && Logged("renodx_attila64: clean sky: off,") != sky.clean,
             "sky: the four rewrites, the row and the answer for the key, the route and a refused write");
      // The format site's own jump cannot come out again: with a rewrite missing it stays in, behind its closed gate.
      const bool jump_in = (sky.clean || (!sky.row_in && sky.failing_write >= FIRST_SKY_PATCH));
      Expect((*at(SITES[LABEL_SKY_CUBE_FORMAT].address) == 0xe9) == jump_in,
             "sky: the format site's jump is in only where the row was to be written");
      plugin.game_started(&api);
      Expect(plugin.block->rows_changed.load() == 0, "sky: the game's start finds the sites as init left them");
    }
    for (const auto& [picked, expected] : {std::pair{46ull, 23ull}, std::pair{7ull, 7ull}, std::pair{43ull, 43ull}, std::pair{23ull, 23ull}}) {
      trampoline::MidContext context = {.rax = picked};
      SkyCubeFormatHandler(&context);
      Expect(context.rax == expected, "sky: R11G11B10F becomes RGBA16F, the game's other formats stay");
    }
  }
  SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, nullptr);
  set_ini_key_off(nullptr);

  write_game();
  *at(BUILD_ID_NOTE_ADDRESS + 20) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"wrong_game", MODULE_NAME, api);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_GAME && every_site_untouched() && !Logged("loader frame cap")
               && Logged("renodx_attila64: not used: another game build"),
           "dll: another game build refuses and writes nothing");
  }
  // write_game puts the fake game's header back after each of these cases.
  write_game();
  *at(GAME_LO + 1) ^= 1;
  {
    const auto [plugin, result] = init_copy(L"no_elf_magic", MODULE_NAME, api);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_GAME && every_site_untouched()
               && Logged("renodx_attila64: not used: another game build"),
           "dll: no ELF magic at the game's start refuses and writes nothing");
  }
  // The loader's range is checked first and alone decides: with another game start nothing of the game is read.
  {
    LoaderApi other_start = api;
    other_start.game_lo = 0x10000;
    const auto [plugin, result] = init_copy(L"wrong_start_no_magic", MODULE_NAME, other_start);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_LOADER && every_site_untouched()
               && Logged("renodx_attila64: not used: loader interface or game range not as written for")
               && !Logged("another game build"),
           "dll: another game start and no ELF magic: the loader's line (the range is checked before the game is read)");
  }

  write_game();
  {
    LoaderApi short_range = api;
    short_range.game_hi = GAME_HI_MIN - 1;
    const auto [plugin, result] = init_copy(L"wrong_loader", MODULE_NAME, short_range);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_LOADER && every_site_untouched() && !Logged("loader frame cap")
               && Logged("renodx_attila64: not used: loader interface or game range not as written for"),
           "dll: a short game range refuses");
  }
  for (const auto& [folder, api_version, game_lo, what] :
       {std::tuple{L"wrong_api", uint32_t{0}, uintptr_t{GAME_LO}, "dll: api version 0 refuses and writes nothing"},
        std::tuple{L"wrong_start", uint32_t{LOADER_API_VERSION}, uintptr_t{0x10000},
                   "dll: another game start refuses and writes nothing"}}) {
    LoaderApi other = api;
    other.api_version = api_version;
    other.game_lo = game_lo;
    const auto [plugin, result] = init_copy(folder, MODULE_NAME, other);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_LOADER && every_site_untouched() && !Logged("loader frame cap")
               && Logged("renodx_attila64: not used: loader interface or game range not as written for"),
           what);
  }
  {
    LoaderApi newer = api;
    newer.api_version = LOADER_API_VERSION + 1;
    newer.game_hi = GAME_HI_MIN + 0x1000;
    const auto [plugin, result] = init_copy(L"newer_loader", MODULE_NAME, newer);
    Expect(result == 0 && status_of(plugin) == STATUS_READY && plugin.block->rows_applied == ALL_ROWS
               && plugin.block->rows_refused == OFF_ROWS && *at(SITES[LABEL_PACK_ENTRY].address) == 0xe9
               && Logged("PACK_ENTRY 0x3416d50: applied") && !Logged("not used:"),
           "dll: a newer api and a longer game range are accepted, the sites go in");
  }
  write_game();
  {
    const auto [plugin, result] = init_copy(L"renamed", L"renodx_attila64_old.dll", api);
    Expect(result == 1 && status_of(plugin) == STATUS_WRONG_LOADER && Logged("renamed") && every_site_untouched()
               && !Logged("loader frame cap"),
           "dll: a renamed file refuses and writes nothing");
  }
  DeleteFileW(ini_path.c_str());

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
