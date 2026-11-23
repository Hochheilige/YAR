#include "../render.h"
#include "../window.h"
#include "../render_internal.h"

#define NOMINMAX
#include <Windows.h>

#include <glad/glad.h>

#include <memory>
#include <string_view>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <functional>

#include <vector>
#include <array>
#include <string>
#include <codecvt>
#include <spirv_reflect.h>
#include <spirv_glsl.hpp>
#include <spirv_parser.hpp>

#define YAR_CONTAINER_OF(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

#if defined(YAR_PROFILE_ENABLED)
static void gpu_profiler_init();
static void gpu_profiler_advance();
static void gpu_profiler_terminate();
void gl_cmdBeginGpuScope(yar_cmd_buffer* cmd, const char* name);
void gl_cmdEndGpuScope(yar_cmd_buffer* cmd);
uint32_t gl_getGpuScopeResults(yar_gpu_scope_result* out, uint32_t max_count);
#endif

using yar_command = std::function<void()>;

// ======================================= //
//            Load Variables               //
// ======================================= //

// TODO: Need to make something to check that current staging buffer
// doesn't use right now and can be used to map and update resource
static yar_buffer* staging_buffer = nullptr;
static yar_buffer* pixel_buffer   = nullptr;

// ======================================= //
//            OpenGL Structs               //
// ======================================= //
enum yar_gl_texture_type
{
    yar_type_texture = 0,
    yar_type_renderbuffer
};

struct yar_gl_swapchain
{
    yar_swapchain swapchain;
    void* window_handle;
    GLuint fbo;
};

struct yar_gl_format_info
{
    GLenum internal_format;
    GLenum format;
    GLenum type;
    bool is_compressed;
    GLint attrib_size;
    bool attrib_normalized;
};

struct yar_gl_texture
{
    yar_texture common;
    yar_gl_texture_type type;
    yar_gl_format_info fi;
    GLuint id;
};

struct yar_gl_shader
{
    yar_shader shader;

    GLuint vs;
    GLuint ps;
    GLuint gs;
    GLuint cs;

    std::vector<yar_shader_resource> resources;
};

struct yar_gl_pipeline
{
    yar_pipeline pipeline;

    yar_gl_shader* shader;
    GLuint program_pipeline;

    // Rasterizer State
    GLenum fill_mode;
    GLenum cull_mode;
    bool cull_enable;
    bool front_counter_clockwise;

    // Depth Stencil State
    bool depth_enable;
    bool depth_write;
    bool stencil_enable;
    GLenum depth_func;
    GLenum stencil_func;
    GLenum fail;
    GLenum zfail;
    GLenum zpass;

    // Blend State
    bool blend_enable;
    GLenum src_factor;
    GLenum dst_factor;
    GLenum src_alpha_factor;
    GLenum dst_alpha_factor;
    GLenum rgb_equation;
    GLenum alpha_equation;

    // Vertex Layout
    GLuint vao;

    // Topology
    GLenum topology;
};

struct yar_gl_cmd_buffer
{
    yar_cmd_buffer cmd;

    std::vector<yar_command> commands;
    yar_push_constant* push_constant;

    GLuint vao;
    GLenum topology;
    GLuint fbo;
    bool scissor_enabled;
};

struct gl_fence_value
{
    uint64_t value;
    GLsync sync;
};

struct yar_gl_fence
{
    yar_fence fence;
    uint64_t completed_value;
    std::queue<gl_fence_value> fence_queue;
};

static constexpr std::array<yar_gl_format_info, yar_format_count> build_gl_format_table()
{
    std::array<yar_gl_format_info, yar_format_count> t{};

    t[yar_format_undefined]           = { GL_NONE,               GL_NONE,            GL_NONE,                           false, 0, false };
    t[yar_format_r8_unorm]            = { GL_R8,                 GL_RED,             GL_UNSIGNED_BYTE,                  false, 1, true };
    t[yar_format_r8_snorm]            = { GL_R8_SNORM,           GL_RED,             GL_BYTE,                           false, 1, true };
    t[yar_format_r8_uint]             = { GL_R8UI,               GL_RED_INTEGER,     GL_UNSIGNED_BYTE,                  false, 1, false };
    t[yar_format_r8_sint]             = { GL_R8I,                GL_RED_INTEGER,     GL_BYTE,                           false, 1, false };
    t[yar_format_r5g6b5_unorm]        = { GL_RGB565,             GL_RGB,             GL_UNSIGNED_SHORT_5_6_5,           false, 0, false };
    t[yar_format_r8g8_unorm]          = { GL_RG8,                GL_RG,              GL_UNSIGNED_BYTE,                  false, 2, true };
    t[yar_format_r8g8_snorm]          = { GL_RG8_SNORM,          GL_RG,              GL_BYTE,                           false, 2, true };
    t[yar_format_r8g8_uint]           = { GL_RG8UI,              GL_RG_INTEGER,      GL_UNSIGNED_BYTE,                  false, 2, false };
    t[yar_format_r8g8_sint]           = { GL_RG8I,               GL_RG_INTEGER,      GL_BYTE,                           false, 2, false };
    t[yar_format_r16_unorm]           = { GL_R16,                GL_RED,             GL_UNSIGNED_SHORT,                 false, 1, true };
    t[yar_format_r16_snorm]           = { GL_R16_SNORM,          GL_RED,             GL_SHORT,                          false, 1, true };
    t[yar_format_r16_uint]            = { GL_R16UI,              GL_RED_INTEGER,     GL_UNSIGNED_SHORT,                 false, 1, false };
    t[yar_format_r16_sint]            = { GL_R16I,               GL_RED_INTEGER,     GL_SHORT,                          false, 1, false };
    t[yar_format_r16_sfloat]          = { GL_R16F,               GL_RED,             GL_HALF_FLOAT,                     false, 1, false };
    t[yar_format_r8g8b8a8_unorm]      = { GL_RGBA8,              GL_RGBA,            GL_UNSIGNED_BYTE,                  false, 4, true };
    t[yar_format_b8g8r8a8_unorm]      = { GL_RGBA8,              GL_BGRA,            GL_UNSIGNED_BYTE,                  false, GL_BGRA, true };
    t[yar_format_r8g8b8a8_snorm]      = { GL_RGBA8_SNORM,        GL_RGBA,            GL_BYTE,                           false, 4, true };
    t[yar_format_r8g8b8a8_uint]       = { GL_RGBA8UI,            GL_RGBA_INTEGER,    GL_UNSIGNED_BYTE,                  false, 4, false };
    t[yar_format_r8g8b8a8_sint]       = { GL_RGBA8I,             GL_RGBA_INTEGER,    GL_BYTE,                           false, 4, false };
    t[yar_format_r8g8b8a8_srgb]       = { GL_SRGB8_ALPHA8,       GL_RGBA,            GL_UNSIGNED_BYTE,                  false, 0, false };
    t[yar_format_b8g8r8a8_srgb]       = { GL_SRGB8_ALPHA8,       GL_BGRA,            GL_UNSIGNED_BYTE,                  false, 0, false };
    t[yar_format_r16g16_unorm]        = { GL_RG16,               GL_RG,              GL_UNSIGNED_SHORT,                 false, 2, true };
    t[yar_format_r16g16_snorm]        = { GL_RG16_SNORM,         GL_RG,              GL_SHORT,                          false, 2, true };
    t[yar_format_r16g16_uint]         = { GL_RG16UI,             GL_RG_INTEGER,      GL_UNSIGNED_SHORT,                 false, 2, false };
    t[yar_format_r16g16_sint]         = { GL_RG16I,              GL_RG_INTEGER,      GL_SHORT,                          false, 2, false };
    t[yar_format_r16g16_sfloat]       = { GL_RG16F,              GL_RG,              GL_HALF_FLOAT,                     false, 2, false };
    t[yar_format_r32_uint]            = { GL_R32UI,              GL_RED_INTEGER,     GL_UNSIGNED_INT,                   false, 1, false };
    t[yar_format_r32_sint]            = { GL_R32I,               GL_RED_INTEGER,     GL_INT,                            false, 1, false };
    t[yar_format_r32_sfloat]          = { GL_R32F,               GL_RED,             GL_FLOAT,                          false, 1, false };
    t[yar_format_r10g10b10a2_unorm]   = { GL_RGB10_A2,           GL_RGBA,            GL_UNSIGNED_INT_2_10_10_10_REV,    false, 4, true };
    t[yar_format_r10g10b10a2_uint]    = { GL_RGB10_A2UI,         GL_RGBA_INTEGER,    GL_UNSIGNED_INT_2_10_10_10_REV,    false, 4, false };
    t[yar_format_r11g11b10_ufloat]    = { GL_R11F_G11F_B10F,     GL_RGB,             GL_UNSIGNED_INT_10F_11F_11F_REV,   false, 3, false };
    t[yar_format_r9g9b9e5_ufloat]     = { GL_RGB9_E5,            GL_RGB,             GL_UNSIGNED_INT_5_9_9_9_REV,       false, 0, false };
    t[yar_format_r16g16b16a16_unorm]  = { GL_RGBA16,             GL_RGBA,            GL_UNSIGNED_SHORT,                 false, 4, true };
    t[yar_format_r16g16b16a16_snorm]  = { GL_RGBA16_SNORM,       GL_RGBA,            GL_SHORT,                          false, 4, true };
    t[yar_format_r16g16b16a16_uint]   = { GL_RGBA16UI,           GL_RGBA_INTEGER,    GL_UNSIGNED_SHORT,                 false, 4, false };
    t[yar_format_r16g16b16a16_sint]   = { GL_RGBA16I,            GL_RGBA_INTEGER,    GL_SHORT,                          false, 4, false };
    t[yar_format_r16g16b16a16_sfloat] = { GL_RGBA16F,            GL_RGBA,            GL_HALF_FLOAT,                     false, 4, false };
    t[yar_format_r32g32_uint]         = { GL_RG32UI,             GL_RG_INTEGER,      GL_UNSIGNED_INT,                   false, 2, false };
    t[yar_format_r32g32_sint]         = { GL_RG32I,              GL_RG_INTEGER,      GL_INT,                            false, 2, false };
    t[yar_format_r32g32_sfloat]       = { GL_RG32F,              GL_RG,              GL_FLOAT,                          false, 2, false };
    t[yar_format_r32g32b32_uint]      = { GL_RGB32UI,            GL_RGB_INTEGER,     GL_UNSIGNED_INT,                   false, 3, false };
    t[yar_format_r32g32b32_sint]      = { GL_RGB32I,             GL_RGB_INTEGER,     GL_INT,                            false, 3, false };
    t[yar_format_r32g32b32_sfloat]    = { GL_RGB32F,             GL_RGB,             GL_FLOAT,                          false, 3, false };
    t[yar_format_r32g32b32a32_uint]   = { GL_RGBA32UI,           GL_RGBA_INTEGER,    GL_UNSIGNED_INT,                   false, 4, false };
    t[yar_format_r32g32b32a32_sint]   = { GL_RGBA32I,            GL_RGBA_INTEGER,    GL_INT,                            false, 4, false };
    t[yar_format_r32g32b32a32_sfloat] = { GL_RGBA32F,            GL_RGBA,            GL_FLOAT,                          false, 4, false };
    t[yar_format_d16_unorm]           = { GL_DEPTH_COMPONENT16,  GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT,                 false, 0, false };
    t[yar_format_d32_sfloat]          = { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT,                          false, 0, false };
    t[yar_format_d32_sfloat_s8_uint]  = { GL_DEPTH32F_STENCIL8,  GL_DEPTH_STENCIL,   GL_FLOAT_32_UNSIGNED_INT_24_8_REV, false, 0, false };
    t[yar_format_d32_sfloat_x8_uint]  = { GL_NONE,               GL_NONE,            GL_NONE,                           false, 0, false };
    t[yar_format_x32_sfloat_s8_uint]  = { GL_NONE,               GL_NONE,            GL_NONE,                           false, 0, false };

    t[yar_format_bc1_unorm]           = { GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,       GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc1_srgb]            = { GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT, GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc2_unorm]           = { GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,       GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc2_srgb]            = { GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT, GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc3_unorm]           = { GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,       GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc3_srgb]            = { GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT, GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc4_unorm]           = { GL_COMPRESSED_RED_RGTC1,                GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc4_snorm]           = { GL_COMPRESSED_SIGNED_RED_RGTC1,         GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc5_unorm]           = { GL_COMPRESSED_RG_RGTC2,                 GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc5_snorm]           = { GL_COMPRESSED_SIGNED_RG_RGTC2,          GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc6_ufloat]          = { GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT,  GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc6_sfloat]          = { GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT,    GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc7_unorm]           = { GL_COMPRESSED_RGBA_BPTC_UNORM,          GL_NONE, GL_NONE, true, 0, false };
    t[yar_format_bc7_srgb]            = { GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,    GL_NONE, GL_NONE, true, 0, false };

    return t;
}

