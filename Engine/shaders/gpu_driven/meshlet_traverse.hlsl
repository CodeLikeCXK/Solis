#include "meshlet_common.h"

cbuffer Uniforms : register(b0)
{
	uint view_id;
	uint cull_views_buffer_id;

	uint queue_in_buffer_id;
	uint count_in_buffer_id;
	uint queue_out_buffer_id;
	uint count_out_buffer_id;

	uint visible_meshlets_buffer_id;
	uint visible_meshlets_count_buffer_id;
	uint occluded_meshlets_buffer_id;
	uint occluded_meshlets_count_buffer_id;

	uint max_queue_size;
	uint max_meshlets;

	uint hiz_tex_id;
	uint hiz_width;
	uint hiz_height;
	uint hiz_mips;

	uint page_table_buffer_id;
	uint stream_requests_buffer_id;
	uint page_frames_buffer_id;
};

#define cull_views BINDLESS_SB(CullView, cull_views_buffer_id)
#define queue_in BINDLESS_SB(TraversalItem, queue_in_buffer_id)
#define count_in BINDLESS_BAB(count_in_buffer_id)
#define queue_out BINDLESS_RWSB(TraversalItem, queue_out_buffer_id)
#define count_out BINDLESS_RWBAB(count_out_buffer_id)

#define visible_meshlets BINDLESS_RWSB(MeshletCandidate, visible_meshlets_buffer_id)
#define visible_meshlets_count BINDLESS_RWBAB(visible_meshlets_count_buffer_id)
#define occluded_meshlets BINDLESS_RWSB(MeshletCandidate, occluded_meshlets_buffer_id)
#define occluded_meshlets_count BINDLESS_RWBAB(occluded_meshlets_count_buffer_id)

#define page_table BINDLESS_BAB(page_table_buffer_id)
#define stream_requests BINDLESS_RWBAB(stream_requests_buffer_id)
#define page_frames BINDLESS_RWBAB(page_frames_buffer_id)

bool requestGroupPages(uint page_table_offset, LODGroup group)
{
	bool is_resident = true;
	uint first_page = page_table_offset + unpackLocationPage(group.meshlets_location);
	for (uint page = first_page; page < first_page + group.page_count; page++)
	{
		uint last_frame = page_frames.Load(page * 4);
		if (last_frame != frame)
			page_frames.InterlockedMax(page * 4, frame, last_frame); // mark page as used this frame (for LRU eviction)
		if (page_table.Load(page * 4) != MESHLET_PAGE_NOT_RESIDENT)
			continue;

		// Add stream request for non resident page (deduplicate by frame)
		is_resident = false;
		if (last_frame != frame)
		{
			uint slot;
			stream_requests.InterlockedAdd(0, 1, slot);
			if (slot < MAX_STREAMING_REQUESTS)
				stream_requests.Store(4 + slot * 4, page);
		}
	}
	return is_resident;
}

void processSubTask(TraversalItem item, uint sub_id)
{
	bool is_group = item.isGroup();

	Instance instance = getInstance(item.instance_id);
	Mesh mesh = getMesh(instance.mesh_id);

	float scale = getScaleFromTransform(instance.world_transform);

	// NODE PATH - per child BVH node: descend further, enqueue as LOD group, or fire a streaming request.
	if (!is_group)
	{
		uint child_offset = item.getNodeChildOffset();
		LodNode child_node = lod_nodes_buffer.Load<LodNode>(sizeof(LodNode) * (mesh.lod_nodes_offset + child_offset + sub_id));

		// If child too coarse we must go deeper
		bool is_child_too_coarse = isCoarserThanNeeded(child_node.center, child_node.radius, child_node.error, instance.world_transform, scale, cull_views[view_id]);
		if (!is_child_too_coarse)
			return;

		bool is_leaf = (child_node.child_count == 0);
		if (is_leaf)
		{
			if (!requestGroupPages(mesh.page_table_offset, getLODGroup(mesh.meshlet_lod_groups_offset, child_node.group_index)))
				return;
		}

		TraversalItem out_item;
		out_item.instance_id = item.instance_id;
		out_item.packed = is_leaf
			? packGroupItem(child_node.group_index, child_node.meshlet_count)
			: packNodeItem(child_node.first_child, child_node.child_count);

		uint slot;
		count_out.InterlockedAdd(0, 1, slot);
		if (slot < max_queue_size)
			queue_out[slot] = out_item;
	}
	// GROUP PATH - children are meshlets
	else
	{
		LODGroup group = getLODGroup(mesh.meshlet_lod_groups_offset, item.getGroupIndex());
		uint meshlet_address = getPageAddress(page_table, mesh.page_table_offset, group.meshlets_location) + sub_id * sizeof(Meshlet);
		Meshlet meshlet = getMeshlet(meshlet_address);

		HizParams hiz = { hiz_tex_id, hiz_width, hiz_height, hiz_mips };
		FrustumCullData cull;
		bool is_occluded = !cullMeshletVisibility(meshlet, instance.world_transform, cull_views[view_id], hiz, cull);
		bool is_visible = cull.is_visible;

		// Pick this meshlet when:
		// 1) The finer (refined) group would be wasteful - going deeper isn't worth it, cut lands here.
		// 2) The finer group doesn't exist (finest LOD) or isn't resident - force render, no alternative.
		bool need_this_level = true;
		if (!meshlet.isMostDetailed())
		{
			LODGroup refined_group = getLODGroup(mesh.meshlet_lod_groups_offset, meshlet.refined_group_id);
			if (isResident(page_table, mesh.page_table_offset, refined_group))
				need_this_level = !isCoarserThanNeeded(refined_group.center, refined_group.radius, refined_group.error, instance.world_transform, scale, cull_views[view_id]);
		}

		bool selected = is_visible && need_this_level;
		if (!selected)
			return;

		MeshletCandidate candidate;
		candidate.instance_id = item.instance_id;
		candidate.meshlet_address = meshlet_address;

		if (!is_occluded)
		{
			appendVisibleMeshlet(candidate, visible_meshlets, visible_meshlets_count, max_meshlets);
		}
		#if !IS_FIX
		else
		{
			// Defer to Meshlet Flat Fix pass
			appendOccluded(candidate, true, occluded_meshlets, occluded_meshlets_count, max_meshlets);
		}
		#endif
	}
}

[numthreads(THREADGROUP_SIZE, 1, 1)]
void CSMain(uint3 group_id : SV_GroupID, uint3 group_thread_id : SV_GroupThreadID)
{
	uint item_count = min(count_in.Load(0), max_queue_size);
	if (group_id.x >= item_count)
		return;

	TraversalItem item = queue_in[group_id.x];
	uint sub_count = item.getSubCount();

	for (uint sub_id = group_thread_id.x; sub_id < sub_count; sub_id += THREADGROUP_SIZE)
	{
		processSubTask(item, sub_id);
	}
}
