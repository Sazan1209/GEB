#ifndef STATIC_H
#define STATIC_H

#include "cpp_glsl_compat.h"

// Structure which holds both the indirect rendering command as well as the appropriate rendering
// info
struct Command {
  shader_uint indexCount;
  shader_uint instanceCount;
  shader_uint firstIndex;
  shader_int vertexOffset;
  shader_uint firstInstance;
};

struct MaterialData {
  shader_uint albedoIndex;
  shader_uint normalIndex;
  shader_uint emissiveIndex;
  shader_uint metallicRoughnessIndex;
  shader_uint occlusionIndex;
  shader_float normalScale;
  shader_float metallicFactor;
  shader_float roughnessFactor;

  shader_vec4 albedoFactor;
  shader_vec3 emissiveFactor;
  shader_float occlusionStrength;
};

struct CommandMeshData {
  shader_vec3 minCoord;
  CPU_ONLY(float padding = -1.0;)
  shader_vec3 maxCoord;
  Command command;
};

struct InstanceData {
  shader_uint transformInd;
  shader_uint meshInd;
  shader_uint materialInd;
};

#endif // STATIC_H
