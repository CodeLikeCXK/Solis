#include "pch.h"
#include "DDGIBaker.h"
#include "RHI/DynamicRHI.h"
#include "Scene/Scene.h"
#include "Scene/Entity.h"
#include "Scene/Components.h"
#include "Rendering/Model.h"
#include "Assets/MeshFormat.h"
#include "meshoptimizer.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>

namespace
{
constexpr uint32_t DDGI_CACHE_MAGIC = 0x49474444u; // 'DDGI'
constexpr uint32_t DDGI_CACHE_VERSION = 1u;
constexpr uint32_t SAH_BINS = 8u;
constexpr uint32_t BVH_LEAF_MAX_TRIS = 4u;

struct AABB
{
	glm::vec3 min = glm::vec3(std::numeric_limits<float>::max());
	glm::vec3 max = glm::vec3(-std::numeric_limits<float>::max());

	void expand(const glm::vec3 &p)
	{
		min = glm::min(min, p);
		max = glm::max(max, p);
	}

	void expand(const AABB &b)
	{
		min = glm::min(min, b.min);
		max = glm::max(max, b.max);
	}

	float halfArea() const
	{
		glm::vec3 e = glm::max(max - min, glm::vec3(0.0f));
		return e.x * e.y + e.y * e.z + e.z * e.x;
	}
};

struct TriRef
{
	AABB bounds;
	glm::vec3 centroid;
	uint32_t tri_idx;
};

uint32_t shift_right_64(uint32_t high, uint32_t low, uint32_t shift)
{
	return shift == 0 ? low : (low >> shift) | (high << (32 - shift));
}

uint32_t low_bits(uint32_t value, uint32_t bit_count)
{
	return bit_count >= 32 ? value : (value & ((1u << bit_count) - 1u));
}

glm::vec2 unpack_snorm16x2(uint32_t packed)
{
	int16_t lo = static_cast<int16_t>(packed & 0xFFFFu);
	int16_t hi = static_cast<int16_t>(packed >> 16);
	return glm::vec2(lo, hi) / 32767.0f;
}

glm::vec3 oct_decode(glm::vec2 e)
{
	glm::vec3 n(e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y));
	if (n.z < 0.0f)
	{
		float nx = (1.0f - std::abs(n.y)) * (n.x >= 0.0f ? 1.0f : -1.0f);
		float ny = (1.0f - std::abs(n.x)) * (n.y >= 0.0f ? 1.0f : -1.0f);
		n.x = nx;
		n.y = ny;
	}
	float len = glm::length(n);
	return len > 1e-6f ? (n / len) : glm::vec3(0.0f, 1.0f, 0.0f);
}

void push_transformed_triangle(
	eastl::vector<BakeTriangle> &out_tris,
	const glm::mat4 &world,
	const glm::mat3 &normal_mat,
	uint32_t material_id,
	const glm::vec3 &p0, const glm::vec3 &n0, const glm::vec2 &uv0,
	const glm::vec3 &p1, const glm::vec3 &n1, const glm::vec2 &uv1,
	const glm::vec3 &p2, const glm::vec3 &n2, const glm::vec2 &uv2)
{
	BakeTriangle tri{};
	glm::vec3 wp0 = glm::vec3(world * glm::vec4(p0, 1.0f));
	glm::vec3 wp1 = glm::vec3(world * glm::vec4(p1, 1.0f));
	glm::vec3 wp2 = glm::vec3(world * glm::vec4(p2, 1.0f));

	glm::vec3 wn0 = glm::normalize(normal_mat * n0);
	glm::vec3 wn1 = glm::normalize(normal_mat * n1);
	glm::vec3 wn2 = glm::normalize(normal_mat * n2);

	tri.v0_u0 = glm::vec4(wp0, uv0.x);
	tri.v1_u1 = glm::vec4(wp1, uv1.x);
	tri.v2_u2 = glm::vec4(wp2, uv2.x);
	tri.n0_v0 = glm::vec4(wn0, uv0.y);
	tri.n1_v1 = glm::vec4(wn1, uv1.y);
	tri.n2_v2 = glm::vec4(wn2, uv2.y);
	tri.material_id = material_id;
	out_tris.push_back(tri);
}