static constexpr auto gl_format_table = build_gl_format_table();

// ======================================= //
//            Utils Functions              //
// ======================================= //

void APIENTRY util_debug_message_callback(GLenum source, GLenum type,
    GLuint id, GLenum severity, GLsizei length,
    const GLchar* message, const void* userParam)
{
    std::string sourceStr;
    switch (source) 
    {
    case GL_DEBUG_SOURCE_API:             sourceStr = "API"; break;
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   sourceStr = "Window System"; break;
    case GL_DEBUG_SOURCE_SHADER_COMPILER: sourceStr = "yar_shader Compiler"; break;
    case GL_DEBUG_SOURCE_THIRD_PARTY:     sourceStr = "Third Party"; break;
    case GL_DEBUG_SOURCE_APPLICATION:     sourceStr = "Application"; break;
    case GL_DEBUG_SOURCE_OTHER:           sourceStr = "Other"; break;
    default:                              sourceStr = "Unknown"; break;
    }

    std::string typeStr;
    switch (type) 
    {
    case GL_DEBUG_TYPE_ERROR:               typeStr = "Error"; break;
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: typeStr = "Deprecated Behavior"; break;
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:  typeStr = "Undefined Behavior"; break;
    case GL_DEBUG_TYPE_PORTABILITY:         typeStr = "Portability"; break;
    case GL_DEBUG_TYPE_PERFORMANCE:         typeStr = "Performance"; break;
    case GL_DEBUG_TYPE_MARKER:              typeStr = "Marker"; break;
    case GL_DEBUG_TYPE_PUSH_GROUP:          typeStr = "Push Group"; break;
    case GL_DEBUG_TYPE_POP_GROUP:           typeStr = "Pop Group"; break;
    case GL_DEBUG_TYPE_OTHER:               typeStr = "Other"; break;
    default:                                typeStr = "Unknown"; break;
    }

    std::string severityStr;
    switch (severity) 
    {
    case GL_DEBUG_SEVERITY_HIGH:         severityStr = "High"; break;
    case GL_DEBUG_SEVERITY_MEDIUM:       severityStr = "Medium"; break;
    case GL_DEBUG_SEVERITY_LOW:          severityStr = "Low"; break;
    case GL_DEBUG_SEVERITY_NOTIFICATION: severityStr = "Notification"; break;
    default:                             severityStr = "Unknown"; break;
    }

    std::stringstream log;
    log << "OpenGL Debug Message (" << id << "):\n"
        << "Source: " << sourceStr << "\n"
        << "Type: " << typeStr << "\n"
        << "Severity: " << severityStr << "\n"
        << "Message: " << message << "\n";

    std::cout << log.str() << std::endl;
}

static GLenum util_shader_stage_to_gl_stage(yar_shader_stage stage)
{
    switch (stage)
    {
    case yar_shader_stage_vert:
        return GL_VERTEX_SHADER;
    case yar_shader_stage_pixel:
        return GL_FRAGMENT_SHADER;
    case yar_shader_stage_geom:
        return GL_GEOMETRY_SHADER;
    case yar_shader_stage_comp:
        return GL_COMPUTE_SHADER;
    case yar_shader_stage_none:
    case yar_shader_stage_max:
    default:
        // error
        return ~0u;
    }
}

static std::wstring util_stage_to_target_profile(yar_shader_stage stage)
{
    switch (stage)
    {
    case yar_shader_stage_vert:
        return L"vs_6_0";
    case yar_shader_stage_pixel:
        return L"ps_6_0";
    case yar_shader_stage_geom:
    case yar_shader_stage_comp:
    case yar_shader_stage_tese:
    case yar_shader_stage_none:
    case yar_shader_stage_max:
    default:
        return {};
    }
}

struct SpirvHeader {
    uint32_t magicNumber;
    uint32_t version;
    uint32_t generatorMagicNumber;
    uint32_t bound;
    uint32_t instructionOffset;
};

static bool util_load_spirv(yar_shader_stage_load_desc* load_desc, std::vector<uint8_t>& spirv) 
{
    // Probably can escape it and store bytecode just in header files
    std::filesystem::path path = load_desc->file_name + ".spv";

    std::ifstream byte_code(path, std::ios::binary | std::ios::ate);
    if (!byte_code.is_open()) {
        std::cerr << "Failed to open SPIR-V file: " << path << std::endl;
        return false;
    }
    
    std::streamsize size = byte_code.tellg();
    if (size <= 0) {
        std::cerr << "SPIR-V file is empty or invalid: " << path << std::endl;
        return false;
    }

    spirv.resize(static_cast<size_t>(size));
    byte_code.seekg(0, std::ios::beg);
    if (!byte_code.read(reinterpret_cast<char*>(spirv.data()), size)) {
        std::cerr << "Failed to read SPIR-V file: " << path << std::endl;
        return false;
    }

    return true;
}

static void util_load_shader_binary(yar_shader_stage stage, yar_shader_stage_load_desc* load_desc, yar_shader_desc* shader_desc)
{
    yar_shader_stage_desc* stage_desc = nullptr;
    switch (stage)
    {
    case yar_shader_stage_vert:
        stage_desc = &shader_desc->vert;
        break;
    case yar_shader_stage_pixel:
        stage_desc = &shader_desc->pixel;
        break;
    case yar_shader_stage_geom:
        stage_desc = &shader_desc->geom;
        break;
    case yar_shader_stage_comp:
        stage_desc = &shader_desc->comp;
        break;
    case yar_shader_stage_none:
    case yar_shader_stage_max:
    default:
        // error
        break;
    }

    std::vector<uint8_t> buffer;
    util_load_spirv(load_desc, buffer);

    if (buffer.size() % 4 != 0) {
        throw std::runtime_error("Wrong byte-code size");
    }

    new(&stage_desc->byte_code) std::vector<uint8_t>(std::move(buffer));
    stage_desc->entry_point = load_desc->entry_point;
}

static GLbitfield util_buffer_flags_to_gl_storage_flag(yar_buffer_flag flags)
{
    bool is_map_flag = flags & yar_buffer_flag_map_read
        || flags & yar_buffer_flag_map_write
        || flags & yar_buffer_flag_map_read_write;
    if (flags & yar_buffer_flag_map_persistent && !is_map_flag)
        // TODO: add assert
        return GL_NONE;

    GLbitfield gl_flags = GL_NONE; 

    // Using GL_NONE as a flag in OpenGL creates GPU only buffer
    if (flags & yar_buffer_flag_gpu_only)       gl_flags = GL_NONE;

    // Allows to update buffer with glNamedBufferSubData
    if (flags & yar_buffer_flag_dynamic)       gl_flags |= GL_DYNAMIC_STORAGE_BIT;

    // Allow to map for read and/or write
    if (flags & yar_buffer_flag_map_read)       gl_flags |= GL_MAP_READ_BIT;
    if (flags & yar_buffer_flag_map_write)      gl_flags |= GL_MAP_WRITE_BIT;
    if (flags & yar_buffer_flag_map_read_write)  gl_flags |= (GL_MAP_WRITE_BIT | GL_MAP_READ_BIT);

    // Allows buffer to be mapped almost infinitely but 
    // all synchronization have to be perfomed by user
    if (flags & yar_buffer_flag_map_persistent) gl_flags |= GL_MAP_PERSISTENT_BIT;

    // Allows perfom read and write to Persistent buffer
    // without thinking about synchronization
    // But still need to use Fence 
    if (flags & yar_buffer_flag_map_coherent)   gl_flags |= GL_MAP_COHERENT_BIT;

    // It is CPU only buffer that can be used as a Staging buffer
    // and it is possible to copy from it to GPU only buffer
    // through glCopyBufferSubData 
    if (flags & yar_buffer_flag_client_storage) gl_flags |= GL_CLIENT_STORAGE_BIT;

    return gl_flags;
}

static GLenum util_buffer_flags_to_map_access(yar_buffer_flag flags)
{
    if (flags & yar_buffer_flag_map_read)
        return GL_READ_ONLY;
    if (flags & yar_buffer_flag_map_write)
        return GL_WRITE_ONLY;
    if (flags & yar_buffer_flag_map_read_write)
        return GL_READ_WRITE;

    // TODO: add assert
    return GL_NONE;
}

static yar_resource_type util_convert_spv_resource_type(
    SpvReflectDescriptorType descriptor_type, SpvReflectResourceType resource_type)
{
    switch (descriptor_type)
    {
    case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        return yar_resource_type_cbv;

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
        return yar_resource_type_sampler;

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
    case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        return yar_resource_type_texture_srv;

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE:
        return yar_resource_type_texture_uav;

        // StructuredBuffer and RWStructuredBuffer 
    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER:
        return (resource_type == SPV_REFLECT_RESOURCE_FLAG_UAV)
            ? yar_resource_type_buffer_uav
            : yar_resource_type_buffer_srv;

    case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:   // Buffer<T>
        return yar_resource_type_buffer_srv;
    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:   // RWBuffer<T>
        return yar_resource_type_buffer_uav;

    default:
        return yar_resource_type_undefined;
    }
}
static void util_create_shader_reflection(std::vector<uint8_t>& spirv, std::vector<yar_shader_resource>& resources)
{
    // In case I use spirv_cross to convert sprir-v to glsl
    // maybe there is no needs in spirv_reflect and it is possible to get reflection from spirv cross

    SpvReflectShaderModule module;
    SpvReflectResult result = spvReflectCreateShaderModule(spirv.size(), spirv.data(), &module);

    uint32_t desc_size;
    result = spvReflectEnumerateDescriptorBindings(&module, &desc_size, nullptr);

    std::vector<SpvReflectDescriptorBinding*> descriptors(desc_size);
    result = spvReflectEnumerateDescriptorBindings(&module, &desc_size, descriptors.data());

    for (auto& descriptor : descriptors)
    {
        yar_shader_resource resource;
        resource.name = descriptor->name;
        resource.binding = descriptor->binding;
        resource.set = descriptor->set;
        resource.type = util_convert_spv_resource_type(descriptor->descriptor_type, descriptor->resource_type);
        resources.push_back(resource);
    }

    spvReflectDestroyShaderModule(&module);
}

