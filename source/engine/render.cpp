#include "render.h"
#include "render_internal.h"

#include <cstdlib>
#include <cstring>

static yar_device* device{ nullptr };

void load_shader(yar_shader_load_desc* desc, yar_shader_desc** out)
{
    if (device && device->load_shader)
        device->load_shader(desc, out);
}

void remove_shader_desc(yar_shader_desc* desc)
{
    if (device && device->remove_shader_desc)
        device->remove_shader_desc(desc);
}

void begin_update_resource(yar_resource_update_desc& desc)
{
    if (device && device->begin_update_resource)
        device->begin_update_resource(desc);
}

void end_update_resource(yar_resource_update_desc& desc)
{
    if (device && device->end_update_resource)
        device->end_update_resource(desc);
}

void update_texture(yar_texture_update_desc* desc)
{
    if (device && device->update_texture)
        device->update_texture(desc);
}

void* map_buffer(yar_buffer* buffer)
{
    if (device && device->map_buffer)
        return device->map_buffer(buffer);
    return nullptr;
}

void unmap_buffer(yar_buffer* buffer)
{
    if (device && device->unmap_buffer)
        device->unmap_buffer(buffer);
}

void add_swapchain(yar_swapchain_desc* desc, yar_swapchain** swapchain)
{
    if (device && device->add_swapchain)
        device->add_swapchain(desc, swapchain);
}

void add_buffer(yar_buffer_desc* desc, yar_buffer** buffer)
{
    if (device && device->add_buffer)
        device->add_buffer(desc, buffer);
}

void add_texture(yar_texture_desc* desc, yar_texture** texture)
{
    if (device && device->add_texture)
        device->add_texture(desc, texture);
}

void add_render_target(yar_render_target_desc* desc, yar_render_target** rt)
{
    if (device && device->add_render_target)
        device->add_render_target(desc, rt);
}

void add_sampler(yar_sampler_desc* desc, yar_sampler** sampler)
{
    if (device && device->add_sampler)
        device->add_sampler(desc, sampler);
}

void add_shader(yar_shader_desc* desc, yar_shader** shader)
{
    if (device && device->add_shader)
        device->add_shader(desc, shader);
}

void add_descriptor_set(yar_descriptor_set_desc* desc, yar_descriptor_set** set)
{
    if (device && device->add_descriptor_set)
        device->add_descriptor_set(desc, set);
}

// void add_root_signature(RootSignatureDesc* desc, RootSignature** root_signature)
// {
//     if (device && device->add_root_signature)
//         device->add_root_signature(desc, root_signature);
// }

void add_pipeline(yar_pipeline_desc* desc, yar_pipeline** pipeline)
{
    if (device && device->add_pipeline)
        device->add_pipeline(desc, pipeline);
}

void add_queue(yar_cmd_queue_desc* desc, yar_cmd_queue** queue)
{
    if (device && device->add_queue)
        device->add_queue(desc, queue);
}

void add_cmd_allocator(yar_cmd_allocator_desc* desc, yar_cmd_allocator** allocator)
{
    if (device && device->add_cmd_allocator)
        device->add_cmd_allocator(desc, allocator);
}

void add_cmd(yar_cmd_buffer_desc* desc, yar_cmd_buffer** cmd)
{
    if (device && device->add_cmd)
        device->add_cmd(desc, cmd);
}

void add_fence(yar_fence_desc* desc, yar_fence** fence)
{
    if (device && device->add_fence)
        device->add_fence(desc, fence);
}

void remove_swapchain(yar_swapchain* swapchain)
{
    if (device && device->remove_swapchain)
        device->remove_swapchain(swapchain);
}

void remove_buffer(yar_buffer* buffer)
{
    if (device && device->remove_buffer)
        device->remove_buffer(buffer);
}

void remove_texture(yar_texture* texture)
{
    if (device && device->remove_texture)
        device->remove_texture(texture);
}