void extract_meshlet_triangles(
	const Engine::Mesh *mesh,
	const Engine::MeshletFileView &file_view,
	const glm::mat4 &world,
	const glm::mat3 &normal_mat,
	uint32_t material_id,
	eastl::vector<BakeTriangle> &out_tris)
{
	const auto &pages = mesh->meshlet_data->pages;
	const bool has_tangent = (mesh->attribute_flags & MeshFormat::MESH_ATTR_TANGENT) != 0;
	const bool has_uv = (mesh->attribute_flags & MeshFormat::MESH_ATTR_UV) != 0;
	const uint32_t uv_offset = has_tangent ? 12u : 4u;
	const uint32_t attribute_stride = has_uv ? (uv_offset + 8u) : uv_offset;

	eastl::vector<uint8_t> page_buf;
	for (const Engine::MeshletGeometry::Page &page : pages)
	{
		page_buf.resize(page.getGpuBytes() + 16);
		const uint8_t *src = file_view.pages_data + page.file_offset;
		memcpy(page_buf.data(), src, page.getIndicesOffset());

		const uint8_t *src_tris = src + page.getIndicesOffset();
		uint8_t *dst_tris = page_buf.data() + page.getIndicesOffset();
		uint32_t decoded_tris[256 * 3 / 4];
		while (src_tris < src + page.getFileBytes())
		{
			uint8_t tri_count = *src_tris;
			src_tris += sizeof(tri_count);
			uint16_t encoded_bytes = 0;
			memcpy(&encoded_bytes, src_tris, sizeof(encoded_bytes));
			src_tris += sizeof(encoded_bytes);

			int res = meshopt_decodeMeshlet(nullptr, 0, 4, decoded_tris, tri_count, 3, src_tris, encoded_bytes);
			ENGINE_ASSERT(res == 0);
			src_tris += encoded_bytes;

			uint32_t idx_count = tri_count * 3;
			memcpy(dst_tris, decoded_tris, idx_count);
			dst_tris += idx_count;
		}

		const uint32_t meshlets_in_page = page.meshlets_bytes / sizeof(Meshlet);
		const Meshlet *meshlets = reinterpret_cast<const Meshlet *>(page_buf.data());
		for (uint32_t m = 0; m < meshlets_in_page; m++)
		{
			const Meshlet &meshlet = meshlets[m];
			if (!meshlet.isMostDetailed())
				continue;

			uint32_t px_bits = (meshlet.position_bits & 0xFu) + 1u;
			uint32_t py_bits = ((meshlet.position_bits >> 4) & 0xFu) + 1u;
			uint32_t pz_bits = ((meshlet.position_bits >> 8) & 0xFu) + 1u;
			uint32_t vert_bits = px_bits + py_bits + pz_bits;

			uint32_t verts_off = unpackLocationOffset(meshlet.vertex_location);
			uint32_t tris_off = unpackLocationOffset(meshlet.triangle_location);
			uint32_t pos_size = ((meshlet.vertex_count * vert_bits + 31u) / 32u) * 4u;
			uint32_t attr_off = verts_off + pos_size;

			auto decode_vertex = [&](uint8_t local_v, glm::vec3 &out_p, glm::vec3 &out_n, glm::vec2 &out_uv)
			{
				uint32_t bit_off = uint32_t(local_v) * vert_bits;
				const uint8_t *word_ptr = page_buf.data() + verts_off + ((bit_off >> 5) << 2);
				uint32_t d0 = 0, d1 = 0, d2 = 0;
				memcpy(&d0, word_ptr, 4);
				memcpy(&d1, word_ptr + 4, 4);
				memcpy(&d2, word_ptr + 8, 4);

				uint32_t shift = bit_off & 31u;
				uint32_t lo = shift_right_64(d1, d0, shift);
				uint32_t hi = shift_right_64(d2, d1, shift);

				uint32_t qx = low_bits(lo, px_bits);
				lo = shift_right_64(hi, lo, px_bits);
				hi >>= px_bits;
				uint32_t qy = low_bits(lo, py_bits);
				lo = shift_right_64(hi, lo, py_bits);
				uint32_t qz = low_bits(lo, pz_bits);

				out_p = meshlet.bound_min + glm::vec3(float(qx), float(qy), float(qz)) * mesh->position_scale;

				uint32_t packed_norm = 0;
				memcpy(&packed_norm, page_buf.data() + attr_off + local_v * attribute_stride, 4);
				out_n = oct_decode(unpack_snorm16x2(packed_norm));

				out_uv = glm::vec2(0.0f);
				if (has_uv)
					memcpy(&out_uv, page_buf.data() + attr_off + local_v * attribute_stride + uv_offset, sizeof(glm::vec2));
			};

			const uint8_t *tri_indices = page_buf.data() + tris_off;
			for (uint32_t t = 0; t < meshlet.triangle_count; t++)
			{
				glm::vec3 p[3], n[3];
				glm::vec2 uv[3];
				decode_vertex(tri_indices[t * 3 + 0], p[0], n[0], uv[0]);
				decode_vertex(tri_indices[t * 3 + 1], p[1], n[1], uv[1]);
				decode_vertex(tri_indices[t * 3 + 2], p[2], n[2], uv[2]);
				push_transformed_triangle(out_tris, world, normal_mat, material_id, p[0], n[0], uv[0], p[1], n[1], uv[1], p[2], n[2], uv[2]);
			}
		}
	}
}

