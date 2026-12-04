#include "../bindless.h"
#include "culling.h"

cbuffer Uniforms : register(b0)
{
	uint view_id;
	uint cull_views_buffer_id;

	uint traversal_queue_a_buffer_id;
	uint traversal_count_a_buffer_id;
	uint max_queue_size;

	uint occluded_instances_buffer_id;
	uint occluded_instances_count_buffer_id;

	uint instances_pass_mask_buffer_id;
	uint instances_count;

	uint hiz_tex_id;
	uint hiz_width;
	uint hiz_height;
	uint hiz_mips;
	uint current_pass_mask;
};

#define cull_views BINDLESS_SB(CullView, cull_views_buffer_id)
#define lod_nodes_buffer BINDLESS_BAB(global_lod_nodes_buffer_id)

#define traversal_queue_a BINDLESS_RWSB(TraversalItem, traversal_queue_a_buffer_id)
#define traversal_count_a BINDLESS_RWBAB(traversal_count_a_buffer_id)

#define occluded_instances BINDLESS_RWBAB(occluded_instances_buffer_id)
#define occluded_instances_count BINDLESS_RWBAB(occluded_instances_count_buffer_id)

#define pass_mask_buffer BINDLESS_BAB(instances_pass_mask_buffer_id)

void enqueueRoot(uint instance_id, Mesh mesh)
{
	LodNode root_node = lod_nodes_buffer.Load<LodNode>(sizeof(LodNode) * (mesh.lod_nodes_offset + mesh.root_group_offset));
	bool is_leaf = (root_node.child_count == 0);

	uint base_slot;
	traversal_count_a.InterlockedAdd(0, 1, base_slot);
	if (base_slot >= max_queue_size)
		return;

	TraversalItem item;
	item.instance_id = instance_id;
	if (is_leaf)
		item.packed = packGroupItem(root_node.group_index, root_node.meshlet_count);
	else
		item.packed = packNodeItem(root_node.first_child, root_node.child_count);
	traversal_queue_a[base_slot] = item;
}

[numthreads(THREADGROUP_SIZE, 1, 1)]
void CSMain(uint3 dispatchID : SV_DispatchThreadID)
{
	uint thread_id = dispatchID.x;
	uint id;

	#if IS_FIX
		uint occluded_count = occluded_instances_count.Load(0);
		if (thread_id >= occluded_count)
			return;
		id = occluded_instances.Load(thread_id * sizeof(uint));
	#else
		id = thread_id;
		if (id >= instances_count)
			return;

		uint pass_mask = pass_mask_buffer.Load(id * sizeof(uint));
		if ((pass_mask & current_pass_mask) == 0)
			return;
	#endif

	Instance instance = getInstance(id);
	Mesh mesh = getMesh(instance.mesh_id);

	if ((mesh.flags & MESH_FLAG_MESHLET) == 0)
		return;

	float3 bound_center = instance.bound_center.xyz;
	float3 bound_extent = instance.bound_extent.xyz;
	transformBoundBox(bound_center, bound_extent, instance.world_transform);
	FrustumCullData cull_data = getFrustumCullData(bound_center, bound_extent, cull_views[view_id]);

	if (!cull_data.is_visible)
		return;

	#if USE_OCCLUSION
		// Main would cull against prev-frame hiz, Fix pass would use current frame hiz
		Texture2D hiz_tex = BINDLESS_TEX2D(hiz_tex_id);
		bool is_occluded = isHizOcclusionCulled(cull_data, float2(hiz_width, hiz_height), hiz_mips, hiz_tex);
	#else
		bool is_occluded = false;
	#endif

	if (is_occluded)
	{
		#if !IS_FIX
			// Defer to Fix pass
			uint slot;
			occluded_instances_count.InterlockedAdd(0, 1, slot);
			if (slot < instances_count)
				occluded_instances.Store(slot * sizeof(uint), id);
		#endif
		return;
	}

	enqueueRoot(id, mesh);
}