void remove_render_target(yar_render_target* rt)
{
    if (device && device->remove_render_target)
        device->remove_render_target(rt);
}

void remove_sampler(yar_sampler* sampler)
{
    if (device && device->remove_sampler)
        device->remove_sampler(sampler);
}

void remove_shader(yar_shader* shader)
{
    if (device && device->remove_shader)
        device->remove_shader(shader);
}

void remove_descriptor_set(yar_descriptor_set* set)
{
    if (device && device->remove_descriptor_set)
        device->remove_descriptor_set(set);
}

void remove_pipeline(yar_pipeline* pipeline)
{
    if (device && device->remove_pipeline)
        device->remove_pipeline(pipeline);
}

void remove_queue(yar_cmd_queue* queue)
{
    if (device && device->remove_queue)
        device->remove_queue(queue);
}

void remove_cmd(yar_cmd_buffer* cmd)
{
    if (device && device->remove_cmd)
        device->remove_cmd(cmd);
}

void remove_cmd_allocator(yar_cmd_allocator* allocator)
{
    if (device && device->remove_cmd_allocator)
        device->remove_cmd_allocator(allocator);
}

void remove_fence(yar_fence* fence)
{
    if (device && device->remove_fence)
        device->remove_fence(fence);
}

void update_descriptor_set(yar_update_descriptor_set_desc* desc, yar_descriptor_set* set)
{
    if (device && device->update_descriptor_set)
        device->update_descriptor_set(desc, set);
}

void acquire_next_image(yar_swapchain* swapchain, uint32_t& swapchain_index)
{
    if (device && device->acquire_next_image)
        device->acquire_next_image(swapchain, swapchain_index);
}

void reset_cmd_allocator(yar_cmd_allocator* allocator)
{
    if (device && device->reset_cmd_allocator)
        device->reset_cmd_allocator(allocator);
}

void begin_cmd(yar_cmd_buffer* cmd)
{
    if (device && device->begin_cmd)
        device->begin_cmd(cmd);
}

void cmd_bind_pipeline(yar_cmd_buffer* cmd, yar_pipeline* pipeline)
{
    if (device && device->cmd_bind_pipeline)
        device->cmd_bind_pipeline(cmd, pipeline);
}

void cmd_bind_descriptor_set(yar_cmd_buffer* cmd, yar_descriptor_set* set, uint32_t index)
{
    if (device && device->cmd_bind_descriptor_set)
        device->cmd_bind_descriptor_set(cmd, set, index);
}

void cmd_bind_vertex_buffer(yar_cmd_buffer* cmd, yar_buffer* buffer, uint32_t count, uint32_t offset, uint32_t stride)
{
    if (device && device->cmd_bind_vertex_buffer)
        device->cmd_bind_vertex_buffer(cmd, buffer, count, offset, stride);
}

void cmd_bind_index_buffer(yar_cmd_buffer* cmd, yar_buffer* buffer)
{
    if (device && device->cmd_bind_index_buffer)
        device->cmd_bind_index_buffer(cmd, buffer);
}

void cmd_bind_push_constant(yar_cmd_buffer* cmd, void* data)
{
    if (device && device->cmd_bind_push_constant)
        device->cmd_bind_push_constant(cmd, data);
}

void cmd_begin_render_pass(yar_cmd_buffer* cmd, yar_render_pass_desc* desc)
{
    if (device && device->cmd_begin_render_pass)
        device->cmd_begin_render_pass(cmd, desc);
}

void cmd_end_render_pass(yar_cmd_buffer* cmd)
{
    if (device && device->cmd_end_render_pass)
        device->cmd_end_render_pass(cmd);
}

void cmd_draw(yar_cmd_buffer* cmd, uint32_t first_vertex, uint32_t count)
{
    if (device && device->cmd_draw)
        device->cmd_draw(cmd, first_vertex, count);
}