void build_bvh_recursive(
	eastl::vector<BakeBVHNode> &nodes,
	eastl::vector<TriRef> &refs,
	uint32_t node_idx,
	uint32_t start,
	uint32_t count)
{
	AABB bounds;
	AABB centroid_bounds;
	for (uint32_t i = start; i < start + count; i++)
	{
		bounds.expand(refs[i].bounds);
		centroid_bounds.expand(refs[i].centroid);
	}

	nodes[node_idx].aabb_min = bounds.min;
	nodes[node_idx].aabb_max = bounds.max;

	if (count <= BVH_LEAF_MAX_TRIS)
	{
		nodes[node_idx].left_or_first = start;
		nodes[node_idx].tri_count = count;
		return;
	}

	int best_axis = -1;
	uint32_t best_split = 0;
	float best_cost = std::numeric_limits<float>::max();

	for (int axis = 0; axis < 3; axis++)
	{
		float cmin = centroid_bounds.min[axis];
		float cmax = centroid_bounds.max[axis];
		if (cmax - cmin < 1e-6f)
			continue;

		struct Bin
		{
			AABB bounds;
			uint32_t count = 0;
		} bins[SAH_BINS];

		float scale = float(SAH_BINS) / (cmax - cmin);
		for (uint32_t i = start; i < start + count; i++)
		{
			uint32_t bin_idx = std::min(SAH_BINS - 1u, uint32_t((refs[i].centroid[axis] - cmin) * scale));
			bins[bin_idx].count++;
			bins[bin_idx].bounds.expand(refs[i].bounds);
		}

		AABB left_bounds[SAH_BINS - 1];
		uint32_t left_counts[SAH_BINS - 1];
		AABB accum_box;
		uint32_t accum_count = 0;
		for (uint32_t b = 0; b < SAH_BINS - 1; b++)
		{
			accum_box.expand(bins[b].bounds);
			accum_count += bins[b].count;
			left_bounds[b] = accum_box;
			left_counts[b] = accum_count;
		}

		accum_box = AABB{};
		accum_count = 0;
		for (int b = int(SAH_BINS) - 2; b >= 0; b--)
		{
			accum_box.expand(bins[b + 1].bounds);
			accum_count += bins[b + 1].count;

			if (left_counts[b] == 0 || accum_count == 0)
				continue;

			float cost = float(left_counts[b]) * left_bounds[b].halfArea() + float(accum_count) * accum_box.halfArea();
			if (cost < best_cost)
			{
				best_cost = cost;
				best_axis = axis;
				best_split = uint32_t(b);
			}
		}
	}

	uint32_t mid = start + count / 2;
	if (best_axis != -1)
	{
		float cmin = centroid_bounds.min[best_axis];
		float cmax = centroid_bounds.max[best_axis];
		float split_pos = cmin + (cmax - cmin) * (float(best_split + 1) / float(SAH_BINS));
		auto it = std::partition(refs.begin() + start, refs.begin() + start + count, [&](const TriRef &r)
		{
			return r.centroid[best_axis] < split_pos;
		});
		mid = uint32_t(it - refs.begin());
		if (mid == start || mid == start + count)
			mid = start + count / 2;
	}

	uint32_t left_idx = uint32_t(nodes.size());
	nodes.emplace_back();
	nodes.emplace_back();

	nodes[node_idx].left_or_first = left_idx;
	nodes[node_idx].tri_count = 0;

	build_bvh_recursive(nodes, refs, left_idx, start, mid - start);
	build_bvh_recursive(nodes, refs, left_idx + 1, mid, start + count - mid);
}

