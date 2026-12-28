#include "pch.h"
#include "DDGIRenderer.h"
#include "Rendering/Model.h"
#include "Rendering/GlobalBufferCache.h"
#include "Rendering/GlobalPipeline.h"
#include "Utils/Math.h"
#include "Core/Variables.h"
#include "Rendering/UploadManager.h"
#include "FrameGraph/FrameGraphData.h"
#include <algorithm>
#include <cstring>

static uint32_t cascades_count = 4;

// 12x12 pixels for one probe (should be enough, AC shadows uses this)
static int distance_probe_texels = 10;

// 8x8 pixels for one probe
static int irradiance_probe_texels = 6;

// TODO: snowdrop also stores less blurred version of irradiance (aka light cache) and uses it on ray miss when tracing
static int radiance_probe_texels = 14;

struct ProbePassConstants
{
	uint32_t output_atlas_tex_id;
	uint32_t ray_data_buffer_id;
	uint32_t probes_to_update_buffer_id;
	uint32_t probes_to_update_count;
};

static uint64_t align_up_u64(uint64_t value, uint64_t alignment)
{
	return (value + alignment - 1ull) & ~(alignment - 1ull);
}

static uint32_t format_bytes_per_pixel(Format fmt)
{
	switch (fmt)
	{
		case Format::R16G16_SFLOAT: return 4;
		case Format::R16G16B16A16_SFLOAT: return 8;
		default: return 8;
	}
}

DDGIRenderer::DDGIRenderer()
{
	volume.rays_per_probe = 20 * 20;
	volume.cascades_count = cascades_count;

	auto model = AssetManager::getModelAsset("assets/models/primitives/icosphere_3.fbx");
	sphere_mesh = model->getRootNode()->children[0]->primitives[0].mesh;

	visualize_vertex_shader = gDynamicRHI->createShader(L"shaders/ddgi/ddgi_visualize.hlsl", ShaderType::VERTEX);
	visualize_fragment_shader = gDynamicRHI->createShader(L"shaders/ddgi/ddgi_visualize.hlsl", ShaderType::FRAGMENT);
}

bool DDGIRenderer::startBake(Scene *scene, const eastl::hash_map<entt::entity, uint32_t> &entity_material_bases, const eastl::string &cache_path)
{
	if (!scene)
		return false;

	if (!baker.buildBVH(scene, entity_material_bases))
		return false;

	DDGISettings &ddgi = GFXOPTIONS(ddgi);
	ddgi.enabled = true;
	ddgi.mode = DDGI_MODE_STATIC_CACHE;

	active_cache_path = cache_path;
	is_baking = true;
	bake_reset_metadata = true;
	pending_readback = false;
	pending_upload = false;
	cache_loaded = false;
	current_bounce = 0;
	total_bounces = std::max(1, ddgi.bake_bounces);
	next_probe_index = 0;
	CORE_INFO("[DDGIRenderer] Started static DDGI bake -> '{}' ({} bounces)", active_cache_path.c_str(), total_bounces);
	return true;
}

bool DDGIRenderer::loadCache(const eastl::string &cache_path)
{
	DDGIStaticCacheData data;
	if (!DDGIBaker::loadCache(cache_path, data))
		return false;

	loaded_cache = std::move(data);
	active_cache_path = cache_path;
	cache_loaded = true;
	pending_upload = true;

	DDGISettings &ddgi = GFXOPTIONS(ddgi);
	ddgi.origin = loaded_cache.volume.origin;
	ddgi.size = glm::ivec3(loaded_cache.volume.size);
	ddgi.spacing = loaded_cache.volume.spacing;
	ddgi.use_relocation = loaded_cache.volume.use_relocation > 0.5f;
	ddgi.use_classification = loaded_cache.volume.use_classification > 0.5f;
	ddgi.mode = DDGI_MODE_STATIC_CACHE;
	return true;
}

void DDGIRenderer::clearCache()
{
	is_baking = false;
	bake_reset_metadata = false;
	pending_readback = false;
	pending_upload = false;
	cache_loaded = false;
	current_bounce = 0;
	next_probe_index = 0;
	readback_state = {};
	upload_staging_buffer = nullptr;
	loaded_cache = {};
	baker.releaseBVH();
}

