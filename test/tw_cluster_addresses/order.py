"""Do the cluster BLASes' addresses reach their instances at the right moment? Reads the helper's source; nothing runs.

The driver places the cluster BLASes in one buffer (rt_d3d12.hpp SceneSet::cluster_blases), rt_sway's MODE_ADDRESSES writes their addresses into
the instances. Most mistakes there can not be tried on the card: a top level that is given a wrong address can lose the device. So each
stands here as a planted fault, a change of the text that a rule has to name.
  python -I order.py [<dlaa_helper folder>]    0: the source keeps every rule and every planted fault is named; 1: else
"""
import pathlib
import re
import sys

FOLDER = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2] / 'src/games/twattila/dlaa_helper'
PLACED = 'place_cluster_blases(written);\n      }\n      const std::array<D3D12_RESOURCE_BARRIER, 2> to_build'
COPIED = 'place_cluster_blases(written);\n        const auto to_build'
PARTITIONED = 'place_cluster_blases(slot->ptlas_device.Get());'

# Texts that have to stand in this order, each once (from the one before it on).
ORDERS = {
    'the zeros go in before every build': (
        'std::memset(data + CLUSTER_DESTINATION_OFFSET, 0, CLUSTER_BLASES * 8);',
        'list->CopyBufferRegion(cluster_destination_.Get(), 0, slot->clusters.Get(), CLUSTER_DESTINATION_OFFSET, CLUSTER_BLASES * 8);',
        'build_blases(write_set->cluster_blas_inputs, blas_desc.indirectArgCount, 0, 0)'),
    'the driver has written before they are read': (
        'say_refused(2048, ', 'list->ResourceBarrier(1, &uav_barrier);', 'if (cluster_sizes_ && slot->size_counts.written) {', 'units_clustered = cluster_built[0]',
        'const auto place_cluster_blases = '),
    'with placed meshes: behind rt_place, before rt_drop': (
        'list->SetComputeRootUnorderedAccessView(ROOT_SCRATCH, tlas_scratch_->GetGPUVirtualAddress());', 'place_dispatch.data(), 0);', PLACED,
        'list->SetPipelineState(drop_.pipeline.Get());', 'instance_descs = written->GetGPUVirtualAddress();', 'placed_last_ = 1 - placed_last_;'),
    "rt_drop's own rows are bound behind that pass": (
        'list->SetPipelineState(drop_.pipeline.Get());', 'ROOT_MICROMAP_INDICES, build_rows_->GetGPUVirtualAddress()', 'const std::array<uint32_t, 6> drop_dispatch'),
    'none placed: behind those who ask whether rt_place ran, before the top level': (
        'hit_materials_.WriteFrame(list, slot_index, (instance_descs != slot->instances->GetGPUVirtualAddress())', 'recorded_scene_ = {.cpu_instances',
        'if (!places && has_address_place()) {', 'placed_instances_[1 - placed_last_].Get()', COPIED, 'instance_descs = written->GetGPUVirtualAddress();',
        'list->SetPipelineState(tlas_instances_pipeline_.Get());', 'list->BuildRaytracingAccelerationStructure(&top_build'),
    'partitioned: behind the copy of its writes, before its build': (
        'address_places.fill(UINT32_MAX);  // the write', 'copy(PTLAS_OPS_OFFSET, ', PARTITIONED, 'list->ResourceBarrier(1, &to_read);',
        'NvAPI_D3D12_BuildRaytracingPartitionedTlasIndirect(list, &params)'),
}
# Texts that have to stand there.
RULES = {
    'the driver places them': 'TYPE_BUILD_BLAS_FROM_CLAS,\n          .mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_IMPLICIT_DESTINATIONS,',
    'the buffer is asked for one argument more': '.maxArgCount = CLUSTER_RUNS,',
    'the buffer holds the whole room': '        blas_info.resultDataMaxSizeInBytes,\n    };',
    'the batch writes from its start': '.batchResultData = write_set->cluster_blases->GetGPUVirtualAddress(),',
    'a place belongs to an argument': 'address_places[blas_arguments[blas]] = ',
    'only for a structure that was built': 'if (!cluster_built[blas] || instance_count >= CPU_INSTANCES) continue;',
    'at the address of its instance': 'offsetof(D3D12_RAYTRACING_INSTANCE_DESC, AccelerationStructure)',
    'a slice is asked for its own clusters': 'slice.clasDesc = {.maxTotalClasCount = run_clusters, .maxClasCountPerArg = run_clusters};',
    'a slice ends in the buffer': 'start + needed.resultDataMaxSizeInBytes <= write_set->blases_bytes',
    'a slice is built with the inputs it was asked with': 'fits ? build_blases(slice, 0, arg, start) : NVAPI_INSUFFICIENT_BUFFER',
    'partitioned: the drawn grass keeps its own': 'if (units_clustered && at >= MAX_INSTANCES && at < SMOKE_PLACE) {',
    'partitioned: one no longer wanted goes': ': written.flags != UINT32_MAX;',
    'the pass is there or no Mega Geometry': '!MakePso(std::data(RT_SWAY), std::size(RT_SWAY), &sway_pipeline_))) {\n      sway_pipeline_.Reset();\n      clusters_ = false;',
    'the digest names them by their place': '} else if (place >= MAX_INSTANCES && place < SMOKE_PLACE) {',
}
SHADER_RULES = {
    'the shader writes one address a place': 'if (place != ~0u) written.Store2(place, addresses.Load2(index * 8u));',
}
# name: (text, what stands there instead, and so on). The rule it breaks has to be named.
FAULTS = {
    'old addresses stay': ('std::memset(data + CLUSTER_DESTINATION_OFFSET, 0, CLUSTER_BLASES * 8);', ''),
    'behind rt_drop': (PLACED, 'to_build_placeholder;\n      }\n      const std::array<D3D12_RESOURCE_BARRIER, 2> to_build', 'instance_descs = written->GetGPUVirtualAddress();\n      tlas_instances',
                       PLACED + ' = 0;\n      instance_descs = written->GetGPUVirtualAddress();\n      tlas_instances'),
    'the copy in front of WriteFrame': ('if (hit_materials_.Made()) {\n      // The camera', 'if (!places && has_address_place()) {\n      instance_descs = written->GetGPUVirtualAddress();\n    }\n    if (hit_materials_.Made()) {\n      // The camera'),
    'the copy turns the lists': (COPIED, 'placed_last_ = 1 - placed_last_;\n        ' + COPIED),
    'rt_drop without its rows': ('        list->SetComputeRootUnorderedAccessView(ROOT_MICROMAP_INDICES, build_rows_->GetGPUVirtualAddress());\n        list->SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DESCS, drop_', '        list->SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DESCS, drop_'),
    'half the buffer': ('        blas_info.resultDataMaxSizeInBytes,\n    };', '        blas_info.resultDataMaxSizeInBytes / 2,\n    };'),
    'asked for three arguments': ('.maxArgCount = CLUSTER_RUNS,', '.maxArgCount = CLUSTER_BLASES,'),
    'place by structure': ('address_places[blas_arguments[blas]] = ', 'address_places[blas] = '),
    'place though refused': ('if (!cluster_built[blas] || instance_count', 'if (instance_count'),
    'a slice past the buffer': (' && start + needed.resultDataMaxSizeInBytes <= write_set->blases_bytes', ''),
    "a slice at the room's limits": ('build_blases(slice, 0, arg, start)', 'build_blases(write_set->cluster_blas_inputs, 0, arg, start)'),
    'the drawn grass overwritten': (' && at < SMOKE_PLACE) {\n            address_places', ') {\n            address_places'),
    'the old inactive rule': (': written.flags != UINT32_MAX;', ': (written.flags != UINT32_MAX && written.blas != 0);'),
    'partitioned: the pass before the copy of its writes': (PARTITIONED, '', 'copy(PTLAS_WRITES_OFFSET, ', PARTITIONED + '\n        copy(PTLAS_WRITES_OFFSET, '),
    'no wait for the driver': ('list->ResourceBarrier(1, &uav_barrier);\n        if (cluster_sizes_ && slot->', 'if (cluster_sizes_ && slot->'),
}


