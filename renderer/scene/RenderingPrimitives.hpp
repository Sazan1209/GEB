#ifndef RENDERINGPRIMITIVES_HPP
#define RENDERINGPRIMITIVES_HPP

#include <vector>
#include <array>
#include <cstdint>
#include <etna/VertexInput.hpp>
#include <glm/glm.hpp>
#include <etna/Buffer.hpp>
#include <etna/Image.hpp>

struct BoundingBox
{
  std::array<float, 3> posMax;
  std::array<float, 3> posMin;

  bool operator==(const BoundingBox& other) const = default;
};

struct Material
{
  static constexpr uint32_t MISSING_INDEX = -1;

  uint32_t albedoIndex = MISSING_INDEX;
  glm::vec4 albedoFactor = {1.0, 1.0, 1.0, 1.0};

  uint32_t metallicRoughnessIndex = MISSING_INDEX;
  float metallicFactor = 1.0;
  float roughnessFactor = 1.0;

  uint32_t normalIndex = MISSING_INDEX;
  float normalScale = 1.0;

  uint32_t occlusionIndex = MISSING_INDEX;
  float occlusionStrength;

  uint32_t emissiveIndex = MISSING_INDEX;
  glm::vec3 emissiveFactor = {0, 0, 0};

};

struct Mesh {
  std::uint32_t vertexOffset;
  std::uint32_t vertexCount;
  std::uint32_t indexOffset;
  std::uint32_t indexCount;

  BoundingBox box;

  bool operator==(const Mesh& other) const = default;
};

namespace std {
template <>
struct hash<Mesh> {
  size_t operator()(const Mesh& val) const {
    size_t res = 0;
    for (auto curr : {val.vertexOffset, val.vertexOffset, val.indexOffset,
                      val.indexCount}) {
      res <<= 1;
      res ^= std::hash<std::uint32_t>()(curr);
    }
    return res;
  }
};
}  // namespace std

struct Instance {
  std::uint32_t transformInd;
  std::uint32_t meshInd;
  std::uint32_t materialInd;
};

struct Vertex
{
  // First 3 floats are position, 4th float is a packed normal
  glm::vec4 positionAndNormal;
  // First 2 floats are tex coords, 3rd is a packed tangent, 4th is padding
  glm::vec4 texCoordAndTangentAndPadding;
};

static_assert(sizeof(Vertex) == sizeof(float) * 8);

struct Texture{
  etna::Image image;
};

struct SceneData
{
  // GPU-only data
  etna::Buffer vertexData;
  etna::Buffer indexData;
  std::vector<etna::Image> textures;

  std::vector<Instance> instances;
  std::vector<Mesh> meshes;
  std::vector<Material> materials;
  std::vector<glm::mat4> transforms;

  etna::VertexByteStreamFormatDescription vertexDesc;
};

#endif // RENDERINGPRIMITIVES_HPP