float DDGIRenderer::getBakeProgress() const
{
	if (!is_baking && !pending_readback)
		return cache_loaded ? 1.0f : 0.0f;
	if (pending_readback)
		return 1.0f;

	uint32_t total_probes = std::max(1u, volume.getProbesCount());
	uint32_t total_work = total_probes * std::max(1u, total_bounces);
	uint32_t done_work = current_bounce * total_probes + next_probe_index;
	return std::clamp(float(done_work) / float(total_work), 0.0f, 1.0f);
}

void DDGIRenderer::finalize_readback()
{
	gDynamicRHI->waitGPU();

	void *mapped = nullptr;
	readback_state.buffer->map(&mapped);
	const uint8_t *src_bytes = static_cast<const uint8_t *>(mapped);

	DDGIStaticCacheData data;
	data.volume = readback_state.volume;

	auto extract_atlas = [&](DDGICacheAtlasData &out_atlas, uint32_t w, uint32_t h, uint32_t layers, uint32_t bpp, const eastl::vector<SliceReadbackInfo> &slices)
	{
		out_atlas.width = w;
		out_atlas.height = h;
		out_atlas.array_layers = layers;
		out_atlas.bytes_per_pixel = bpp;
		uint32_t tight_row = w * bpp;
		out_atlas.pixels.resize(size_t(tight_row) * h * layers);
		for (uint32_t s = 0; s < layers; s++)
		{
			const uint8_t *slice_src = src_bytes + slices[s].offset;
			uint8_t *slice_dst = out_atlas.pixels.data() + size_t(s) * tight_row * h;
			for (uint32_t y = 0; y < h; y++)
			{
				memcpy(slice_dst + size_t(y) * tight_row, slice_src + size_t(y) * slices[s].row_pitch, tight_row);
			}
		}
	};

	extract_atlas(data.irradiance, readback_state.irr_w, readback_state.irr_h, readback_state.irr_layers, readback_state.irr_bpp, readback_state.irr_slices);
	extract_atlas(data.distance, readback_state.dist_w, readback_state.dist_h, readback_state.dist_layers, readback_state.dist_bpp, readback_state.dist_slices);
	extract_atlas(data.metadata, readback_state.meta_w, readback_state.meta_h, readback_state.meta_layers, readback_state.meta_bpp, readback_state.meta_slices);

	readback_state.buffer->unmap();

	if (!active_cache_path.empty())
		DDGIBaker::saveCache(active_cache_path, data);

	loaded_cache = std::move(data);
	cache_loaded = true;
	pending_readback = false;
	readback_state = {};
	baker.releaseBVH();
	CORE_INFO("[DDGIRenderer] Static DDGI bake complete.");
}

void DDGIRenderer::update()
{
	if (pending_readback)
		finalize_readback();

	const DDGISettings &ddgi = GFXOPTIONS(ddgi);
	volume.origin = ddgi.origin;
	volume.size = glm::ivec4(ddgi.size, ddgi.size.x * ddgi.size.y * ddgi.size.z);
	volume.spacing = ddgi.spacing;
	volume.use_relocation = ddgi.use_relocation ? 1.0f : 0.0f;
	volume.use_classification = ddgi.use_classification ? 1.0f : 0.0f;

	glm::vec3 center = volume.origin;
	for (int i = 0; i < (int)volume.cascades_count; i++)
	{
		volume.cascades[i].spacing = glm::vec4(volume.spacing * float(1 << i), 0.0f);

		glm::vec3 volume_size = (glm::vec3(volume.size) - 1.0f) * glm::vec3(volume.cascades[i].spacing);
		volume.cascades[i].min = glm::vec4(center - volume_size / 2.0f, 0.0f);
	}

	update_probes();
}

