#include "../common.h"
#include "../bindless.h"
#include "culling.h"

cbuffer Uniforms : register(b0)
{
	uint count_buffer_id;
	uint indirect_args_buffer_id;
	uint group_size;
	uint max_count;
	uint reset_count_buffer_id;
	uint has_reset_count;
	uint vertex_count_per_instance;
};

#define count_buffer BINDLESS_BAB(count_buffer_id)
#define dispatch_args BINDLESS_RWSB(DispatchIndirect, indirect_args_buffer_id)
#define draw_args BINDLESS_RWSB(DrawIndirect, indirect_args_buffer_id)

[numthreads(1, 1, 1)]
void CSMain(uint3 dispatchID : SV_DispatchThreadID)
{
	uint count = min(count_buffer.Load(0), max_count);
	uint num_groups = divideRoundUp(count, group_size);
	dispatch_args[0].group = uint3(num_groups, 1, 1);

	if (has_reset_count != 0)
	{
		RWByteAddressBuffer reset_buf = BINDLESS_RWBAB(reset_count_buffer_id);
		reset_buf.Store(0, 0);
	}
}

[numthreads(1, 1, 1)]
void CSBuildDrawArgs(uint3 dispatchID : SV_DispatchThreadID)
{
	uint count = min(count_buffer.Load(0), max_count);
	DrawIndirect cmd;
	cmd.vertex_count_per_instance = vertex_count_per_instance;
	cmd.instance_count = count;
	cmd.first_vertex = 0;
	cmd.first_instance = 0;
	draw_args[0] = cmd;
}
