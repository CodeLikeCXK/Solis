#pragma once
#include "FrameGraph/FrameGraph.h"
#include "RHI/RayTracing/RayTracingScene.h"
#include "Rendering/Mesh.h"
#include "Rendering/ShaderStructs.h"
#include "Renderers/DDGIBaker.h"

class Scene;

class DDGIRenderer
{
public:
	DDGIRenderer();

	void update();
	void addPasses(FrameGraph &fg, Ref<RayTracingScene> rt_scene);
	void addVisualizePass(FrameGraph &fg);

	bool startBake(Scene *scene, const eastl::hash_map<entt::entity, uint32_t> &entity_material_bases, const eastl::string &cache_path);
	bool loadCache(const eastl::string &cache_path);
	void clearCache();

	bool isBaking() const { return is_baking || pending_readback; }
	bool isCacheLoaded() const { return cache_loaded; }
	float getBakeProgress() const;
	uint32_t getCurrentBounce() const { return current_bounce; }
	uint32_t getTotalBounces() const { return total_bounces; }
	const eastl::string &getActiveCachePath() const { return active_cache_path; }
	const DDGIBaker &getBaker() const { return baker; }

	static void readAtlases(RenderPassBuilder &builder);
	static void setAtlasConstants(const RenderPassResources &resources);

	const DDGIVolumeGPU &getVolume() const { return volume; }
private:
	void update_probes();
	void finalize_readback();

	void addPreparePass(FrameGraph &fg);
	void addUploadCachePass(FrameGraph &fg);
	void addTraceRaysPass(FrameGraph &fg, Ref<RayTracingScene> rt_scene);
	void addBakeTracePass(FrameGraph &fg);
	void addUpdatePass(FrameGraph &fg);
	void addRelocationPass(FrameGraph &fg);
	void addClassificationPass(FrameGraph &fg);
	void addBakeReadbackPass(FrameGraph &fg);

	DDGIVolumeGPU volume{};
	bool last_use_relocation = false;
	bool last_use_classification = false;

	eastl::vector<uint32_t> probes_to_update;

	struct CascadeUpdateData
	{
		uint32_t last_local_index = 0;
	};
	eastl::vector<CascadeUpdateData> cascades_update {5};

	Engine::Mesh *sphere_mesh;
	RHIShaderRef visualize_vertex_shader;
	RHIShaderRef visualize_fragment_shader;

	// Static DDGI Bake & Cache
	DDGIBaker baker;
	bool is_baking = false;
	bool bake_reset_metadata = false;
	bool pending_readback = false;
	bool pending_upload = false;
	bool cache_loaded = false;
	uint32_t current_bounce = 0;
	uint32_t total_bounces = 2;
	uint32_t next_probe_index = 0;
	eastl::string active_cache_path;
	DDGIStaticCacheData loaded_cache;

	struct SliceReadbackInfo
	{
		uint64_t offset = 0;
		uint32_t row_pitch = 0;
	};
	struct ReadbackState
	{
		DDGIVolumeGPU volume{};
		uint32_t irr_w = 0, irr_h = 0, irr_layers = 0, irr_bpp = 0;
		uint32_t dist_w = 0, dist_h = 0, dist_layers = 0, dist_bpp = 0;
		uint32_t meta_w = 0, meta_h = 0, meta_layers = 0, meta_bpp = 0;
		eastl::vector<SliceReadbackInfo> irr_slices;
		eastl::vector<SliceReadbackInfo> dist_slices;
		eastl::vector<SliceReadbackInfo> meta_slices;
		RHIBufferRef buffer;
	} readback_state;
	RHIBufferRef upload_staging_buffer;
};