#pragma pack(push, 1)
struct DDGICacheFileHeader
{
	uint32_t magic;
	uint32_t version;
	DDGIVolumeGPU volume;
	uint32_t irr_w, irr_h, irr_layers, irr_bpp;
	uint32_t dist_w, dist_h, dist_layers, dist_bpp;
	uint32_t meta_w, meta_h, meta_layers, meta_bpp;
};
#pragma pack(pop)
}

bool DDGIBaker::buildBVH(Scene *scene, const eastl::hash_map<entt::entity, uint32_t> &entity_material_bases)
{
	releaseBVH();
	if (!scene)
		return false;

	eastl::vector<BakeTriangle> raw_tris;
	auto view = scene->getEntitiesWith<TransformComponent, MeshRendererComponent>();
	for (auto entity_id : view)
	{
		const auto &transform = view.get<TransformComponent>(entity_id);
		if (!transform.isEnabled())
			continue;

		auto base_it = entity_material_bases.find(entity_id);
		if (base_it == entity_material_bases.end())
			continue;
		uint32_t material_base = base_it->second;

		auto &mesh_renderer = view.get<MeshRendererComponent>(entity_id);
		const glm::mat4 world = transform.getWorldTransform();
		const glm::mat3 normal_mat = glm::transpose(glm::inverse(glm::mat3(world)));

		for (size_t i = 0; i < mesh_renderer.meshes.size(); i++)
		{
			Engine::Mesh *mesh = mesh_renderer.meshes[i].getMesh();
			Model *model = mesh_renderer.meshes[i].getModel();
			if (!mesh || !model)
				continue;

			uint32_t mat_id = material_base + uint32_t(i);
			if (mesh->indexed.has_value())
			{
				const auto &verts = mesh->indexed->vertices;
				const auto &idxs = mesh->indexed->indices;
				for (size_t t = 0; t + 2 < idxs.size(); t += 3)
				{
					const auto &v0 = verts[idxs[t + 0]];
					const auto &v1 = verts[idxs[t + 1]];
					const auto &v2 = verts[idxs[t + 2]];
					push_transformed_triangle(
						raw_tris, world, normal_mat, mat_id,
						v0.pos, v0.normal, v0.uv,
						v1.pos, v1.normal, v1.uv,
						v2.pos, v2.normal, v2.uv);
				}
			} else if (mesh->useMeshlets())
			{
				const Engine::MeshletFileView *fv = model->getFileView(mesh->id);
				if (fv && fv->isValid())
					extract_meshlet_triangles(mesh, *fv, world, normal_mat, mat_id, raw_tris);
			}
		}
	}

	triangle_count = uint32_t(raw_tris.size());
	eastl::vector<BakeBVHNode> nodes;
	eastl::vector<BakeTriangle> ordered_tris;

	if (raw_tris.empty())
	{
		nodes.emplace_back();
		ordered_tris.emplace_back();
		node_count = 0;
	} else
	{
		eastl::vector<TriRef> refs(raw_tris.size());
		for (uint32_t i = 0; i < raw_tris.size(); i++)
		{
			TriRef &r = refs[i];
			r.tri_idx = i;
			r.bounds.expand(glm::vec3(raw_tris[i].v0_u0));
			r.bounds.expand(glm::vec3(raw_tris[i].v1_u1));
			r.bounds.expand(glm::vec3(raw_tris[i].v2_u2));
			r.centroid = (glm::vec3(raw_tris[i].v0_u0) + glm::vec3(raw_tris[i].v1_u1) + glm::vec3(raw_tris[i].v2_u2)) / 3.0f;
		}

		nodes.reserve(raw_tris.size() * 2);
		nodes.emplace_back();
		build_bvh_recursive(nodes, refs, 0, 0, uint32_t(refs.size()));
		node_count = uint32_t(nodes.size());

		ordered_tris.resize(raw_tris.size());
		for (size_t i = 0; i < refs.size(); i++)
			ordered_tris[i] = raw_tris[refs[i].tri_idx];
	}

	BufferDescription nodes_desc;
	nodes_desc.size = uint64_t(nodes.size()) * sizeof(BakeBVHNode);
	nodes_desc.stride = sizeof(BakeBVHNode);
	nodes_desc.usage_flags = BufferUsage::SHADER_RESOURCE;
	bvh_nodes_buffer = gDynamicRHI->createBuffer(nodes_desc, nodes.data());
	bvh_nodes_buffer->setDebugName("DDGI Bake BVH Nodes");

	BufferDescription tris_desc;
	tris_desc.size = uint64_t(ordered_tris.size()) * sizeof(BakeTriangle);
	tris_desc.stride = sizeof(BakeTriangle);
	tris_desc.usage_flags = BufferUsage::SHADER_RESOURCE;
	bvh_triangles_buffer = gDynamicRHI->createBuffer(tris_desc, ordered_tris.data());
	bvh_triangles_buffer->setDebugName("DDGI Bake BVH Triangles");

	CORE_INFO("[DDGIBaker] Built BVH: {} triangles, {} nodes", triangle_count, node_count);
	return true;
}

