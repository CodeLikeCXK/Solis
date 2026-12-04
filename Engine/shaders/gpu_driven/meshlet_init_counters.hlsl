#include "../common.h"
#include "../bindless.h"

cbuffer Uniforms : register(b0)
{
	uint traversal_count_a_buffer_id;
	uint traversal_count_b_buffer_id;
	uint visible_meshlets_count_buffer_id;
	uint occluded_meshlets_count_buffer_id;
	uint occluded_instances_count_buffer_id;
	uint reset_occluded;
};

#define traversal_count_a BINDLESS_RWBAB(traversal_count_a_buffer_id)
#define traversal_count_b BINDLESS_RWBAB(traversal_count_b_buffer_id)
#define visible_meshlets_count BINDLESS_RWBAB(visible_meshlets_count_buffer_id)
#define occluded_meshlets_count BINDLESS_RWBAB(occluded_meshlets_count_buffer_id)
#define occluded_instances_count BINDLESS_RWBAB(occluded_instances_count_buffer_id)

[numthreads(1, 1, 1)]
void CSMain(uint3 dispatchID : SV_DispatchThreadID)
{
	traversal_count_a.Store(0, 0);
	traversal_count_b.Store(0, 0);
	visible_meshlets_count.Store(0, 0);
	if (reset_occluded != 0)
	{
		occluded_meshlets_count.Store(0, 0);
		occluded_instances_count.Store(0, 0);
	}
}