static yar_gl_format_info util_get_gl_format_info(yar_format format)
{
    return gl_format_table[format];
}

static GLenum util_get_gl_texture_target(yar_texture_type type)
{
    switch (type)
    {
    case yar_texture_type_1d:
        return GL_TEXTURE_1D;
    case yar_texture_type_2d:
        return GL_TEXTURE_2D;
    case yar_texture_type_3d:
        return GL_TEXTURE_3D;
    case yar_texture_type_1d_array:
        return GL_TEXTURE_1D_ARRAY;
    case yar_texture_type_2d_array:
        return GL_TEXTURE_2D_ARRAY;
    case yar_texture_type_cube_map:
        return GL_TEXTURE_CUBE_MAP;
    default:
        return GL_NONE; // unknown type
    }
}

static GLint util_get_gl_min_filter(yar_filter_type min, yar_filter_type mipmap)
{
    if (mipmap == yar_filter_type_none)
    {
        return (min == yar_filter_type_nearest) ? GL_NEAREST : GL_LINEAR;
    }

    bool isNearestMipmap = (mipmap == yar_filter_type_nearest);
    if (min == yar_filter_type_nearest)
    {
        return isNearestMipmap ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_LINEAR;
    }
    else
    {
        return isNearestMipmap ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR;
    }
}

static GLint util_get_gl_wrap_mode(yar_wrap_mode mode)
{
    switch (mode)
    {
    case yar_wrap_mode_mirrored: return GL_MIRRORED_REPEAT;
    case yar_wrap_mode_repeat: return GL_REPEAT;
    case yar_wrap_mode_clamp_edge: return GL_CLAMP_TO_EDGE;
    case yar_wrap_mode_clamp_border: return GL_CLAMP_TO_BORDER;
    default: return GL_REPEAT;
    }
}

static GLenum util_get_gl_index_type(yar_index_type type)
{
    switch (type)
    {
    case yar_index_type_uint:
        return GL_UNSIGNED_INT;
    case yar_index_type_ushort:
        return GL_UNSIGNED_SHORT;
    default:
        return GL_UNSIGNED_INT;
    }
}

static GLsizei util_get_gl_index_stride(yar_index_type type)
{
    switch (type)
    {
    case yar_index_type_uint:
        return sizeof(uint32_t);
    case yar_index_type_ushort:
        return sizeof(uint16_t);
    default:
        return sizeof(uint32_t);
    }
}

static GLenum util_get_gl_depth_stencil_func(yar_depth_stencil_func func)
{
    switch (func)
    {
    case yar_depth_stencil_func_always:
        return GL_ALWAYS;
    case yar_depth_stencil_func_never:
        return GL_NEVER;
    case yar_depth_stencil_func_less:
        return GL_LESS;
    case yar_depth_stencil_func_equal:
        return GL_EQUAL;
    case yar_depth_stencil_func_less_equal:
        return GL_LEQUAL;
    case yar_depth_stencil_func_greater:
        return GL_GREATER;
    case yar_depth_stencil_func_not_equal:
        return GL_NOTEQUAL;
    case yar_depth_stencil_func_great_equal:
        return GL_GEQUAL;
    }
}

static GLenum util_get_gl_blend_factor(yar_blend_factor factor)
{
    switch (factor)
    {
    case yar_blend_factor_zero:
        return GL_ZERO;
    case yar_blend_factor_one:
        return GL_ONE;
    case yar_blend_factor_src_color:
        return GL_SRC_COLOR;
    case yar_blend_factor_one_minus_src_color:
        return GL_ONE_MINUS_SRC_COLOR;
    case yar_blend_factor_dst_color:
        return GL_DST_COLOR;
    case yar_blend_factor_one_minus_dst_color:
        return GL_ONE_MINUS_DST_COLOR;
    case yar_blend_factor_src_alpha:
        return GL_SRC_ALPHA;
    case yar_blend_factor_one_minus_src_alpha:
        return GL_ONE_MINUS_SRC_ALPHA;
    case yar_blend_factor_dst_alpha:
        return GL_DST_ALPHA;
    case yar_blned_factor_one_minus_dst_alpha:
        return GL_ONE_MINUS_DST_ALPHA;
    }
}

static GLenum util_get_gl_blend_equation(yar_blend_op op)
{
    switch (op)
    {
    case yar_blend_op_add:
        return GL_FUNC_ADD;
    case yar_blend_op_subtract:
        return GL_FUNC_SUBTRACT;
    case yar_blend_op_reverse_subtract:
        return GL_FUNC_REVERSE_SUBTRACT;
    case yar_blend_op_min:
        return GL_MIN;
    case yar_blend_op_max:
        return GL_MAX;
    }
}

static GLenum util_get_gl_fill_mode(yar_fill_mode mode)
{
    switch (mode)
    {
    case yar_fill_mode_solid:
        return GL_FILL;
    case yar_fill_mode_wireframe:
        return GL_LINE;
    default:
        return GL_FILL;
    }
}

static GLenum util_get_gl_cull_mode(yar_cull_mode mode)
{
    switch (mode)
    {
    case yar_cull_mode_front:
        return GL_FRONT;
    case yar_cull_mode_back:
        return GL_BACK;
    case yar_cull_mode_none:
    default:
        return 0;
    }
}

static GLenum util_get_gl_topology(yar_primitive_topology topology)
{
    switch (topology)
    {
    case yar_primitive_topology_triangle_list:
        return GL_TRIANGLES;
    case yar_primitive_topology_triangle_strip:
        return GL_TRIANGLE_STRIP;
    case yar_primitive_topology_line_list:
        return GL_LINES;
    case yar_primitive_topology_line_strip:
        return GL_LINE_STRIP;
    case yar_primitive_topology_point_list:
        return GL_POINTS;
    default:
        return GL_TRIANGLES; // better assert here
    }
}

// ======================================= //
//            Load Functions               //
// ======================================= //

void gl_loadShader(yar_shader_load_desc* desc, yar_shader_desc** out_shader_desc)
{
    yar_shader_desc* shader_desc = (yar_shader_desc*)std::malloc(sizeof(yar_shader_desc));
    if (shader_desc == nullptr)
        return;
    
    shader_desc->stages = yar_shader_stage_none;
    for (size_t i = 0; i < yar_shader_stage_max; ++i)
    {
        if (!desc->stages[i].file_name.empty())
        {
            yar_shader_stage stage = desc->stages[i].stage;
            util_load_shader_binary(stage, &desc->stages[i], shader_desc); 
            shader_desc->stages |= stage;
        }
    }

    *out_shader_desc = shader_desc;
}

void gl_removeShaderDesc(yar_shader_desc* desc)
{
    if (desc == nullptr)
        return;

    using ByteCode = std::vector<uint8_t>;
    for (size_t i = 0; i < yar_shader_stage_max; ++i)
    {
        yar_shader_stage stage_mask = (yar_shader_stage)(1 << i);
        if (stage_mask != (desc->stages & stage_mask))
            continue;

        switch (stage_mask)
        {
        case yar_shader_stage_vert:
            desc->vert.byte_code.~ByteCode();
            break;
        case yar_shader_stage_pixel:
            desc->pixel.byte_code.~ByteCode();
            break;
        case yar_shader_stage_geom:
            desc->geom.byte_code.~ByteCode();
            break;
        case yar_shader_stage_comp:
            desc->comp.byte_code.~ByteCode();
            break;
        default:
            break;
        }
    }

    std::free(desc);
}

void gl_beginUpdateBuffer(yar_buffer_update_desc* desc)
{
    if (desc->buffer->flags & yar_buffer_flag_gpu_only)
    {
        // maybe it is better to remove buffer later
        // or have more than one staging buffer and remove it only
        // when new one is needed
        if (staging_buffer != nullptr)
            remove_buffer(staging_buffer);

        // This is GPU only buffer that has to be updated 
        // throug the Staging CPU only buffer and
        // glCopyBufferSubData function call 
        yar_buffer_desc staging_buffer_desc;
        staging_buffer_desc.flags = yar_buffer_flag_client_storage | yar_buffer_flag_map_write;
        staging_buffer_desc.usage = yar_buffer_usage_transfer_src;
        staging_buffer_desc.size = desc->size;
        staging_buffer_desc.name = "staging_buffer";
        add_buffer(&staging_buffer_desc, &staging_buffer);
        desc->mapped_data = map_buffer(staging_buffer);
    }
    else
    {
        // Just regular CPU/GPU buffer that can be mapped
        desc->mapped_data = map_buffer(desc->buffer);
    }
}