def code(path: pathlib.Path) -> str:
    return path.read_bytes().decode('utf-8').replace('\r\n', '\n')


def broken(helper: str, shader: str) -> list[str]:
    wrong = [f'{name}: "{text[:70]}" stands {helper.count(text)} times' for name, text in RULES.items() if helper.count(text) != 1]
    wrong += [f'{name}: not in the shader' for name, text in SHADER_RULES.items() if text not in shader]
    for name, texts in ORDERS.items():
        at = 0
        for text in texts:
            found = helper.find(text, at)
            if found < 0:
                wrong.append(f'{name}: "{text[:70]}" does not stand behind the one before it')
                break
            at = found + len(text)
    # The list is turned once, by rt_place's own branch, and nothing takes the instances for rt_place's before the hits' materials asked.
    if helper.count('placed_last_ = 1 - placed_last_;') != 1:
        wrong.append('the lists are turned more than once')
    if helper.count('if (!places && has_address_place()) {') != 1:
        wrong.append('none placed: the copy stands more than once')
    mode = re.search(r'const std::array<uint32_t, 8> dispatch = \{(\d+), CLUSTER_BLASES, 0, CLUSTER_PLACES_OFFSET\};', helper)
    if mode is None or f'static const uint MODE_ADDRESSES = {mode[1]}u;' not in shader:
        wrong.append("the helper's mode is not the shader's MODE_ADDRESSES")
    return wrong


def main() -> int:
    helper = code(FOLDER / 'rt_d3d12.hpp')
    shader = code(FOLDER / 'rt_sway.cs_6_5.hlsl')
    wrong = broken(helper, shader)
    print('the source:', 'every rule kept' if not wrong else 'RED', *wrong, sep='\n  ')
    missed = []
    for name, changes in FAULTS.items():
        planted = helper
        for text, instead in zip(changes[::2], changes[1::2]):
            if planted.count(text) != 1:
                missed.append(f'{name}: "{text[:60]}" stands {planted.count(text)} times, nothing planted')
            planted = planted.replace(text, instead)
        named = broken(planted, shader)
        print(f'planted: {name}: ' + (named[0].split(':')[0] if named else 'NOT NAMED'))
        if not named:
            missed.append(f'{name}: not named')
    print('PASS' if not wrong and not missed else 'FAIL', f'order: {len(ORDERS) + len(RULES) + len(SHADER_RULES) + 3} rules, {len(FAULTS)} planted faults', *missed, sep='\n  ')
    return 1 if wrong or missed else 0


sys.exit(main())
