#pragma once
#include "RHI/RHIBuffer.h"
#include "Rendering/ShaderStructs.h"
#include "entt/entt.hpp"
#include <EASTL/hash_map.h>
#include <EASTL/string.h>
#include <EASTL/vector.h>

class Scene;

struct alignas(16) BakeBVHNode
{
	glm::vec3 aabb_min;
	uint32_t left_or_first;
	glm::vec3 aabb_max;
	uint32_t tri_count;
};
static_assert(sizeof(BakeBVHNode) == 32);

struct alignas(16) BakeTriangle
{
	glm::vec4 v0_u0;
	glm::vec4 v1_u1;
	glm::vec4 v2_u2;
	glm::vec4 n0_v0;
	glm::vec4 n1_v1;
	glm::vec4 n2_v2;
	uint32_t material_id;
	uint32_t pad[3];
};
static_assert(sizeof(BakeTriangle) == 112);

struct DDGICacheAtlasData
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t array_layers = 0;
	uint32_t bytes_per_pixel = 0;
	eastl::vector<uint8_t> pixels; // tightly packed: slice -> row -> width * bpp
};

struct DDGIStaticCacheData
{
	DDGIVolumeGPU volume{};
	DDGICacheAtlasData irradiance;
	DDGICacheAtlasData distance;
	DDGICacheAtlasData metadata;
};

class DDGIBaker
{
public:
	bool buildBVH(Scene *scene, const eastl::hash_map<entt::entity, uint32_t> &entity_material_bases);
	void releaseBVH();

	RHIBufferRef getNodesBuffer() const { return bvh_nodes_buffer; }
	RHIBufferRef getTrianglesBuffer() const { return bvh_triangles_buffer; }
	uint32_t getNodeCount() const { return node_count; }
	uint32_t getTriangleCount() const { return triangle_count; }

	static bool saveCache(const eastl::string &path, const DDGIStaticCacheData &data);
	static bool loadCache(const eastl::string &path, DDGIStaticCacheData &out_data);

private:
	RHIBufferRef bvh_nodes_buffer;
	RHIBufferRef bvh_triangles_buffer;
	uint32_t node_count = 0;
	uint32_t triangle_count = 0;
};