void DDGIRenderer::addPasses(FrameGraph & fg, Ref<RayTracingScene> rt_scene)
{
	const DDGISettings &ddgi = GFXOPTIONS(ddgi);

	addPreparePass(fg);

	if (pending_upload)
		addUploadCachePass(fg);

	if (is_baking)
	{
		if (!probes_to_update.empty())
		{
			addBakeTracePass(fg);
			addUpdatePass(fg);

			if (ddgi.use_relocation)
				addRelocationPass(fg);
			if (ddgi.use_classification)
				addClassificationPass(fg);

			next_probe_index += uint32_t(probes_to_update.size());
			if (next_probe_index >= volume.getProbesCount())
			{
				next_probe_index = 0;
				current_bounce++;
				if (current_bounce >= total_bounces)
				{
					is_baking = false;
					addBakeReadbackPass(fg);
				}
			}
		}
		return;
	}

	if (ddgi.mode == DDGI_MODE_STATIC_CACHE || !engine_ray_tracing)
		return;

	if (probes_to_update.empty())
		return;

	addTraceRaysPass(fg, rt_scene);
	addUpdatePass(fg);

	if (ddgi.use_relocation)
		addRelocationPass(fg);
	if (ddgi.use_classification)
		addClassificationPass(fg);
}

void DDGIRenderer::readAtlases(RenderPassBuilder &builder)
{
	builder.readTexture(GFXRID(DDGIDistance));
	builder.readTexture(GFXRID(DDGIIrradiance));
	builder.readTexture(GFXRID(DDGIMetadata));
	builder.readTexture(GFXRID(DDGIMeanRadiance));
}

void DDGIRenderer::setAtlasConstants(const RenderPassResources &resources)
{
	struct
	{
		uint32_t distance_atlas_tex_id;
		uint32_t irradiance_atlas_tex_id;
		uint32_t metadata_atlas_tex_id;
		uint32_t mean_radiance_tex_id;
	} constants;
	constants.distance_atlas_tex_id = resources.getReadTexture(GFXRID(DDGIDistance));
	constants.irradiance_atlas_tex_id = resources.getReadTexture(GFXRID(DDGIIrradiance));
	constants.metadata_atlas_tex_id = resources.getReadTexture(GFXRID(DDGIMetadata));
	constants.mean_radiance_tex_id = resources.getReadTexture(GFXRID(DDGIMeanRadiance));
	gDynamicRHI->setConstantBufferData(2, &constants, sizeof(constants));
}

void DDGIRenderer::addVisualizePass(FrameGraph &fg)
{
	fg.addCallbackPass("DDGI Visualize Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeTexture(GFXRID(FinalTexture));
		builder.writeTexture(GFXRID(DebugDepth));
		readAtlases(builder);
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		auto final = resources.getTexture(GFXRID(FinalTexture));
		auto depth = resources.getTexture(GFXRID(DebugDepth));

		cmd_list->setRenderTargets({final}, depth, 0, 0, false);

		gGlobalPipeline->setupGraphicsPipeline(cmd_list, visualize_vertex_shader, visualize_fragment_shader, Engine::Vertex::GetVertexInputsDescription());
		gGlobalPipeline->setDepthWrite(true);
		gGlobalPipeline->setDepthFunc(CompareFunc::GREATER_EQUAL);
		gGlobalPipeline->flushAndBind(cmd_list);

		gDynamicRHI->setConstantBufferData(1, render_ddgi_visualize_mode.getPtr(), sizeof(int));
		setAtlasConstants(resources);

		cmd_list->setVertexBuffer(sphere_mesh->indexed->vertex_buffer, 0, sizeof(Engine::Vertex));
		cmd_list->setIndexBuffer(GlobalBufferCache::getGlobalIndexBuffer(), 0, IndexFormat::UINT32);
		cmd_list->drawIndexedInstanced(sphere_mesh->indexed->indices.size(), volume.getProbesCount(), sphere_mesh->indexed->first_index, 0, 0);

		cmd_list->resetRenderTargets();
	});
}

