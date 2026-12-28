#pragma once
#include "meshlet.h"
#include "gpu_driven/culling.h"

cbuffer GeometryPassConstants : register(b0)
{
	uint view_id;
	uint cull_views_buffer_id;
	uint visible_meshlets_buffer_id;
	uint page_table_buffer_id;
};

static StructuredBuffer<CullView> cull_views = ResourceDescriptorHeap[cull_views_buffer_id];
static StructuredBuffer<MeshletCandidate> visible_meshlets_buffer = ResourceDescriptorHeap[visible_meshlets_buffer_id];
static ByteAddressBuffer page_table = ResourceDescriptorHeap[page_table_buffer_id];

struct MeshletDraw
{
	MeshletCandidate candidate;
	Instance instance;
	Meshlet meshlet;
	Mesh mesh;
	uint vertices_address;
	uint triangles_address;
};

MeshletDraw fetchMeshletDraw(uint meshlet_candidate_id)
{
	MeshletDraw draw;
	draw.candidate = visible_meshlets_buffer[meshlet_candidate_id];
	draw.instance = getInstance(draw.candidate.instance_id);
	draw.meshlet = getMeshlet(draw.candidate.meshlet_address);
	draw.mesh = getMesh(draw.instance.mesh_id);
	draw.vertices_address = getPageAddress(page_table, draw.mesh.page_table_offset, draw.meshlet.vertex_location);
	draw.triangles_address = getPageAddress(page_table, draw.mesh.page_table_offset, draw.meshlet.triangle_location);
	return draw;
}
