#include "../meshlet.h"

struct MeshletDecodeJob
{
	uint meshlet_address;
	uint page_address;
	float position_scale;
	uint first_vertex;
	uint first_triangle;
};

cbuffer Constants : register(b0)
{
	uint jobs_buffer_id;
	uint vertices_buffer_id;
	uint indices_buffer_id;
	uint job_count;
};

static StructuredBuffer<MeshletDecodeJob> jobs = ResourceDescriptorHeap[jobs_buffer_id];
static RWStructuredBuffer<float3> vertices = ResourceDescriptorHeap[vertices_buffer_id];
static RWStructuredBuffer<uint3> indices = ResourceDescriptorHeap[indices_buffer_id];

[numthreads(64, 1, 1)]
void CSMain(uint3 thread_id : SV_DispatchThreadID)
{
	if (thread_id.x >= job_count)
		return;

	MeshletDecodeJob job = jobs[thread_id.x];
	Meshlet meshlet = getMeshlet(job.meshlet_address);
	uint vertices_address = job.page_address + unpackLocationOffset(meshlet.vertex_location);
	uint triangles_address = job.page_address + unpackLocationOffset(meshlet.triangle_location);

	for (uint vertex_id = 0; vertex_id < meshlet.getVertexCount(); vertex_id++)
		vertices[job.first_vertex + vertex_id] = loadMeshletPosition(vertex_id, meshlet, job.position_scale, vertices_address);

	for (uint triangle_id = 0; triangle_id < meshlet.getTriangleCount(); triangle_id++)
		indices[job.first_triangle + triangle_id] = loadMeshletTriangle(triangle_id, triangles_address);
}