void DDGIRenderer::update_probes()
{
	probes_to_update.clear();

	if (is_baking)
	{
		uint32_t total = volume.getProbesCount();
		uint32_t batch = std::min(uint32_t(std::max(1, GFXOPTIONS(ddgi).bake_probes_per_frame)), total - std::min(next_probe_index, total));
		for (uint32_t i = 0; i < batch; i++)
			probes_to_update.push_back(next_probe_index + i);
		return;
	}

	if (GFXOPTIONS(ddgi).mode == DDGI_MODE_STATIC_CACHE || !engine_ray_tracing)
		return;

	bool update_all = false;
	if (update_all)
	{
		for (int i = 0; i < volume.getProbesCount(); i++)
			probes_to_update.push_back(i);
	} else
	{
		uint32_t budget_per_cascade = GFXOPTIONS(ddgi).probes_per_frame / volume.cascades_count;

		for (int c = 0; c < volume.cascades_count; c++)
		{
			uint32_t cascade_offset = c * volume.size.w;

			uint32_t cascade_budget = std::min((uint32_t)volume.size.w, budget_per_cascade);

			for (int p = 0; p < cascade_budget; p++)
				probes_to_update.push_back((p + cascades_update[c].last_local_index) % volume.size.w + cascade_offset);
			cascades_update[c].last_local_index = (cascade_budget + cascades_update[c].last_local_index) % volume.size.w;
		}
	}
	ENGINE_ASSERT(probes_to_update.empty() || Math::isPowerOfTwo(probes_to_update.size()));
}

void DDGIRenderer::addPreparePass(FrameGraph &fg)
{
	const DDGISettings &ddgi = GFXOPTIONS(ddgi);
	bool reset_relocation = (ddgi.use_relocation != last_use_relocation) || bake_reset_metadata;
	bool reset_classification = (ddgi.use_classification != last_use_classification) || bake_reset_metadata;
	last_use_relocation = ddgi.use_relocation;
	last_use_classification = ddgi.use_classification;
	bake_reset_metadata = false;

	fg.addCallbackPass("DDGI Prepare Pass",
	[&](RenderPassBuilder &builder)
	{
		int border_size = 1;
		int layers = volume.size.y;

		TextureDescription distance_desc;
		distance_desc.width = (distance_probe_texels + border_size * 2) * volume.size.x * layers;
		distance_desc.height = (distance_probe_texels + border_size * 2) * volume.size.z;
		distance_desc.array_layers = cascades_count;
		distance_desc.format = Format::R16G16_SFLOAT;
		distance_desc.usage_flags = TextureUsage::UNORDERED_ACCESS;

		TextureDescription irradiance_desc;
		irradiance_desc.width = (irradiance_probe_texels + border_size * 2) * volume.size.x * layers;
		irradiance_desc.height = (irradiance_probe_texels + border_size * 2) * volume.size.z;
		irradiance_desc.array_layers = cascades_count;
		irradiance_desc.format = Format::R16G16B16A16_SFLOAT;
		irradiance_desc.usage_flags = TextureUsage::UNORDERED_ACCESS;

		TextureDescription metadata_desc;
		metadata_desc.width = volume.size.x * layers;
		metadata_desc.height = volume.size.z * 2; // Rows: current offset + state, candidate offset + lighting scale
		metadata_desc.array_layers = cascades_count;
		metadata_desc.format = Format::R16G16B16A16_SFLOAT;
		metadata_desc.usage_flags = TextureUsage::UNORDERED_ACCESS;

		TextureDescription mean_radiance_desc;
		mean_radiance_desc.dimension = TextureDimension::TEXTURE_3D;
		mean_radiance_desc.width = volume.size.x;
		mean_radiance_desc.height = volume.size.y * cascades_count;
		mean_radiance_desc.depth = volume.size.z;
		mean_radiance_desc.format = Format::R32G32B32A32_SFLOAT;
		mean_radiance_desc.usage_flags = TextureUsage::UNORDERED_ACCESS;

		builder.createPersistentTexture(GFXRID(DDGIDistance), distance_desc);
		builder.createPersistentTexture(GFXRID(DDGIIrradiance), irradiance_desc);
		builder.createPersistentTexture(GFXRID(DDGIMetadata), metadata_desc);
		builder.createPersistentTexture(GFXRID(DDGIMeanRadiance), mean_radiance_desc);

		if (!probes_to_update.empty())
		{
			builder.createBuffer(GFXRID(DDGIProbesToUpdate), sizeof(uint32_t), probes_to_update.size(), BufferUsage::SHADER_RESOURCE);
			builder.writeCopyBuffer(GFXRID(DDGIProbesToUpdate));
		}

		if (reset_relocation || reset_classification)
			builder.writeUAVTexture(GFXRID(DDGIMetadata));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		if (reset_relocation || reset_classification)
		{
			gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_prepare.hlsl", ShaderType::COMPUTE, "CS_ResetMetadata"));
			gGlobalPipeline->flushAndBind(cmd_list);

			struct
			{
				uint32_t metadata_atlas_tex_id;
				uint32_t reset_relocation;
				uint32_t reset_classification;
			} constants;
			constants.metadata_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIMetadata));
			constants.reset_relocation = reset_relocation ? 1u : 0u;
			constants.reset_classification = reset_classification ? 1u : 0u;
			gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));

			cmd_list->dispatch(Math::divideRoundUp(volume.getProbesCount(), 32), 1, 1);
		}

		if (probes_to_update.empty())
			return;

		uint32_t size = uint32_t(probes_to_update.size() * sizeof(uint32_t));
		UploadManager::StagedRange staged = gUploadManager->stage(size);
		memcpy(staged.data, probes_to_update.data(), size);
		cmd_list->copyBuffer(staged.buffer, resources.getBuffer(GFXRID(DDGIProbesToUpdate)), staged.offset, 0, size);
	});
}

