#pragma once
#include "streaming.h"

struct HizParams
{
	uint tex_id;
	uint width;
	uint height;
	uint mips;
};

bool cullMeshletVisibility(
	Meshlet meshlet,
	float4x4 world_transform,
	CullView view,
	HizParams hiz,
	out FrustumCullData cull)
{
	float3 bound_extent = meshlet.bound_extent;
	float3 bound_center = meshlet.bound_min + bound_extent;
	transformBoundBox(bound_center, bound_extent, world_transform);
	cull = getFrustumCullData(bound_center, bound_extent, view);

	if (!cull.is_visible)
		return false;

	#if USE_OCCLUSION
		return !isHizOcclusionCulled(cull, float2(hiz.width, hiz.height), hiz.mips, BINDLESS_TEX2D(hiz.tex_id));
	#else
		return true;
	#endif
}

uint appendVisibleMeshlet(
	MeshletCandidate candidate,
	RWStructuredBuffer<MeshletCandidate> visible_meshlets,
	RWByteAddressBuffer visible_meshlets_count,
	uint max_meshlets)
{
	uint slot;
	visible_meshlets_count.InterlockedAdd(0, 1, slot);
	if (slot < max_meshlets)
		visible_meshlets[slot] = candidate;
	return slot;
}

void appendOccluded(
	MeshletCandidate candidate,
	bool do_append,
	RWStructuredBuffer<MeshletCandidate> occluded_meshlets,
	RWByteAddressBuffer occluded_meshlets_count,
	uint max_meshlets)
{
	if (!do_append)
		return;

	uint slot;
	occluded_meshlets_count.InterlockedAdd(0, 1, slot);
	if (slot < max_meshlets)
		occluded_meshlets[slot] = candidate;
}