void gl_endUpdateBuffer(yar_buffer_update_desc* desc)
{
    if (desc->buffer->flags & yar_buffer_flag_gpu_only)
    {
        unmap_buffer(staging_buffer);
        uint32_t read_buffer = staging_buffer->id;
        uint32_t write_buffer = desc->buffer->id;

        // Probably need to add some kind of cmdCopyBuffer function
        // but I don't see for now how to use command buffer here
        glCopyNamedBufferSubData(read_buffer, write_buffer, 0, 0, desc->size);

        // if we remove buffer here it is probably better to wait
        // copy command to complete
        GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glClientWaitSync(sync, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
    }
    else
    {
        unmap_buffer(desc->buffer);
    }
    desc->size = 0;
    desc->mapped_data = nullptr;
}

void gl_beginUpdateTexture(yar_texture_update_desc* desc)
{
    if (pixel_buffer != nullptr)
        remove_buffer(pixel_buffer);

    yar_buffer_desc pbo_desc;
    pbo_desc.flags = yar_buffer_flag_map_write | yar_buffer_flag_dynamic;
    pbo_desc.usage = yar_buffer_usage_transfer_src;
    pbo_desc.size = desc->size;
    pbo_desc.name = "pbo_buffer";
    add_buffer(&pbo_desc, &pixel_buffer);
    desc->mapped_data = map_buffer(pixel_buffer);
}

void gl_endUpdateTexture(yar_texture_update_desc* desc)
{
    unmap_buffer(pixel_buffer);
    
    yar_gl_texture* texture = reinterpret_cast<yar_gl_texture*>(desc->texture);
    yar_gl_format_info fi = util_get_gl_format_info(texture->common.format);

    bool is_compressed = fi.is_compressed;

    uint32_t mip_level = desc->mip_level;

    GLsizei width = std::max(1u, texture->common.width >> mip_level);
    GLsizei height = std::max(1u, texture->common.height >> mip_level);
    GLsizei depth = texture->common.depth;
    GLenum format = fi.format;
    GLenum type = fi.type;
    GLuint internal_format = fi.internal_format;
    uint32_t mip_count = texture->common.mip_levels;

    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pixel_buffer->id); 
    if (is_compressed)
    {
        GLsizei image_size = (GLsizei)desc->size;
        switch (desc->texture->type)
        {
        case yar_texture_type_1d:
            glCompressedTextureSubImage1D(texture->id, mip_level, 0, width, internal_format, image_size, nullptr);
            break;
        case yar_texture_type_2d:
            glCompressedTextureSubImage2D(texture->id, mip_level, 0, 0, width, height,
                internal_format, image_size, nullptr);
            break;
        case yar_texture_type_3d:
            glCompressedTextureSubImage3D(texture->id, mip_level, 0, 0, 0, width, height, depth,
                internal_format, image_size, nullptr);
            break;
        case yar_texture_type_1d_array:
            glCompressedTextureSubImage2D(texture->id, mip_level, 0, 0, width, height,
                internal_format, image_size, nullptr);
            break;
        case yar_texture_type_2d_array:
            glCompressedTextureSubImage3D(texture->id, mip_level, 0, 0, 0, width, height,
                depth, internal_format, image_size, nullptr);
            break;
        case yar_texture_type_cube_map:
            glCompressedTextureSubImage3D(texture->id, mip_level, 0, 0, 0, width, height,
                6, internal_format, image_size, nullptr);
            break;
        case yar_texture_type_none:
        default:
            break;
        }
    }
    else
    {
        switch (desc->texture->type)
        {
        case yar_texture_type_1d:
            glTextureSubImage1D(texture->id, 0, 0, width, format, type, nullptr);
            break;
        case yar_texture_type_2d:
            glTextureSubImage2D(texture->id, 0, 0, 0, width, height,
                format, type, nullptr);
            break;
        case yar_texture_type_3d:
            glTextureSubImage3D(texture->id, 0, 0, 0, 0, width, height, depth,
                format, type, nullptr);
            break;
        case yar_texture_type_1d_array:
            glTextureSubImage2D(texture->id, 0, 0, 0, width, height,
                format, type, nullptr);
            break;
        case yar_texture_type_2d_array:
            glTextureSubImage3D(texture->id, 0, 0, 0, 0, width, height,
                depth, format, type, nullptr);
            break;
        case yar_texture_type_cube_map:
            glTextureSubImage3D(texture->id, 0, 0, 0, 0, width, height,
                6, format, type, nullptr);
            break;
        case yar_texture_type_none:
        default:
            break;
        }

        if (mip_count > 1)
            glGenerateTextureMipmap(texture->id);
    }
    
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); 
}

void gl_beginUpdateResource(yar_resource_update_desc& desc)
{
    std::visit([](auto* resource) {
        using T = std::decay_t<decltype(*resource)>;

        if constexpr (std::is_same_v<T, yar_texture_update_desc>) 
        {
            gl_beginUpdateTexture(resource);
        }
        else if constexpr (std::is_same_v<T, yar_buffer_update_desc>) 
        {
            gl_beginUpdateBuffer(resource);
        }
        else 
        {
            return;
        }
        }, desc
    ); 
}

void gl_endUpdateResource(yar_resource_update_desc& desc)
{
    std::visit([](auto* resource) {
        using T = std::decay_t<decltype(*resource)>;

        if constexpr (std::is_same_v<T, yar_texture_update_desc>)
        {
            gl_endUpdateTexture(resource);
        }
        else if constexpr (std::is_same_v<T, yar_buffer_update_desc>)
        {
            gl_endUpdateBuffer(resource);
        }
        else
        {
            return;
        }
        }, desc
    );
}


// ======================================= //
//            Render Functions             //
// ======================================= //

void gl_addSwapChain(yar_swapchain_desc* desc, yar_swapchain** swapchain)
{
    auto new_swapchain = static_cast<yar_gl_swapchain*>(std::calloc(1, sizeof(yar_gl_swapchain))); 
    
    *swapchain = &new_swapchain->swapchain;

    uint32_t buffer_count = desc->buffer_count;

    new_swapchain->swapchain.vsync = desc->vsync;
    new_swapchain->swapchain.buffer_count = buffer_count;
    new_swapchain->window_handle = desc->window_handle;
    
    new_swapchain->swapchain.render_targets = static_cast<yar_render_target**>(
        std::calloc(buffer_count, sizeof(yar_render_target*))
    );

    yar_render_target_desc rt_desc{};
    rt_desc.format = desc->format;
    rt_desc.width = desc->width;
    rt_desc.height = desc->height;
    rt_desc.type = yar_texture_type_2d;
    rt_desc.usage = yar_texture_usage_render_target;
    rt_desc.mip_levels = 1;
    for (uint32_t i = 0; i < buffer_count; ++i)
    {
        yar_render_target* rt;
        add_render_target(&rt_desc, &rt);
        new_swapchain->swapchain.render_targets[i] = rt;
    }

    glCreateFramebuffers(1, &new_swapchain->fbo);
}

void gl_addBuffer(yar_buffer_desc* desc, yar_buffer** buffer)
{
    yar_buffer* new_buffer = (yar_buffer*)std::malloc(sizeof(yar_buffer));
    if (new_buffer == nullptr)
        // Log error
        return;

    GLbitfield flags = util_buffer_flags_to_gl_storage_flag(desc->flags);
    new_buffer->flags = desc->flags;

    glCreateBuffers(1, &new_buffer->id);
    glNamedBufferStorage(new_buffer->id, desc->size, nullptr, flags);

#if _DEBUG
    if (desc->name)
        glObjectLabel(GL_BUFFER, new_buffer->id, -1, desc->name);
#endif

    *buffer = new_buffer;
}

void gl_addTexture(yar_texture_desc* desc, yar_texture** texture)
{
    yar_gl_texture* new_texture = static_cast<yar_gl_texture*>(
        std::calloc(1, sizeof(yar_gl_texture))
    );
    *texture = &new_texture->common;
    
    yar_gl_format_info fi = util_get_gl_format_info(desc->format);

    GLuint gl_target = util_get_gl_texture_target(desc->type);
    GLsizei width = desc->width;
    GLsizei height = desc->height;
    GLsizei depth = desc->depth;
    GLsizei array_size = desc->array_size;
    GLsizei mip_levels = desc->mip_levels;
    GLuint& id = new_texture->id;

    bool need_shader_access = (desc->usage &
        (yar_texture_usage::yar_texture_usage_shader_resource | yar_texture_usage::yar_texture_usage_unordered_access));
    bool need_rt_only = (desc->usage & 
        (yar_texture_usage::yar_texture_usage_render_target | yar_texture_usage::yar_texture_usage_depth_stencil))
        && !need_shader_access;

    if (need_rt_only)
    {
        new_texture->type = yar_gl_texture_type::yar_type_renderbuffer;
        glCreateRenderbuffers(1, &id);
        glNamedRenderbufferStorage(id, fi.internal_format, width, height);
    }
    else
    {
        new_texture->type = yar_gl_texture_type::yar_type_texture;
        glCreateTextures(gl_target, 1, &id);

        switch (desc->type)
        {
        case yar_texture_type_1d:
            glTextureStorage1D(id, mip_levels, fi.internal_format,
                width);
            break;
        case yar_texture_type_2d:
        case yar_texture_type_cube_map:
            glTextureStorage2D(id, mip_levels, fi.internal_format,
                width, height);
            break;
        case yar_texture_type_3d:
            glTextureStorage3D(id, mip_levels, fi.internal_format,
                width, height, depth);
            break;
        case yar_texture_type_1d_array:
        case yar_texture_type_2d_array:
            glTextureStorage3D(id, mip_levels, fi.internal_format,
                width, height, array_size);
            break;
        default:
            break;
        }
    }
        
    new_texture->fi = fi;
    new_texture->common.type = desc->type;
    new_texture->common.format = desc->format;
    new_texture->common.width = width;
    new_texture->common.height = height;
    new_texture->common.depth = depth;
    new_texture->common.array_size = array_size;
    new_texture->common.mip_levels = mip_levels;

#if _DEBUG
    if (desc->name)
        glObjectLabel(GL_TEXTURE, new_texture->id, -1, desc->name);
#endif
}

void gl_addRenderTarget(yar_render_target_desc* desc, yar_render_target** rt)
{
    auto new_rt = static_cast<yar_render_target*>(calloc(1, sizeof(yar_render_target)));

    yar_texture_desc tex_desc{};
    tex_desc.type = desc->type;
    tex_desc.format = desc->format;
    tex_desc.usage = desc->usage;
    tex_desc.array_size = desc->array_size;
    tex_desc.depth = desc->depth;
    tex_desc.height = desc->height;
    tex_desc.mip_levels = desc->mip_levels;
    tex_desc.width = desc->width;
    gl_addTexture(&tex_desc, &new_rt->texture);

    new_rt->width = desc->width;
    new_rt->height = desc->height;
    *rt = new_rt;
}

void gl_addSampler(yar_sampler_desc* desc, yar_sampler** sampler)
{
    yar_sampler* new_sampler = (yar_sampler*)std::malloc(sizeof(yar_sampler));
    if (new_sampler == nullptr)
        return;

    GLuint id;
    glCreateSamplers(1, &id);
    
    GLint min_filter = util_get_gl_min_filter(desc->min_filter, desc->mip_map_filter);
    GLint mag_filter = (desc->mag_filter == yar_filter_type_nearest) ? GL_NEAREST : GL_LINEAR;
    glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, min_filter);
    glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, mag_filter);

    GLint wrap_u = util_get_gl_wrap_mode(desc->wrap_u);
    GLint wrap_v = util_get_gl_wrap_mode(desc->wrap_v);
    GLint wrap_w = util_get_gl_wrap_mode(desc->wrap_w);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_S, wrap_u);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_T, wrap_v);
    glSamplerParameteri(id, GL_TEXTURE_WRAP_R, wrap_w);

    if (desc->wrap_u == yar_wrap_mode_clamp_border || desc->wrap_v == yar_wrap_mode_clamp_border ||
        desc->wrap_w == yar_wrap_mode_clamp_border)
    {
        float border_color[] = { 0.0f, 0.0f, 0.0f, 0.0f };
        glSamplerParameterfv(id, GL_TEXTURE_BORDER_COLOR, border_color);
    }

    new_sampler->id = id;
    *sampler = new_sampler;
}