void DDGIRenderer::addUploadCachePass(FrameGraph &fg)
{
	pending_upload = false;
	fg.addCallbackPass("DDGI Upload Cache Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeCopyTexture(GFXRID(DDGIDistance));
		builder.writeCopyTexture(GFXRID(DDGIIrradiance));
		builder.writeCopyTexture(GFXRID(DDGIMetadata));
	},
	[this](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		RHITexture *irr_tex = resources.getTexture(GFXRID(DDGIIrradiance));
		RHITexture *dist_tex = resources.getTexture(GFXRID(DDGIDistance));
		RHITexture *meta_tex = resources.getTexture(GFXRID(DDGIMetadata));

		struct UploadItem
		{
			RHITexture *tex;
			const DDGICacheAtlasData *atlas;
			uint32_t row_pitch;
			eastl::vector<uint64_t> slice_offsets;
		};

		UploadItem items[3] = {
			{irr_tex, &loaded_cache.irradiance, irr_tex->getBufferRowPitch(), {}},
			{dist_tex, &loaded_cache.distance, dist_tex->getBufferRowPitch(), {}},
			{meta_tex, &loaded_cache.metadata, meta_tex->getBufferRowPitch(), {}}
		};

		uint64_t total_bytes = 0;
		for (auto &item : items)
		{
			if (item.tex->getWidth() != item.atlas->width ||
				item.tex->getHeight() != item.atlas->height ||
				item.tex->getArrayLayers() != item.atlas->array_layers)
			{
				CORE_ERROR("[DDGIRenderer] Cached atlas dimension mismatch ({}x{}x{} vs {}x{}x{})",
					item.atlas->width, item.atlas->height, item.atlas->array_layers,
					item.tex->getWidth(), item.tex->getHeight(), item.tex->getArrayLayers());
				return;
			}
			item.slice_offsets.resize(item.atlas->array_layers);
			for (uint32_t s = 0; s < item.atlas->array_layers; s++)
			{
				total_bytes = align_up_u64(total_bytes, 512ull);
				item.slice_offsets[s] = total_bytes;
				total_bytes += uint64_t(item.row_pitch) * item.atlas->height;
			}
		}

		BufferDescription buf_desc;
		buf_desc.size = std::max<uint64_t>(total_bytes, 512ull);
		buf_desc.memory = BufferMemory::UPLOAD;
		buf_desc.usage_flags = BufferUsage::NONE;
		upload_staging_buffer = gDynamicRHI->createBuffer(buf_desc);
		upload_staging_buffer->setDebugName("DDGI Cache Upload Staging");

		void *mapped = nullptr;
		upload_staging_buffer->map(&mapped);
		uint8_t *dst_base = static_cast<uint8_t *>(mapped);

		for (const auto &item : items)
		{
			uint32_t tight_row = item.atlas->width * item.atlas->bytes_per_pixel;
			for (uint32_t s = 0; s < item.atlas->array_layers; s++)
			{
				const uint8_t *src_slice = item.atlas->pixels.data() + size_t(s) * tight_row * item.atlas->height;
				uint8_t *dst_slice = dst_base + item.slice_offsets[s];
				for (uint32_t y = 0; y < item.atlas->height; y++)
				{
					memcpy(dst_slice + size_t(y) * item.row_pitch, src_slice + size_t(y) * tight_row, tight_row);
				}
			}
		}
		upload_staging_buffer->unmap();

		for (const auto &item : items)
		{
			for (uint32_t s = 0; s < item.atlas->array_layers; s++)
			{
				cmd_list->copyBufferToTextureSlice(upload_staging_buffer, item.slice_offsets[s], item.tex, 0, s);
			}
		}
		CORE_INFO("[DDGIRenderer] Uploaded cached DDGI atlases to GPU ({} bytes staged)", total_bytes);
	});
}

