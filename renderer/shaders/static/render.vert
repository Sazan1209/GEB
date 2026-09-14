#version 460
#extension GL_GOOGLE_include_directive : require
#include "static.h"
#include "unpack_attributes_baked.glsl"


layout(location = 0) in vec4 mPosNorm;
layout(location = 1) in vec4 mTexCoordAndTang;

#define FILE render_vert

#include "static.h"

layout(push_constant) uniform FILE__matrixVfW {
  mat4 matrVfW;
};

layout(binding = 0, std430) readonly restrict buffer FILE__matricesWfM {
  mat4 matricesWfM[];
};

layout(binding = 1, std430) readonly restrict buffer FILE__instance_data {
  InstanceData instance_data[];
};


layout(location = 0) out vec3 out_normal;
layout(location = 1) out vec3 out_tangent;
layout(location = 2) out vec2 out_texcoord;
layout(location = 3) out flat uint out_material;


void main(){

  const vec4 mNorm = vec4(decode_normal(floatBitsToUint(mPosNorm.w)), 0.0f);
  const vec4 mTang = vec4(decode_normal(floatBitsToUint(mTexCoordAndTang.z)), 0.0f);
  const mat4 matrWfM = matricesWfM[instance_data[gl_InstanceIndex].transformInd];
  out_normal = (matrWfM * mNorm).xyz;
  out_tangent = (matrWfM * mTang).xyz;
  out_texcoord = mTexCoordAndTang.xy;
  out_material = instance_data[gl_InstanceIndex].materialInd;

  gl_Position = matrVfW * matrWfM * vec4(mPosNorm.xyz, 1.0f);
}