void gl_addShader(yar_shader_desc* desc, yar_shader** out_shader)
{
    yar_gl_shader* new_shader = static_cast<yar_gl_shader*>(
        std::calloc(1, sizeof(yar_gl_shader))
    );
    *out_shader = &new_shader->shader;

    new_shader->shader.stages = desc->stages;
    new (&new_shader->resources) std::vector<yar_shader_resource>();

    for (size_t i = 0; i < yar_shader_stage_max; ++i)
    {
        yar_shader_stage stage_mask = (yar_shader_stage)(1 << i);
        yar_shader_stage_desc* stage = nullptr;

        if (stage_mask != (new_shader->shader.stages & stage_mask))
            continue;

        GLuint* gl_shader = nullptr;
        switch (stage_mask)
        {
        case yar_shader_stage_vert:
            stage = &desc->vert;
            gl_shader = &new_shader->vs;
            break;
        case yar_shader_stage_pixel:
            stage = &desc->pixel;
            gl_shader = &new_shader->ps;
            break;
        case yar_shader_stage_geom:
            stage = &desc->geom;
            gl_shader = &new_shader->gs;
            break;
        case yar_shader_stage_comp:
            stage = &desc->comp;
            gl_shader = &new_shader->cs;
            break;
        case yar_shader_stage_none:
        case yar_shader_stage_max:
        default:
            // error
            break;
        }

        // First of all create shader reflection to use binding and set
        // from spirv to set up it in glsl code for combined image samplers
        util_create_shader_reflection(stage->byte_code, new_shader->resources);

        GLenum gl_stage = util_shader_stage_to_gl_stage(stage_mask);
        const auto& buffer = stage->byte_code;

        std::vector<uint32_t> spirv(buffer.size() / 4);
        std::memcpy(spirv.data(), buffer.data(), buffer.size());

        spirv_cross::CompilerGLSL glsl_compiler(spirv);
        spirv_cross::CompilerGLSL::Options options;
        options.version = 450;
        options.es = false;
        options.separate_shader_objects = true;
        glsl_compiler.set_common_options(options);
        glsl_compiler.build_dummy_sampler_for_combined_images();
        glsl_compiler.build_combined_image_samplers();

        // here need to set up bindings for generated combined image samplers
        // they should be the same as they were in hlsl code
        const auto& combined_image_samplers = glsl_compiler.get_combined_image_samplers();
        const auto& separate_images = glsl_compiler.get_shader_resources().separate_images;

        for (const auto& image : combined_image_samplers)
        {
            // Find texture that was used to create this combined image sampler
            const auto& separate_image = 
                std::find_if(std::begin(separate_images), std::end(separate_images),
                [&](const spirv_cross::Resource& img)
                {
                    return img.id == image.image_id;
                }
            );
            if (separate_image != std::end(separate_images))
            {
                // Using texture name find resource from shader reflection
                // that store correct binding and set
                std::string_view texture_name(separate_image->name);
                const auto& resources = new_shader->resources;
                const auto& resource = std::find_if(resources.begin(), resources.end(),
                    [&](const yar_shader_resource& res)
                    {
                        return res.name == texture_name;
                    }
                );
                if (resource != resources.end())
                {
                    const uint32_t binding = resource->binding;
                    const uint32_t set = resource->set;
                    const spv::Decoration dec_binding = spv::Decoration::DecorationBinding;
                    const spv::Decoration dec_set = spv::Decoration::DecorationDescriptorSet;
                    glsl_compiler.set_name(image.combined_id, texture_name.data());
                    glsl_compiler.set_decoration(image.combined_id, dec_binding, binding);
                    glsl_compiler.set_decoration(image.combined_id, dec_set, set);
                }
            }

        }

        std::string glsl_code;
        try {
            glsl_code = glsl_compiler.compile();
            std::cout << "Generated GLSL code: \n" << glsl_code << std::endl;
        }
        catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << std::endl;
        }

        const char* src = glsl_code.c_str();
        *gl_shader = glCreateShaderProgramv(gl_stage, 1, &src);
        
        GLint status;
        glGetProgramiv(*gl_shader, GL_LINK_STATUS, &status);
        if (status == GL_FALSE) {
            GLint log_length;
            glGetProgramiv(*gl_shader, GL_INFO_LOG_LENGTH, &log_length);
            std::string log(log_length, ' ');
            glGetShaderInfoLog(*gl_shader, log_length, &log_length, &log[0]);
            std::cerr << "yar_shader compilation error: " << log << std::endl;
            glDeleteProgram(*gl_shader);
        }

        glProgramParameteri(*gl_shader, GL_PROGRAM_SEPARABLE, GL_TRUE);
    }
}

void gl_addDescriptorSet(yar_descriptor_set_desc* desc, yar_descriptor_set** set)
{
    yar_descriptor_set* new_set = (yar_descriptor_set*)std::malloc(sizeof(yar_descriptor_set));
    if (new_set == nullptr)
        return;

    new_set->update_freq = desc->update_freq;
    new_set->max_set = desc->max_sets;
    
    auto gl_shader = reinterpret_cast<yar_gl_shader*>(desc->shader);

    std::vector<yar_shader_resource> tmp;
    std::copy_if(gl_shader->resources.begin(), gl_shader->resources.end(),
        std::back_inserter(tmp),
        [=](yar_shader_resource& resource) {
            return resource.set == new_set->update_freq;
        });
    new (&new_set->descriptors) std::set<yar_shader_resource>(tmp.begin(), tmp.end());
    new (&new_set->infos) std::vector<std::vector<yar_descriptor_info>>(new_set->max_set);

    *set = new_set;
}

void gl_addPipeline(yar_pipeline_desc* desc, yar_pipeline** pipeline)
{
    yar_gl_pipeline* new_pipeline = static_cast<yar_gl_pipeline*>(
        std::calloc(1, sizeof(yar_gl_pipeline))
    );
    *pipeline = &new_pipeline->pipeline;
    
    new_pipeline->pipeline.type = desc->type;
    new_pipeline->shader = reinterpret_cast<yar_gl_shader*>(desc->shader);
    glGenProgramPipelines(1, &new_pipeline->program_pipeline);
    for (size_t i = 0; i < yar_shader_stage_max; ++i)
    {
        yar_shader_stage stage_mask = (yar_shader_stage)(1 << i);
        if (stage_mask != (new_pipeline->shader->shader.stages & stage_mask))
            continue;
        
        GLbitfield stage;
        GLuint* gl_shader = nullptr;
        switch (stage_mask)
        {
        case yar_shader_stage_vert:
            stage = GL_VERTEX_SHADER_BIT;
            gl_shader = &new_pipeline->shader->vs;
            break;
        case yar_shader_stage_pixel:
            stage = GL_FRAGMENT_SHADER_BIT;
            gl_shader = &new_pipeline->shader->ps;
            break;
        case yar_shader_stage_geom:
            stage = GL_GEOMETRY_SHADER_BIT;
            gl_shader = &new_pipeline->shader->gs;
            break;
        case yar_shader_stage_comp:
            stage = GL_COMPUTE_SHADER_BIT;
            gl_shader = &new_pipeline->shader->cs;
            break;
        case yar_shader_stage_none:
        case yar_shader_stage_max:
        default:
            // error
            break;
        }

        glUseProgramStages(new_pipeline->program_pipeline, stage, *gl_shader);
    }

    if (desc->type != yar_pipeline_type_compute)
    {
        new_pipeline->fill_mode = util_get_gl_fill_mode(desc->rasterizer_state.fill_mode);
        new_pipeline->cull_mode = util_get_gl_cull_mode(desc->rasterizer_state.cull_mode);
        new_pipeline->cull_enable = new_pipeline->cull_mode;
        new_pipeline->front_counter_clockwise = desc->rasterizer_state.front_counter_clockwise;
        new_pipeline->depth_write = desc->depth_stencil_state.depth_write;

        new_pipeline->depth_enable = desc->depth_stencil_state.depth_enable;
        if (new_pipeline->depth_enable)
        {
            new_pipeline->depth_func = util_get_gl_depth_stencil_func(desc->depth_stencil_state.depth_func);
        }

        new_pipeline->stencil_enable = desc->depth_stencil_state.stencil_enable;
        if (new_pipeline->stencil_enable)
        {
            new_pipeline->stencil_func = util_get_gl_depth_stencil_func(desc->depth_stencil_state.stencil_func);
            new_pipeline->fail = desc->depth_stencil_state.sfail;
            new_pipeline->zfail = desc->depth_stencil_state.dpfail;
            new_pipeline->zpass = desc->depth_stencil_state.dppass;
        }

        new_pipeline->blend_enable = desc->blend_state.blend_enable;
        if (new_pipeline->blend_enable)
        {
            new_pipeline->src_factor = util_get_gl_blend_factor(desc->blend_state.src_factor);
            new_pipeline->dst_factor = util_get_gl_blend_factor(desc->blend_state.dst_factor);
            new_pipeline->src_alpha_factor = util_get_gl_blend_factor(desc->blend_state.src_alpha_factor);
            new_pipeline->dst_alpha_factor = util_get_gl_blend_factor(desc->blend_state.dst_alpha_factor);
            new_pipeline->rgb_equation = util_get_gl_blend_equation(desc->blend_state.op);
            new_pipeline->alpha_equation = util_get_gl_blend_equation(desc->blend_state.alpha_op);
        }

        GLuint& vao = new_pipeline->vao;
        glCreateVertexArrays(1, &vao);
        for (int i = 0; i < desc->vertex_layout.attrib_count; ++i)
        {
            yar_gl_format_info fi = util_get_gl_format_info(desc->vertex_layout.attribs[i].format);
            GLint size = fi.attrib_size;
            GLenum type = fi.type;
            GLboolean normalize = fi.attrib_normalized;
            GLuint offset = desc->vertex_layout.attribs[i].offset;
            GLuint binding = desc->vertex_layout.attribs[i].binding;

            if (fi.format == GL_RED_INTEGER || fi.format == GL_RG_INTEGER ||
                fi.format == GL_RGB_INTEGER || fi.format == GL_RGBA_INTEGER)
                glVertexArrayAttribIFormat(vao, i, size, type, offset);
            else
                glVertexArrayAttribFormat(vao, i, size, type, normalize, offset);
            
            glVertexArrayAttribBinding(vao, i, binding);
            glEnableVertexArrayAttrib(vao, i);
        }

        new_pipeline->topology = util_get_gl_topology(desc->topology);
    }
}

void gl_addQueue([[maybe_unused]] yar_cmd_queue_desc* desc, yar_cmd_queue** queue)
{
    yar_cmd_queue* new_queue = (yar_cmd_queue*)std::malloc(sizeof(yar_cmd_queue));
    if (new_queue == nullptr)
        return;

    *queue = new_queue;
}

void gl_addCmdAllocator(yar_cmd_allocator_desc* desc, yar_cmd_allocator** allocator)
{
    yar_cmd_allocator* new_allocator = (yar_cmd_allocator*)std::malloc(sizeof(yar_cmd_allocator));
    if (new_allocator == nullptr)
        return;

    new_allocator->queue = desc->queue;

    *allocator = new_allocator;
}