void DDGIRenderer::addTraceRaysPass(FrameGraph &fg, Ref<RayTracingScene> rt_scene)
{
	fg.addCallbackPass("DDGI Trace Rays Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.createBuffer(GFXRID(DDGIRayData), sizeof(glm::vec4), volume.rays_per_probe * probes_to_update.size(), BufferUsage::SHADER_RESOURCE | BufferUsage::UNORDERED_ACCESS);
		builder.writeBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
		readAtlases(builder);
		builder.readTexture(GFXRID(Sky));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_trace_rays.hlsl", ShaderType::COMPUTE, "CS_TraceRays"));
		gGlobalPipeline->flushAndBind(cmd_list);

		struct Constants
		{
			uint32_t output_buffer_id;
			uint32_t environment_tex_id;
			uint32_t probes_to_update_buffer_id;
		} constants;
		constants.output_buffer_id = resources.getReadWriteBuffer(GFXRID(DDGIRayData));
		constants.environment_tex_id = GFXOPTIONS(sky).enabled ? resources.getReadTexture(GFXRID(Sky)) : 0;
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));
		setAtlasConstants(resources);

		cmd_list->dispatch(Math::divideRoundUp(volume.rays_per_probe, 64), probes_to_update.size(), 1);
	});
}

void DDGIRenderer::addBakeTracePass(FrameGraph &fg)
{
	uint32_t bounce = current_bounce;
	uint32_t probe_batch_count = uint32_t(probes_to_update.size());
	RHIBufferRef nodes_buf = baker.getNodesBuffer();
	RHIBufferRef tris_buf = baker.getTrianglesBuffer();
	uint32_t node_count = baker.getNodeCount();

	fg.addCallbackPass("DDGI Bake Trace Rays Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.createBuffer(GFXRID(DDGIRayData), sizeof(glm::vec4), volume.rays_per_probe * probe_batch_count, BufferUsage::SHADER_RESOURCE | BufferUsage::UNORDERED_ACCESS);
		builder.writeBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
		readAtlases(builder);
		builder.readTexture(GFXRID(Sky));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_bake_trace.hlsl", ShaderType::COMPUTE, "CS_BakeTraceRays"));
		gGlobalPipeline->flushAndBind(cmd_list);

		struct Constants
		{
			uint32_t output_buffer_id;
			uint32_t environment_tex_id;
			uint32_t probes_to_update_buffer_id;
			uint32_t bvh_nodes_buffer_id;
			uint32_t bvh_triangles_buffer_id;
			uint32_t bvh_node_count;
			uint32_t bake_bounce;
		} constants = {};
		constants.output_buffer_id = resources.getReadWriteBuffer(GFXRID(DDGIRayData));
		constants.environment_tex_id = GFXOPTIONS(sky).enabled ? resources.getReadTexture(GFXRID(Sky)) : 0;
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		constants.bvh_nodes_buffer_id = nodes_buf ? nodes_buf->getShaderResourceView()->getBindlessIndex() : 0;
		constants.bvh_triangles_buffer_id = tris_buf ? tris_buf->getShaderResourceView()->getBindlessIndex() : 0;
		constants.bvh_node_count = node_count;
		constants.bake_bounce = bounce;
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));
		setAtlasConstants(resources);

		cmd_list->dispatch(Math::divideRoundUp(volume.rays_per_probe, 64), probe_batch_count, 1);
	});
}

