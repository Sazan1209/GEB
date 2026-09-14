#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <tiny_gltf.h>
#include <etna/BlockingTransferHelper.hpp>

#include "../RenderingPrimitives.hpp"

class SceneLoader
{
public:
  std::optional<SceneData> selectScene(std::filesystem::path path);

private:
  std::optional<tinygltf::Model> loadModel(std::filesystem::path path);

  struct ProcessedMeshes {
    std::vector<Mesh> meshes;
    std::unordered_map<Mesh, size_t> indices;
  };
  ProcessedMeshes processMeshes(const tinygltf::Model& model);

  std::vector<Material> processMaterials(const tinygltf::Model& model);

  struct ProcessedInstTransforms {
    std::vector<Instance> instances;
    std::vector<glm::mat4> matrices;
  };

  ProcessedInstTransforms processInstancesAndTransforms(
      const tinygltf::Model& model,
      const std::unordered_map<Mesh, size_t>& indices);

  struct GpuData {
    etna::Buffer vertexData;
    etna::Buffer indexData;
    std::vector<etna::Image> textures;
  };
  GpuData uploadGpuData(const tinygltf::Model& model) const;

  etna::VertexByteStreamFormatDescription getVertexFormatDescription() const;

private:
  tinygltf::TinyGLTF loader;
};