void gl_addCmd(yar_cmd_buffer_desc* desc, yar_cmd_buffer** cmd)
{
    yar_gl_cmd_buffer* new_cmd = static_cast<yar_gl_cmd_buffer*>(
        std::calloc(1, sizeof(yar_gl_cmd_buffer))
    );
    *cmd = &new_cmd->cmd;
    
    new (&new_cmd->commands) std::vector<yar_command>();

    if (desc->use_push_constant)
    {
        yar_push_constant* new_pc = 
            (yar_push_constant*)std::malloc(sizeof(yar_push_constant));
        if (new_pc == nullptr)
            return;
            
        yar_buffer_desc pc_desc{};
        pc_desc.size = desc->pc_desc->size;
        pc_desc.flags = yar_buffer_flag_dynamic;
        add_buffer(&pc_desc, &new_pc->buffer);

        auto gl_shader = reinterpret_cast<yar_gl_shader*>(desc->pc_desc->shader);
        const auto& descriptors = gl_shader->resources;
        std::string_view name(desc->pc_desc->name);
        auto pc_reflection = std::find_if(
            descriptors.begin(), descriptors.end(),
            [&](const yar_shader_resource& res) {return res.name == name; }
        );

        if (pc_reflection != descriptors.end())
        {
            new_pc->binding = pc_reflection->binding;
        }

        new_pc->size = desc->pc_desc->size;
        new_cmd->push_constant = new_pc;
    }

    glCreateFramebuffers(1, &new_cmd->fbo);
}

void gl_addFence(yar_fence_desc* desc, yar_fence** fence)
{
    yar_gl_fence* new_fence = static_cast<yar_gl_fence*>(
        std::calloc(1, sizeof(yar_gl_fence))
    );

    *fence = &new_fence->fence;
    new(&new_fence->fence_queue) std::queue<gl_fence_value>();
}

// ======================================= //
//            Remove Functions             //
// ======================================= //

// Several of these structs are raw malloc/calloc blocks with C++ members
// placement-new'd into them (vectors, sets, std::function). Those members have
// to be destroyed by hand before the block goes back to the allocator,
// otherwise their heap storage leaks even though the struct itself is freed.

void gl_removeBuffer(yar_buffer* buffer)
{
    if (buffer == nullptr)
        return;

    glDeleteBuffers(1, &buffer->id);
    std::free(buffer);
}

void gl_removeTexture(yar_texture* texture)
{
    if (texture == nullptr)
        return;

    auto gl_texture = reinterpret_cast<yar_gl_texture*>(texture);

    if (gl_texture->type == yar_gl_texture_type::yar_type_renderbuffer)
        glDeleteRenderbuffers(1, &gl_texture->id);
    else
        glDeleteTextures(1, &gl_texture->id);

    std::free(gl_texture);
}

void gl_removeRenderTarget(yar_render_target* rt)
{
    if (rt == nullptr)
        return;

    // gl_addRenderTarget created this texture, so it owns it
    gl_removeTexture(rt->texture);
    std::free(rt);
}

void gl_removeSwapChain(yar_swapchain* swapchain)
{
    if (swapchain == nullptr)
        return;

    auto gl_swapchain = reinterpret_cast<yar_gl_swapchain*>(swapchain);

    for (uint32_t i = 0; i < swapchain->buffer_count; ++i)
        gl_removeRenderTarget(swapchain->render_targets[i]);
    std::free(swapchain->render_targets);

    glDeleteFramebuffers(1, &gl_swapchain->fbo);
    std::free(gl_swapchain);
}

void gl_removeSampler(yar_sampler* sampler)
{
    if (sampler == nullptr)
        return;

    glDeleteSamplers(1, &sampler->id);
    std::free(sampler);
}

void gl_removeShader(yar_shader* shader)
{
    if (shader == nullptr)
        return;

    auto gl_shader = reinterpret_cast<yar_gl_shader*>(shader);

    // Each stage is its own separable program from glCreateShaderProgramv.
    // The struct is calloc'd, so stages that were never built are still zero.
    const GLuint programs[] = { gl_shader->vs, gl_shader->ps, gl_shader->gs, gl_shader->cs };
    for (GLuint program : programs)
    {
        if (program)
            glDeleteProgram(program);
    }

    using ShaderResources = std::vector<yar_shader_resource>;
    gl_shader->resources.~ShaderResources();

    std::free(gl_shader);
}

void gl_removeDescriptorSet(yar_descriptor_set* set)
{
    if (set == nullptr)
        return;

    // The set only points at buffers, textures and samplers it was updated
    // with, it never created them, so nothing here is removed.
    using Descriptors = std::set<yar_shader_resource>;
    using Infos = std::vector<std::vector<yar_descriptor_info>>;
    set->descriptors.~Descriptors();
    set->infos.~Infos();

    std::free(set);
}

void gl_removePipeline(yar_pipeline* pipeline)
{
    if (pipeline == nullptr)
        return;

    auto gl_pipeline = reinterpret_cast<yar_gl_pipeline*>(pipeline);

    glDeleteProgramPipelines(1, &gl_pipeline->program_pipeline);

    // Compute pipelines never build a vao, and the shader belongs to whoever
    // called add_shader, not to the pipeline
    if (gl_pipeline->vao)
        glDeleteVertexArrays(1, &gl_pipeline->vao);

    std::free(gl_pipeline);
}

void gl_removeQueue(yar_cmd_queue* queue)
{
    if (queue == nullptr)
        return;

    std::free(queue);
}

void gl_removeCmd(yar_cmd_buffer* cmd)
{
    if (cmd == nullptr)
        return;

    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);

    if (gl_cmd->push_constant)
    {
        gl_removeBuffer(gl_cmd->push_constant->buffer);
        std::free(gl_cmd->push_constant);
    }

    glDeleteFramebuffers(1, &gl_cmd->fbo);

    using Commands = std::vector<yar_command>;
    gl_cmd->commands.~Commands();

    std::free(gl_cmd);
}

void gl_removeCmdAllocator(yar_cmd_allocator* allocator)
{
    if (allocator == nullptr)
        return;
    std::free(allocator);
}

void gl_removeFence(yar_fence* fence)
{
    if (fence == nullptr)
        return;

    auto* gl_fence = reinterpret_cast<yar_gl_fence*>(fence);
    auto& queue = gl_fence->fence_queue;
    while (!queue.empty())
    {
        glDeleteSync(queue.front().sync);
        queue.pop();
    }

    std::destroy_at(&gl_fence->fence_queue);
    std::free(gl_fence);
}

void* gl_mapBuffer(yar_buffer* buffer)
{
    GLenum map_access = util_buffer_flags_to_map_access(buffer->flags);
    return glMapNamedBuffer(buffer->id, map_access);
}

void gl_unmapBuffer(yar_buffer* buffer)
{
    glUnmapNamedBuffer(buffer->id);
}

void gl_updateDescriptorSet(yar_update_descriptor_set_desc* desc, yar_descriptor_set* set)
{
    // In case in opengl we don't need to actually
    // update descriptor set with data
    // we just going to save descriptor ids in vectors
    if (desc->index > set->max_set)
        return; // alert

    uint32_t index = desc->index;
    set->infos[index] = std::move(desc->infos);
}

void gl_acquireNextImage(yar_swapchain* swapchain, uint32_t& swapchain_index)
{
    auto gl_swapchain = reinterpret_cast<yar_gl_swapchain*>(swapchain);
    swapchain_index = swapchain->buffer_index % swapchain->buffer_count;
    auto rt = swapchain->render_targets[swapchain_index];
    auto gl_texture = reinterpret_cast<yar_gl_texture*>(rt->texture);
    glNamedFramebufferRenderbuffer(gl_swapchain->fbo,
        GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, gl_texture->id);
}

void gl_resetCmdAllocator(yar_cmd_allocator* allocator)
{
}

void gl_beginCmd(yar_cmd_buffer* cmd)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.clear();
}

void gl_cmdBindPipeline(yar_cmd_buffer* cmd, yar_pipeline* pipeline)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        yar_gl_pipeline* gl_pipeline = reinterpret_cast<yar_gl_pipeline*>(pipeline);

        glBindProgramPipeline(gl_pipeline->program_pipeline);

        if (gl_pipeline->pipeline.type != yar_pipeline_type_compute)
        {
            if (gl_pipeline->depth_enable)
            {
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(gl_pipeline->depth_func);
            }
            else
            {
                glDisable(GL_DEPTH_TEST);
            }

            if (gl_pipeline->depth_write)
            {
                glDepthMask(GL_TRUE);
            }
            else
            {
                glDepthMask(GL_FALSE);
            }

            if (gl_pipeline->stencil_enable)
            {
                glEnable(GL_STENCIL_TEST);
                // Ref and Mask usually 1 and 0xFF 
                glStencilFunc(gl_pipeline->stencil_func, 1, 0xFF);
                glStencilOp(gl_pipeline->fail, gl_pipeline->zfail, gl_pipeline->zpass);
            }
            else
            {
                glDisable(GL_STENCIL_TEST);
            }

            if (gl_pipeline->blend_enable)
            {
                glEnable(GL_BLEND);
                glBlendFuncSeparate(gl_pipeline->src_factor, gl_pipeline->dst_factor,
                    gl_pipeline->src_alpha_factor, gl_pipeline->dst_alpha_factor);
                glBlendEquationSeparate(gl_pipeline->rgb_equation, gl_pipeline->alpha_equation);
            }
            else
            {
                glDisable(GL_BLEND);
            }

            glPolygonMode(GL_FRONT_AND_BACK, gl_pipeline->fill_mode);
            if (gl_pipeline->cull_enable)
            {
                glEnable(GL_CULL_FACE);
                glCullFace(gl_pipeline->cull_mode);
            }
            else
            {
                glDisable(GL_CULL_FACE);
            }

            gl_pipeline->front_counter_clockwise ? glFrontFace(GL_CCW) : glFrontFace(GL_CW);

            yar_gl_cmd_buffer* gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
            gl_cmd->vao = gl_pipeline->vao;
            gl_cmd->topology = gl_pipeline->topology;
        }
    });
}