void DDGIBaker::releaseBVH()
{
	bvh_nodes_buffer = nullptr;
	bvh_triangles_buffer = nullptr;
	node_count = 0;
	triangle_count = 0;
}

bool DDGIBaker::saveCache(const eastl::string &path, const DDGIStaticCacheData &data)
{
	std::filesystem::path fs_path(path.c_str());
	if (fs_path.has_parent_path())
		std::filesystem::create_directories(fs_path.parent_path());

	std::ofstream file(fs_path, std::ios::binary | std::ios::trunc);
	if (!file.is_open())
	{
		CORE_ERROR("[DDGIBaker] Failed to open '{}' for writing", path.c_str());
		return false;
	}

	DDGICacheFileHeader header{};
	header.magic = DDGI_CACHE_MAGIC;
	header.version = DDGI_CACHE_VERSION;
	header.volume = data.volume;
	header.irr_w = data.irradiance.width;
	header.irr_h = data.irradiance.height;
	header.irr_layers = data.irradiance.array_layers;
	header.irr_bpp = data.irradiance.bytes_per_pixel;
	header.dist_w = data.distance.width;
	header.dist_h = data.distance.height;
	header.dist_layers = data.distance.array_layers;
	header.dist_bpp = data.distance.bytes_per_pixel;
	header.meta_w = data.metadata.width;
	header.meta_h = data.metadata.height;
	header.meta_layers = data.metadata.array_layers;
	header.meta_bpp = data.metadata.bytes_per_pixel;

	file.write(reinterpret_cast<const char *>(&header), sizeof(header));
	file.write(reinterpret_cast<const char *>(data.irradiance.pixels.data()), data.irradiance.pixels.size());
	file.write(reinterpret_cast<const char *>(data.distance.pixels.data()), data.distance.pixels.size());
	file.write(reinterpret_cast<const char *>(data.metadata.pixels.data()), data.metadata.pixels.size());
	file.flush();
	CORE_INFO("[DDGIBaker] Saved DDGI static cache to '{}' ({} bytes)", path.c_str(), size_t(file.tellp()));
	return file.good();
}

bool DDGIBaker::loadCache(const eastl::string &path, DDGIStaticCacheData &out_data)
{
	std::ifstream file(path.c_str(), std::ios::binary);
	if (!file.is_open())
		return false;

	DDGICacheFileHeader header{};
	file.read(reinterpret_cast<char *>(&header), sizeof(header));
	if (!file.good() || header.magic != DDGI_CACHE_MAGIC || header.version != DDGI_CACHE_VERSION)
	{
		CORE_ERROR("[DDGIBaker] Invalid DDGI cache header in '{}'", path.c_str());
		return false;
	}

	out_data.volume = header.volume;
	auto read_atlas = [&](DDGICacheAtlasData &atlas, uint32_t w, uint32_t h, uint32_t layers, uint32_t bpp) -> bool
	{
		atlas.width = w;
		atlas.height = h;
		atlas.array_layers = layers;
		atlas.bytes_per_pixel = bpp;
		size_t total = size_t(w) * h * layers * bpp;
		atlas.pixels.resize(total);
		file.read(reinterpret_cast<char *>(atlas.pixels.data()), total);
		return file.good();
	};

	if (!read_atlas(out_data.irradiance, header.irr_w, header.irr_h, header.irr_layers, header.irr_bpp) ||
		!read_atlas(out_data.distance, header.dist_w, header.dist_h, header.dist_layers, header.dist_bpp) ||
		!read_atlas(out_data.metadata, header.meta_w, header.meta_h, header.meta_layers, header.meta_bpp))
	{
		CORE_ERROR("[DDGIBaker] Truncated DDGI cache payload in '{}'", path.c_str());
		return false;
	}

	CORE_INFO("[DDGIBaker] Loaded DDGI static cache '{}' ({}x{}x{} probes, {} cascades)",
		path.c_str(), out_data.volume.size.x, out_data.volume.size.y, out_data.volume.size.z, out_data.volume.cascades_count);
	return true;
}