void DDGIRenderer::addUpdatePass(FrameGraph & fg)
{
	fg.addCallbackPass("DDGI Update Irradiances Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeUAVTexture(GFXRID(DDGIIrradiance));
		builder.writeUAVTexture(GFXRID(DDGIMetadata));
		builder.writeUAVTexture(GFXRID(DDGIMeanRadiance));
		builder.readBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_update_probe.hlsl", ShaderType::COMPUTE, "CSMain", {{"NUM_TEXELS", "8"}, {"IRRADIANCE", "1"}}));
		gGlobalPipeline->flushAndBind(cmd_list);

		struct
		{
			uint32_t output_atlas_tex_id;
			uint32_t ray_data_buffer_id;
			uint32_t probes_to_update_buffer_id;
			uint32_t metadata_atlas_tex_id;
			uint32_t mean_radiance_tex_id;
		} constants;
		constants.output_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIIrradiance));
		constants.ray_data_buffer_id = resources.getReadBuffer(GFXRID(DDGIRayData));
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		constants.metadata_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIMetadata));
		constants.mean_radiance_tex_id = resources.getReadWriteTexture(GFXRID(DDGIMeanRadiance));
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));

		cmd_list->dispatch(probes_to_update.size(), 1, 1);
	});

	fg.addCallbackPass("DDGI Update Distances Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeUAVTexture(GFXRID(DDGIDistance));
		builder.readBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_update_probe.hlsl", ShaderType::COMPUTE, "CSMain", {{"NUM_TEXELS", "12"}}));
		gGlobalPipeline->flushAndBind(cmd_list);

		ProbePassConstants constants;
		constants.output_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIDistance));
		constants.ray_data_buffer_id = resources.getReadBuffer(GFXRID(DDGIRayData));
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		constants.probes_to_update_count = probes_to_update.size();
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));

		cmd_list->dispatch(probes_to_update.size(), 1, 1);
	});
}

void DDGIRenderer::addRelocationPass(FrameGraph & fg)
{
	fg.addCallbackPass("DDGI Relocation Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeUAVTexture(GFXRID(DDGIMetadata));
		builder.readBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_relocation.hlsl", ShaderType::COMPUTE, "CS_Relocate"));
		gGlobalPipeline->flushAndBind(cmd_list);

		ProbePassConstants constants;
		constants.output_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIMetadata));
		constants.ray_data_buffer_id = resources.getReadBuffer(GFXRID(DDGIRayData));
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		constants.probes_to_update_count = probes_to_update.size();
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));

		cmd_list->dispatch(Math::divideRoundUp(probes_to_update.size(), 32), 1, 1);
	});
}

void DDGIRenderer::addClassificationPass(FrameGraph &fg)
{
	fg.addCallbackPass("DDGI Classification Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.writeUAVTexture(GFXRID(DDGIMetadata));
		builder.readBuffer(GFXRID(DDGIRayData));
		builder.readBuffer(GFXRID(DDGIProbesToUpdate));
	},
	[=](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		gGlobalPipeline->setupComputePipeline(gDynamicRHI->createShader(L"shaders/ddgi/ddgi_classification.hlsl", ShaderType::COMPUTE, "CS_Classification"));
		gGlobalPipeline->flushAndBind(cmd_list);

		ProbePassConstants constants;
		constants.output_atlas_tex_id = resources.getReadWriteTexture(GFXRID(DDGIMetadata));
		constants.ray_data_buffer_id = resources.getReadBuffer(GFXRID(DDGIRayData));
		constants.probes_to_update_buffer_id = resources.getReadBuffer(GFXRID(DDGIProbesToUpdate));
		constants.probes_to_update_count = probes_to_update.size();
		gDynamicRHI->setConstantBufferData(1, &constants, sizeof(constants));

		cmd_list->dispatch(Math::divideRoundUp(probes_to_update.size(), 32), 1, 1);
	});
}