void gl_cmdBindDescriptorSet(yar_cmd_buffer* cmd, yar_descriptor_set* set, uint32_t index)
{
    if (index > set->max_set)
        return;

    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        for (const auto& descriptor : set->descriptors)
        {
            const auto& infos = set->infos[index];
            if (descriptor.type & yar_resource_type_cbv)
            {
                const auto& info_iter = std::find_if(infos.begin(), infos.end(),
                    [&](const yar_descriptor_info& info)
                    {
                        return std::holds_alternative<yar_buffer*>(info.descriptor)
                            && info.name == descriptor.name;
                    }
                );

                if (info_iter != infos.end())
                {
                    const yar_buffer* buffer = std::get<yar_buffer*>(info_iter->descriptor);
                    glBindBufferBase(GL_UNIFORM_BUFFER, descriptor.binding, buffer->id);
                }
            }

            if (descriptor.type & yar_resource_type_texture_srv)
            {
                using CombTextureSampler = yar_descriptor_info::yar_combined_texture_sample;
                const auto& info_iter = std::find_if(infos.begin(), infos.end(),
                    [&](const yar_descriptor_info& info)
                    {
                        return 
                            std::holds_alternative<CombTextureSampler>(info.descriptor) 
                            && info.name == descriptor.name;
                    }
                );

                if (info_iter != infos.end())
                {
                    const auto& comb = std::get<CombTextureSampler>(info_iter->descriptor);
                    const auto& sampler_iter = std::find_if(infos.begin(), infos.end(),
                        [&](const yar_descriptor_info& info)
                        {
                            return
                                std::holds_alternative<yar_sampler*>(info.descriptor)
                                && info.name == comb.sampler_name;
                        }
                    );
                    if (sampler_iter != infos.end())
                    {
                        const yar_sampler* sampler = std::get<yar_sampler*>(sampler_iter->descriptor);
                        const yar_gl_texture* texture = reinterpret_cast<yar_gl_texture*>(comb.texture);
                        glBindTextureUnit(descriptor.binding, texture->id);
                        // In OpenGL in case of it use CombinedTextureSampler
                        // binding point for sampler should be equal to texture binding point
                        glBindSampler(descriptor.binding, sampler->id);
                    }
                    else
                    {
                        // alert we have no sampler for texture
                    }
                }
                else
                {
                    // alert we have no texture with this name
                }
            }

            // TODO: properly set up UAV
            if (descriptor.type & yar_resource_type_texture_uav)
            {
                const auto& info_iter = std::find_if(infos.begin(), infos.end(),
                    [&](const yar_descriptor_info& info)
                    {
                        return std::holds_alternative<yar_texture*>(info.descriptor)
                            && info.name == descriptor.name;
                    }
                );

                if (info_iter != infos.end())
                {
                    const yar_gl_texture* uav = reinterpret_cast<yar_gl_texture*>(
                        std::get<yar_texture*>(info_iter->descriptor)
                    );
                    glBindImageTexture(0, uav->id, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
                }
            }

            if (descriptor.type & (yar_resource_type_buffer_srv | yar_resource_type_buffer_uav))
            {
                const auto& info_iter = std::find_if(infos.begin(), infos.end(),
                    [&](const yar_descriptor_info& info)
                    {
                        return std::holds_alternative<yar_buffer*>(info.descriptor)
                            && info.name == descriptor.name;
                    }
                );

                if (info_iter != infos.end())
                {
                    const yar_buffer* buffer = std::get<yar_buffer*>(info_iter->descriptor);
                    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, descriptor.binding, buffer->id);
                }
            }
        }
    });
}

void gl_cmdBindVertexBuffer(yar_cmd_buffer* cmd, yar_buffer* buffer, uint32_t count, uint32_t offset, uint32_t stride)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        GLuint vao = gl_cmd->vao;
        glVertexArrayVertexBuffer(vao, 0, buffer->id, offset, stride);
    });
}

void gl_cmdBindIndexBuffer(yar_cmd_buffer* cmd, yar_buffer* buffer)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
        GLuint vao = gl_cmd->vao;

        glVertexArrayElementBuffer(vao, buffer->id);
    });
}

void gl_cmdBindPushConstant(yar_cmd_buffer* cmd, void* data)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);

    uint32_t size = gl_cmd->push_constant->size;
    uint32_t pc_id = gl_cmd->push_constant->buffer->id;
    uint32_t binding = gl_cmd->push_constant->binding;
    std::vector<uint8_t> data_copy((uint8_t*)data, (uint8_t*)data + size);
    
    gl_cmd->commands.push_back([=]() {
        glNamedBufferSubData(pc_id, 0, size, data_copy.data());
        glBindBufferBase(GL_UNIFORM_BUFFER, binding, pc_id);
    });
}

void gl_cmdBeginRenderPass(yar_cmd_buffer* cmd, yar_render_pass_desc* desc)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        uint8_t color_attachment_count = desc->color_attachment_count;
        for (size_t i = 0; i < color_attachment_count; ++i)
        {
            yar_render_target* target = desc->color_attachments[i].target;
            auto gl_texture = reinterpret_cast<yar_gl_texture*>(target->texture);

            if (gl_texture->type == yar_gl_texture_type::yar_type_texture)
            {
                glNamedFramebufferTexture(gl_cmd->fbo,
                    GL_COLOR_ATTACHMENT0 + i, gl_texture->id, 0);
            }
            else
            {
                glNamedFramebufferRenderbuffer(gl_cmd->fbo,
                    GL_COLOR_ATTACHMENT0 + i, GL_RENDERBUFFER, gl_texture->id);
            }
        }

        yar_render_target* ds_target = desc->depth_stencil_attachment.target;
        if (ds_target)
        {
            auto gl_ds_texture = reinterpret_cast<yar_gl_texture*>(ds_target->texture);

            // TODO: add separate for depth and stencil
            if (gl_ds_texture->type == yar_gl_texture_type::yar_type_texture)
            {
                if (gl_ds_texture->common.format)
                    glNamedFramebufferTexture(gl_cmd->fbo,
                        GL_DEPTH_ATTACHMENT, gl_ds_texture->id, 0);
            }
            else
            {
                glNamedFramebufferRenderbuffer(gl_cmd->fbo,
                    GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, gl_ds_texture->id);
            }
        }

        GLenum bufs[kMaxColorAttachments];
        if (color_attachment_count)
        {
            for (uint8_t i = 0; i < color_attachment_count; ++i)
                bufs[i] = GL_COLOR_ATTACHMENT0 + i;
            glNamedFramebufferDrawBuffers(gl_cmd->fbo, color_attachment_count, bufs);
        }
        else
        {
            glNamedFramebufferDrawBuffers(gl_cmd->fbo, 0, nullptr);
            glNamedFramebufferReadBuffer(gl_cmd->fbo, GL_NONE);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, gl_cmd->fbo);
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            printf("Framebuffer incomplete: 0x%x\n", status);
        }


        // We must allow to write into depth buffer before clear
        glDepthMask(GL_TRUE); 
        // TODO: add color here
        glClearColor(0.0f, 0.5f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    });
}

void gl_cmdEndRenderPass(yar_cmd_buffer* cmd)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    });
}

void gl_cmdDraw(yar_cmd_buffer* cmd, uint32_t first_vertex, uint32_t count)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        GLuint vao = gl_cmd->vao;
        GLenum topology = gl_cmd->topology;

        glBindVertexArray(vao);
        glDrawArrays(topology, first_vertex, count);

        if (gl_cmd->scissor_enabled)
        {
            glDisable(GL_SCISSOR_TEST);
            gl_cmd->scissor_enabled = false;
        }
    });
}

void gl_cmdDrawIndexed(yar_cmd_buffer* cmd, uint32_t index_count, yar_index_type type, uint32_t first_index, uint32_t first_vertex)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        GLuint vao = gl_cmd->vao;
        GLenum topology = gl_cmd->topology;
        GLenum gl_type = util_get_gl_index_type(type);
        GLsizei index_stride = util_get_gl_index_stride(type);

        const void* index_offset = reinterpret_cast<const void*>(
            static_cast<uintptr_t>(first_index * index_stride)
        );

        glBindVertexArray(vao);
        glDrawElementsBaseVertex(topology, index_count, gl_type, index_offset, first_vertex);

        if (gl_cmd->scissor_enabled)
        {
            glDisable(GL_SCISSOR_TEST);
            gl_cmd->scissor_enabled = false;
        }
    });
}

void gl_cmdDispatch(yar_cmd_buffer* cmd, uint32_t num_group_x, uint32_t num_group_y, uint32_t num_group_z)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        glDispatchCompute(num_group_x, num_group_y, num_group_z);
        // TODO: there is probably should be separate function for barriers
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
    });
}

void gl_cmdUpdateBuffer(yar_cmd_buffer* cmd, yar_buffer* buffer, size_t offset, size_t size, void* data)
{
    // HACK HACK HACK
    std::vector<uint8_t> data_copy((uint8_t*)data, (uint8_t*)data + size);

    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        glNamedBufferSubData(buffer->id, offset, size, data_copy.data());
    });
}

void gl_cmdSetViewport(yar_cmd_buffer* cmd, uint32_t width, uint32_t height)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        glViewport(0, 0, width, height);
    });
}

void gl_cmdSetScissor(yar_cmd_buffer* cmd, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);
    gl_cmd->commands.push_back([=]() {
        gl_cmd->scissor_enabled = true;
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, y, width, height);
    });
}

void gl_endCmd(yar_cmd_buffer* cmd)
{

}

void gl_queueSubmit(yar_cmd_queue* queue, yar_queue_submit_desc* desc)
{
    for (uint32_t i = 0; i < desc->cmd_count; ++i)
    {
        auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(desc->cmds[i]);
        for (auto& command : gl_cmd->commands)
        {
            command();
        }
    }

    for (uint32_t i = 0; i < desc->signal_count; ++i)
    {
        auto* gl_fence = reinterpret_cast<yar_gl_fence*>(desc->signal_fences[i].fence);
        GLsync fence_sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        gl_fence->fence_queue.push({ desc->signal_fences[i].value, fence_sync});
    }
}

void gl_queuePresent(yar_cmd_queue* queue, yar_queue_present_desc* desc)
{
    auto set_vsync = get_swap_interval_func();
    auto swap = get_swap_buffers_func();

    set_vsync(desc->swapchain->vsync);

    auto swapchain = desc->swapchain;
    auto gl_swapchain = reinterpret_cast<yar_gl_swapchain*>(swapchain);
    uint32_t index = swapchain->buffer_index % swapchain->buffer_count;
    yar_render_target* rt = swapchain->render_targets[index];
    auto gl_rt = reinterpret_cast<yar_gl_texture*>(rt->texture);

    glBindFramebuffer(GL_FRAMEBUFFER, gl_swapchain->fbo);

    if (gl_rt->type == yar_gl_texture_type::yar_type_texture) {
        glNamedFramebufferTexture(gl_swapchain->fbo, GL_COLOR_ATTACHMENT0, gl_rt->id, 0);
    }
    else {
        glNamedFramebufferRenderbuffer(gl_swapchain->fbo, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, gl_rt->id);
    }

    GLenum bufs[1] = { GL_COLOR_ATTACHMENT0 };
    glNamedFramebufferDrawBuffers(gl_swapchain->fbo, 1, bufs);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        printf("swapchain FBO incomplete!\n");
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, gl_swapchain->fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(
        0, 0, rt->width, rt->height,
        0, 0, rt->width, rt->height,
        GL_COLOR_BUFFER_BIT,
        GL_NEAREST
    );

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    swap(gl_swapchain->window_handle);
    swapchain->buffer_index++;

#if defined(YAR_PROFILE_ENABLED)
    gpu_profiler_advance();
#endif
}

uint64_t gl_getFenceValue(yar_fence* fence)
{
    auto* gl_fence = reinterpret_cast<yar_gl_fence*>(fence);
    auto& queue = gl_fence->fence_queue;

    GLint values[1];
    while (!queue.empty())
    {
        gl_fence_value& fv = queue.front();
        glGetSynciv(fv.sync, GL_SYNC_STATUS, 1, nullptr, values);
        if (values[0] == GL_UNSIGNALED)
            break;

        gl_fence->completed_value = std::max(fv.value, gl_fence->completed_value);
        glDeleteSync(fv.sync);
        queue.pop();
    }

    return gl_fence->completed_value;
}