void cmd_draw_indexed(yar_cmd_buffer* cmd, uint32_t index_count, yar_index_type type, uint32_t first_index, uint32_t first_vertex)
{
    if (device && device->cmd_draw_indexed)
        device->cmd_draw_indexed(cmd, index_count, type, first_index, first_vertex);
}

void cmd_dispatch(yar_cmd_buffer* cmd, uint32_t num_groups_x, uint32_t num_groups_y, uint32_t num_groups_z)
{
    if (device && device->cmd_dispatch)
        device->cmd_dispatch(cmd, num_groups_x, num_groups_y, num_groups_z);
}

void cmd_update_buffer(yar_cmd_buffer* cmd, yar_buffer* buffer, size_t offset, size_t size, void* data)
{
    if (device && device->cmd_update_buffer)
        device->cmd_update_buffer(cmd, buffer, offset, size, data);
}

void cmd_set_viewport(yar_cmd_buffer* cmd, uint32_t width, uint32_t height)
{
    if (device && device->cmd_set_viewport)
        device->cmd_set_viewport(cmd, width, height);
}

void cmd_set_scissor(yar_cmd_buffer* cmd, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    if (device && device->cmd_set_scissor)
        device->cmd_set_scissor(cmd, x, y, width, height);
}

void end_cmd(yar_cmd_buffer* cmd)
{
    if (device && device->end_cmd)
        device->end_cmd(cmd);
}

void queue_submit(yar_cmd_queue* queue, yar_queue_submit_desc* desc)
{
    if (device && device->queue_submit)
        device->queue_submit(queue, desc);
}

void queue_present(yar_cmd_queue* queue, yar_queue_present_desc* desc)
{
    if (device && device->queue_present)
        device->queue_present(queue, desc);
}

uint64_t get_fence_value(yar_fence* fence)
{
    if (device && device->get_fence_value)
        return device->get_fence_value(fence);
    return 0;
}

void wait_fence(yar_fence* fence, uint64_t value)
{
    if (device && device->wait_fence)
        device->wait_fence(fence, value);
}

void signal_fence(yar_fence* fence, uint64_t value)
{
    if (device && device->signal_fence)
        device->signal_fence(fence, value);
}

void cmd_begin_gpu_scope(yar_cmd_buffer* cmd, const char* name)
{
    if (device && device->cmd_begin_gpu_scope)
        device->cmd_begin_gpu_scope(cmd, name);
}

void cmd_end_gpu_scope(yar_cmd_buffer* cmd)
{
    if (device && device->cmd_end_gpu_scope)
        device->cmd_end_gpu_scope(cmd);
}

uint32_t get_gpu_scope_results(yar_gpu_scope_result* out, uint32_t max_count)
{
    if (device && device->get_gpu_scope_results)
        return device->get_gpu_scope_results(out, max_count);
    return 0;
}

extern bool gl_init_render(yar_device* device);
extern void gl_terminate_render();
extern bool d3d12_init_render(yar_device* device);
extern void d3d12_terminate_render();

static yar_render_backend active_backend = yar_render_backend_opengl;

yar_render_backend get_render_backend_from_command_line()
{
    for (int i = 1; i < __argc; ++i)
    {
        if (std::strcmp(__argv[i], "--d3d12") == 0)
            return yar_render_backend_d3d12;
    }
    return yar_render_backend_opengl;
}

void init_render(yar_render_backend backend)
{
    if (device == nullptr)
    {
        device = static_cast<yar_device*>(std::calloc(1, sizeof(yar_device)));
    }

    active_backend = backend;
    switch (backend)
    {
    case yar_render_backend_opengl: gl_init_render(device); break;
    case yar_render_backend_d3d12:  d3d12_init_render(device); break;
    }
}

void terminate_render()
{
    if (device == nullptr)
        return;

    switch (active_backend)
    {
    case yar_render_backend_opengl: gl_terminate_render(); break;
    case yar_render_backend_d3d12:  d3d12_terminate_render(); break;
    }

    std::free(device);
    device = nullptr;
}
