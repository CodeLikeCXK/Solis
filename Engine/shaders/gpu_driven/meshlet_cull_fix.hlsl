#include "meshlet_common.h"

cbuffer Uniforms : register(b0)
{
	uint view_id;
	uint cull_views_buffer_id;

	uint visible_meshlets_buffer_id;
	uint visible_meshlets_count_buffer_id;
	uint max_meshlets;

	uint occluded_meshlets_buffer_id;
	uint occluded_meshlets_count_buffer_id;

	uint hiz_tex_id;
	uint hiz_width;
	uint hiz_height;
	uint hiz_mips;
};

#define cull_views BINDLESS_SB(CullView, cull_views_buffer_id)
#define visible_meshlets BINDLESS_RWSB(MeshletCandidate, visible_meshlets_buffer_id)
#define visible_meshlets_count BINDLESS_RWBAB(visible_meshlets_count_buffer_id)
#define occluded_meshlets BINDLESS_RWSB(MeshletCandidate, occluded_meshlets_buffer_id)
#define occluded_meshlets_count BINDLESS_RWBAB(occluded_meshlets_count_buffer_id)

[numthreads(THREADGROUP_SIZE, 1, 1)]
void CSMain(uint3 dispatch_id : SV_DispatchThreadID)
{
	uint id = dispatch_id.x;
	uint count = min(occluded_meshlets_count.Load(0), max_meshlets);
	if (id >= count)
		return;

	MeshletCandidate candidate = occluded_meshlets[id];
	Instance instance = getInstance(candidate.instance_id);

	Meshlet meshlet = getMeshlet(candidate.meshlet_address);

	HizParams hiz = { hiz_tex_id, hiz_width, hiz_height, hiz_mips };
	FrustumCullData cull;
	if (!cullMeshletVisibility(meshlet, instance.world_transform, cull_views[view_id], hiz, cull))
		return;

	appendVisibleMeshlet(candidate, visible_meshlets, visible_meshlets_count, max_meshlets);
}
