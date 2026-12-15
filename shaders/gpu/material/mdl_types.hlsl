// Types of the MDL SDK's HLSL backend API (MDL_TARGET_CODE_TYPES) for code
// generated with texture derivatives, kMdlTextureSpaces texture spaces, no
// auxiliary output and no DF handle slots.

#pragma once

// Texture results cached by generated init functions (backend option
// num_texture_results; kGpuTextureResults in src/material/program/gpu_program_code.h).
static const int kMdlTextureResults = 16;
// Texture coordinate sets (backend option num_texture_spaces; kMaxTextureSpaces
// in src/material/program/texcoord_sets.h). Set 0 is the mesh's texture
// coordinates; the others are filled up to PRISM_FEATURE_TEXTURE_SPACES and
// are zero beyond.
static const int kMdlTextureSpaces = 4;

struct Derived_float { float val; float dx; float dy; };
struct Derived_float2 { float2 val; float2 dx; float2 dy; };
struct Derived_float3 { float3 val; float3 dx; float3 dy; };
struct Derived_float4 { float4 val; float4 dx; float4 dy; };

struct Shading_state_material {
    float3 normal;
    float3 geom_normal;
    Derived_float3 position;
    float animation_time;
    Derived_float3 text_coords[kMdlTextureSpaces];
    float3 tangent_u[kMdlTextureSpaces];
    float3 tangent_v[kMdlTextureSpaces];
    float4 text_results[kMdlTextureResults];
    uint ro_data_segment_offset;
    float4x4 world_to_object;
    float4x4 object_to_world;
    uint object_id;
    float meters_per_scene_unit;
    uint arg_block_offset;
    float3 view_origin;   // origin of the ray that hit: scene data CAMERA_POSITION
    // The hit triangle, for named primvar lookups (prototype ~0u: none).
    uint primvar_prototype;
    uint primvar_vertex[3];
    float2 primvar_bary;
    // The hit's instance record, for its per-instance primvars (~0u: none).
    uint primvar_instance;
};


struct Bsdf_sample_data {
    float3 ior1;
    float3 ior2;
    float3 k1;
    float3 k2;
    float4 xi;
    float pdf;
    float3 bsdf_over_pdf;
    int event_type;
    int handle;
    int flags;
};

struct Bsdf_evaluate_data {
    float3 ior1;
    float3 ior2;
    float3 k1;
    float3 k2;
    float3 bsdf_diffuse;
    float3 bsdf_glossy;
    float pdf;
    int flags;
};

struct Bsdf_pdf_data {
    float3 ior1;
    float3 ior2;
    float3 k1;
    float3 k2;
    float pdf;
    int flags;
};

struct Bsdf_auxiliary_data {
    float3 ior1;
    float3 ior2;
    float3 k1;
    float3 albedo_diffuse;
    float3 albedo_glossy;
    float3 normal;
    float3 roughness;
    int flags;
};

struct Edf_sample_data {
    float4 xi;
    float3 k1;
    float pdf;
    float3 edf_over_pdf;
    int event_type;
    int handle;
};

struct Edf_evaluate_data {
    float3 k1;
    float cos;
    float3 edf;
    float pdf;
};

struct Edf_pdf_data {
    float3 k1;
    float pdf;
};

struct Edf_auxiliary_data {
    float3 k1;
};

float4x4 identityMatrix()
{
    return float4x4(1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
}