void gl_waitFence(yar_fence* fence, uint64_t value)
{
    auto* gl_fence = reinterpret_cast<yar_gl_fence*>(fence);
    auto& queue = gl_fence->fence_queue;

    GLbitfield flag = GL_SYNC_FLUSH_COMMANDS_BIT;
    while (gl_fence->completed_value < value)
    {
        assert(!queue.empty());

        gl_fence_value& fv = queue.front();
        GLenum result = glClientWaitSync(fv.sync, flag, 1'000'000'000);
        switch (result)
        {
        case GL_ALREADY_SIGNALED:
        case GL_CONDITION_SATISFIED:
        {
            gl_fence->completed_value = std::max(fv.value, gl_fence->completed_value);
            glDeleteSync(fv.sync);
            queue.pop();
            break;
        }
        case GL_TIMEOUT_EXPIRED:
            break;
        case GL_WAIT_FAILED:
        default:
            assert(false);
        }

        flag = 0u;
    }
}

void gl_signalFence(yar_fence* fence, uint64_t value)
{
    auto* gl_fence = reinterpret_cast<yar_gl_fence*>(fence);
    gl_fence->completed_value = value;
}

static void* win32_gl_get_proc(const char* name)
{
    void* proc = (void*)wglGetProcAddress(name);
    if (!proc || proc == (void*)0x1 || proc == (void*)0x2 || proc == (void*)0x3 || proc == (void*)-1)
    {
        static HMODULE opengl32 = LoadLibraryA("opengl32.dll");
        proc = (void*)GetProcAddress(opengl32, name);
    }
    return proc;
}

// Maybe need to add some params to this function in future
bool gl_init_render(yar_device* device)
{
    if (!create_gl_context())
        return false;

    if (!gladLoadGLLoader((GLADloadproc)win32_gl_get_proc))
        return false;

    device->load_shader             = gl_loadShader;
    device->remove_shader_desc      = gl_removeShaderDesc;
    device->begin_update_resource   = gl_beginUpdateResource;
    device->end_update_resource     = gl_endUpdateResource;

    device->add_swapchain           = gl_addSwapChain;
    device->add_buffer              = gl_addBuffer;
    device->add_texture             = gl_addTexture;
    device->add_render_target       = gl_addRenderTarget;
    device->add_sampler             = gl_addSampler;
    device->add_shader              = gl_addShader;
    device->add_descriptor_set      = gl_addDescriptorSet;
    device->add_pipeline            = gl_addPipeline;
    device->add_queue               = gl_addQueue;
    device->add_cmd_allocator       = gl_addCmdAllocator;
    device->add_cmd                 = gl_addCmd;
    device->add_fence               = gl_addFence;
    device->remove_swapchain        = gl_removeSwapChain;
    device->remove_buffer           = gl_removeBuffer;
    device->remove_texture          = gl_removeTexture;
    device->remove_render_target    = gl_removeRenderTarget;
    device->remove_sampler          = gl_removeSampler;
    device->remove_shader           = gl_removeShader;
    device->remove_descriptor_set   = gl_removeDescriptorSet;
    device->remove_pipeline         = gl_removePipeline;
    device->remove_queue            = gl_removeQueue;
    device->remove_cmd              = gl_removeCmd;
    device->remove_cmd_allocator    = gl_removeCmdAllocator;
    device->remove_fence            = gl_removeFence;
    device->map_buffer              = gl_mapBuffer;
    device->unmap_buffer            = gl_unmapBuffer;
    device->update_descriptor_set   = gl_updateDescriptorSet;
    device->acquire_next_image      = gl_acquireNextImage;
    device->reset_cmd_allocator     = gl_resetCmdAllocator;
    device->begin_cmd               = gl_beginCmd;
    device->cmd_bind_pipeline       = gl_cmdBindPipeline;
    device->cmd_bind_descriptor_set = gl_cmdBindDescriptorSet;
    device->cmd_bind_vertex_buffer  = gl_cmdBindVertexBuffer;
    device->cmd_bind_index_buffer   = gl_cmdBindIndexBuffer;
    device->cmd_bind_push_constant  = gl_cmdBindPushConstant;
    device->cmd_begin_render_pass   = gl_cmdBeginRenderPass;
    device->cmd_end_render_pass     = gl_cmdEndRenderPass;
    device->cmd_draw                = gl_cmdDraw;
    device->cmd_draw_indexed        = gl_cmdDrawIndexed;
    device->cmd_dispatch            = gl_cmdDispatch;
    device->cmd_update_buffer       = gl_cmdUpdateBuffer;
    device->cmd_set_viewport        = gl_cmdSetViewport;
    device->cmd_set_scissor         = gl_cmdSetScissor;
    device->end_cmd                 = gl_endCmd;
    device->queue_submit            = gl_queueSubmit;
    device->queue_present           = gl_queuePresent;
    device->get_fence_value         = gl_getFenceValue;
    device->wait_fence              = gl_waitFence;
    device->signal_fence            = gl_signalFence;

#if defined(YAR_PROFILE_ENABLED)
    device->cmd_begin_gpu_scope     = gl_cmdBeginGpuScope;
    device->cmd_end_gpu_scope       = gl_cmdEndGpuScope;
    device->get_gpu_scope_results   = gl_getGpuScopeResults;
#endif

#if _DEBUG
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(util_debug_message_callback, nullptr);
#endif

#if defined(YAR_PROFILE_ENABLED)
    gpu_profiler_init();
#endif

    return true;
}

void gl_terminate_render()
{
#if defined(YAR_PROFILE_ENABLED)
    gpu_profiler_terminate();
#endif

    gl_removeBuffer(staging_buffer);
    staging_buffer = nullptr;

    gl_removeBuffer(pixel_buffer);
    pixel_buffer = nullptr;
}

// ======================================= //
//            GPU Profiler                 //
// ======================================= //

#if defined(YAR_PROFILE_ENABLED)

// Timestamps, not GL_TIME_ELAPSED: only one TIME_ELAPSED query can be active
// at a time, so it cannot nest.
constexpr uint32_t kGpuFrameLatency = 4u;
constexpr double kSmoothAlpha = 0.03;

struct yar_gl_gpu_scope
{
    const char* name;
    uint32_t depth;
    GLuint begin_query;
    GLuint end_query;
};

struct yar_gl_gpu_frame
{
    yar_gl_gpu_scope scopes[kMaxGpuScopes];
    uint32_t count;
    bool submitted;
};

static yar_gl_gpu_frame gpu_frames[kGpuFrameLatency]{};
static uint32_t gpu_record_slot = 0;
static uint32_t gpu_scope_stack[kMaxGpuScopes]{};
static uint32_t gpu_scope_depth = 0;

static yar_gpu_scope_result gpu_results[kMaxGpuScopes]{};
static uint32_t gpu_result_count = 0;
static bool gpu_profiler_ready = false;

static void gpu_profiler_init()
{
    for (auto& frame : gpu_frames)
    {
        for (auto& scope : frame.scopes)
        {
            glCreateQueries(GL_TIMESTAMP, 1, &scope.begin_query);
            glCreateQueries(GL_TIMESTAMP, 1, &scope.end_query);
        }
    }

    gpu_profiler_ready = true;
}

static void gpu_profiler_terminate()
{
    if (!gpu_profiler_ready)
        return;

    for (auto& frame : gpu_frames)
    {
        for (auto& scope : frame.scopes)
        {
            glDeleteQueries(1, &scope.begin_query);
            glDeleteQueries(1, &scope.end_query);
        }
        frame.count = 0;
        frame.submitted = false;
    }

    gpu_record_slot = 0;
    gpu_scope_depth = 0;
    gpu_result_count = 0;
    gpu_profiler_ready = false;
}

static void gpu_profiler_resolve(const yar_gl_gpu_frame& frame)
{
    if (frame.count == 0)
        return;

    // Never block: if the oldest frame is not done, keep the previous numbers.
    GLuint available = 0;
    glGetQueryObjectuiv(frame.scopes[frame.count - 1].end_query,
        GL_QUERY_RESULT_AVAILABLE, &available);
    if (!available)
        return;

    for (uint32_t i = 0; i < frame.count; ++i)
    {
        GLuint64 begin_ns = 0;
        GLuint64 end_ns = 0;
        glGetQueryObjectui64v(frame.scopes[i].begin_query, GL_QUERY_RESULT, &begin_ns);
        glGetQueryObjectui64v(frame.scopes[i].end_query, GL_QUERY_RESULT, &end_ns);

        const double ms = end_ns >= begin_ns
            ? double(end_ns - begin_ns) / 1000000.0
            : 0.0;

        yar_gpu_scope_result& result = gpu_results[i];
        const bool changed = result.name != frame.scopes[i].name;
        result.name = frame.scopes[i].name;
        result.depth = frame.scopes[i].depth;
        result.ms = (changed || result.ms <= 0.0)
            ? ms
            : result.ms + (ms - result.ms) * kSmoothAlpha;
    }

    gpu_result_count = frame.count;
}

// Runs once per frame from gl_queuePresent, after the swap.
static void gpu_profiler_advance()
{
    if (!gpu_profiler_ready)
        return;

    yar_gl_gpu_frame& current = gpu_frames[gpu_record_slot];
    current.submitted = current.count > 0;

    gpu_record_slot = (gpu_record_slot + 1) % kGpuFrameLatency;

    yar_gl_gpu_frame& next = gpu_frames[gpu_record_slot];
    if (next.submitted)
        gpu_profiler_resolve(next);

    next.count = 0;
    next.submitted = false;
    gpu_scope_depth = 0;
}

void gl_cmdBeginGpuScope(yar_cmd_buffer* cmd, const char* name)
{
    if (!gpu_profiler_ready)
        return;

    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);

    yar_gl_gpu_frame& frame = gpu_frames[gpu_record_slot];
    if (frame.count >= kMaxGpuScopes || gpu_scope_depth >= kMaxGpuScopes)
        return;

    const uint32_t index = frame.count++;
    frame.scopes[index].name = name;
    frame.scopes[index].depth = gpu_scope_depth;
    gpu_scope_stack[gpu_scope_depth++] = index;

    const GLuint query = frame.scopes[index].begin_query;
    gl_cmd->commands.push_back([=]() {
        glQueryCounter(query, GL_TIMESTAMP);
    });
}

void gl_cmdEndGpuScope(yar_cmd_buffer* cmd)
{
    if (!gpu_profiler_ready || gpu_scope_depth == 0)
        return;

    auto gl_cmd = reinterpret_cast<yar_gl_cmd_buffer*>(cmd);

    const uint32_t index = gpu_scope_stack[--gpu_scope_depth];
    const GLuint query = gpu_frames[gpu_record_slot].scopes[index].end_query;
    gl_cmd->commands.push_back([=]() {
        glQueryCounter(query, GL_TIMESTAMP);
    });
}

uint32_t gl_getGpuScopeResults(yar_gpu_scope_result* out, uint32_t max_count)
{
    const uint32_t count = gpu_result_count < max_count ? gpu_result_count : max_count;
    for (uint32_t i = 0; i < count; ++i)
        out[i] = gpu_results[i];

    return count;
}

#endif