void DDGIRenderer::addBakeReadbackPass(FrameGraph &fg)
{
	pending_readback = true;
	readback_state = {};
	readback_state.volume = volume;

	fg.addCallbackPass("DDGI Bake Readback Pass",
	[&](RenderPassBuilder &builder)
	{
		builder.readCopyTexture(GFXRID(DDGIIrradiance));
		builder.readCopyTexture(GFXRID(DDGIDistance));
		builder.readCopyTexture(GFXRID(DDGIMetadata));
		builder.setSideEffect(true);
	},
	[this](const RenderPassResources &resources, RHICommandList *cmd_list)
	{
		RHITexture *irr_tex = resources.getTexture(GFXRID(DDGIIrradiance));
		RHITexture *dist_tex = resources.getTexture(GFXRID(DDGIDistance));
		RHITexture *meta_tex = resources.getTexture(GFXRID(DDGIMetadata));

		readback_state.irr_w = irr_tex->getWidth();
		readback_state.irr_h = irr_tex->getHeight();
		readback_state.irr_layers = irr_tex->getArrayLayers();
		readback_state.irr_bpp = format_bytes_per_pixel(irr_tex->getFormat());

		readback_state.dist_w = dist_tex->getWidth();
		readback_state.dist_h = dist_tex->getHeight();
		readback_state.dist_layers = dist_tex->getArrayLayers();
		readback_state.dist_bpp = format_bytes_per_pixel(dist_tex->getFormat());

		readback_state.meta_w = meta_tex->getWidth();
		readback_state.meta_h = meta_tex->getHeight();
		readback_state.meta_layers = meta_tex->getArrayLayers();
		readback_state.meta_bpp = format_bytes_per_pixel(meta_tex->getFormat());

		uint64_t total_bytes = 0;
		auto plan_slices = [&](RHITexture *tex, eastl::vector<SliceReadbackInfo> &out_slices)
		{
			uint32_t pitch = tex->getBufferRowPitch();
			uint32_t h = tex->getHeight();
			uint32_t layers = tex->getArrayLayers();
			out_slices.resize(layers);
			for (uint32_t s = 0; s < layers; s++)
			{
				total_bytes = align_up_u64(total_bytes, 512ull);
				out_slices[s].offset = total_bytes;
				out_slices[s].row_pitch = pitch;
				total_bytes += uint64_t(pitch) * h;
			}
		};

		plan_slices(irr_tex, readback_state.irr_slices);
		plan_slices(dist_tex, readback_state.dist_slices);
		plan_slices(meta_tex, readback_state.meta_slices);

		BufferDescription buf_desc;
		buf_desc.size = std::max<uint64_t>(total_bytes, 512ull);
		buf_desc.memory = BufferMemory::READBACK;
		buf_desc.usage_flags = BufferUsage::NONE;
		readback_state.buffer = gDynamicRHI->createBuffer(buf_desc);
		readback_state.buffer->setDebugName("DDGI Bake Readback");

		for (uint32_t s = 0; s < readback_state.irr_layers; s++)
			cmd_list->copyTextureSliceToBuffer(irr_tex, 0, s, readback_state.buffer, readback_state.irr_slices[s].offset);
		for (uint32_t s = 0; s < readback_state.dist_layers; s++)
			cmd_list->copyTextureSliceToBuffer(dist_tex, 0, s, readback_state.buffer, readback_state.dist_slices[s].offset);
		for (uint32_t s = 0; s < readback_state.meta_layers; s++)
			cmd_list->copyTextureSliceToBuffer(meta_tex, 0, s, readback_state.buffer, readback_state.meta_slices[s].offset);
	});
}
