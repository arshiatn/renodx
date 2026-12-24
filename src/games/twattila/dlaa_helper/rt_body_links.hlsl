/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// body_map's own passes (rt_body_map.h, R-2735), beside what rt_compact and rt_place write into it. BODY_PASS_CLEAR, before both: no
// body known, and this frame's lists empty. BODY_PASS_UNLINK, then BODY_PASS_LINK, after them: a rigid thing by the add-on's answer,
// which wins over rt_place's link (the same mesh at the same place: in a row of equal stakes that move up, the next one).
// BODY_PASS_CLOTH: runs of clusters that the processor pairs.
// src: spec:dxvk-remix@a437ee8:src/dxvk/rtx_render/rtx_accel_manager.cpp:2233-2297 (this frame's number by last frame's, invalid where it is gone).
// src: spec:dxvk-remix@a437ee8:src/dxvk/rtx_render/rtx_draw_call_tracker.cpp:237-331 (who is who: its identity first, then the same mesh at
// the same place. Here the place is known first, on the card: BODY_PASS_UNLINK takes its link back). Both directions: RTXDI FullSample's
// PrepareLights.hlsl writes its lights' numbers last -> this and this -> last the same way.
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_body_links.h -Vn RT_BODY_LINKS.
#include "./rt_body_map.hlsli"

ByteAddressBuffer cloth_runs : register(t8);            // BODY_PASS_CLOTH: {last frame's first cluster, this one's, clusters, 0} each
ByteAddressBuffer scene_instances[2] : register(t37);  // the TLAS's descs

cbuffer Dispatch : register(b1) {
  uint body_pass;     // BODY_PASS_*
  uint list;          // which of the lists by record is this frame's
  uint last_unknown;  // BODY_PASS_CLEAR: last frame's lists are not the frame just before's: emptied too
  uint count;         // BODY_PASS_UNLINK, _LINK: last frame's rigid records; BODY_PASS_CLOTH: the runs
  uint placed_last;   // which of `scene_instances` is this frame's
};

// The rigid thing that last frame's `record` was: its places in the TLAS then and now. False: gone, or another mesh now.
bool RigidThing(uint record, out uint last, out uint now) {
  last = body_map_out.Load(BodyRigidAt(1u - list, record));
  now = BODY_NONE;
  const uint claim = BodyAnswer(BODY_ANSWERS_RIGID_ROW, record);
  if (claim == 0xFFFFFFFFu || last == BODY_NONE) return false;
  last &= ~BODY_RIGID_NEW;
  now = body_map_out.Load(BodyRigidAt(list, claim & (BODY_RIGID_ROOM - 1u)));
  if ((now & BODY_RIGID_NEW) != 0u) return false;  // BODY_NONE too
  // The InstanceID: the mesh's record, a new one at each of its builds.
  return ((scene_instances[1u - placed_last].Load(last * 64u + 48u) ^ scene_instances[placed_last].Load(now * 64u + 48u)) & 0xFFFFFFu) == 0u;
}

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
  const uint index = (group.y * 65535u + group.x) * 64u + lane;  // rows of 65535 groups (D3D12's most along x)
  if (body_pass == BODY_PASS_CLEAR) {
    // 16 bytes a thread, to the buffer's end.
    const uint at = BODY_MAP_CLUSTERS + index * 16u;
    if (at < BODY_MAP_SOLDIERS) {
      body_map_out.Store4(at, uint4(BODY_NONE, BODY_STILL, BODY_NONE, BODY_STILL));
      return;
    }
    if (at < BODY_MAP_PLACED && last_unknown == 0u) {
      const uint of_list = (at < BODY_MAP_RIGID) ? (at - BODY_MAP_SOLDIERS) / (BODY_SOLDIER_ROOM * 8u) : (at - BODY_MAP_RIGID) / (BODY_RIGID_ROOM * 4u);
      if (of_list != list) return;
    }
    // A thing in the TLAS is never BODY_STILL: it has a place of its own there, or none is known.
    body_map_out.Store4(at, BODY_NONE.xxxx);
    return;
  }
  if (body_pass == BODY_PASS_CLOTH) {
    const uint run = group.y * 65535u + group.x;
    if (run >= count) return;
    const uint3 clusters = cloth_runs.Load3(run * 16u);
    for (uint cluster = lane; cluster < clusters.z; cluster += 64u) {
      const uint now = BODY_CLUSTER | (clusters.y + cluster);
      body_map_out.Store(BodyPairAt(now) + 4u, BODY_NONE);  // it was BODY_STILL
      BodyLink(BODY_CLUSTER | (clusters.x + cluster), now);
    }
    return;
  }
  uint last;
  uint now;
  if (index >= count || !RigidThing(index, last, now)) return;
  if (body_pass == BODY_PASS_LINK) {
    BodyLink(last, now);
    return;
  }
  // Both ends' links of rt_place, and with each its other end.
  uint other;
  body_map_out.InterlockedExchange(BodyPairAt(now) + 4u, BODY_NONE, other);
  if (other != BODY_NONE) body_map_out.Store(BodyPairAt(other), BODY_NONE);
  body_map_out.InterlockedExchange(BodyPairAt(last), BODY_NONE, other);
  if (other != BODY_NONE) body_map_out.Store(BodyPairAt(other) + 4u, BODY_NONE);
}
