#ifndef STATICMESHRENDERER_HPP
#define STATICMESHRENDERER_HPP

#include <filesystem>
#include <glm/glm.hpp>
#include <etna/Etna.hpp>

#include <etna/GraphicsPipeline.hpp>
#include <etna/ComputePipeline.hpp>
#include <etna/Image.hpp>
#include <etna/DescriptorSet.hpp>
#include <etna/Sampler.hpp>

class StaticMeshRenderer
{
public:
 ~StaticMeshRenderer();
 void loadScene(std::filesystem::path path);

 void loadShaders();
 void setupPipelines();

 void update(glm::mat4 matrVfW_) { matrVfW = matrVfW_; }

 void prepareForRender(vk::CommandBuffer cmd_buf);
 void renderScene(vk::CommandBuffer cmd_buf);

private:
  void createDescSet();
  // Offsets and sizes are in 32-bit words, not bytes
  void accumulate(vk::CommandBuffer cmd_buf, etna::Buffer& values,
                  size_t buff_size, size_t offset = 0, size_t stride = 1);
  void accumulateDispatch(vk::CommandBuffer cmd_buf, etna::Buffer& values,
                          size_t buff_size, size_t offset, size_t stride);
  void flattenDispatch(vk::CommandBuffer cmd_buf, etna::Buffer& values,
                       size_t buff_size, size_t offset, size_t stride);

  etna::Buffer vertexData;
  etna::Buffer indexData;

  // World from Model transform matrices
  etna::Buffer transformData;

  // Mesh, Material and Transform indices
  // for each instance
  etna::Buffer instanceData;

  // Mesh & indirect draw data
  etna::Buffer commandData;

  // Material data
  etna::Buffer materialData;

  // Buffer for calculating instance
  // positions after culling
  etna::Buffer cullingMask;

  // Buffer to copy instance data to
  // after culling
  etna::Buffer instanceDataCulled;

  etna::ComputePipeline cullInstances;
  etna::ComputePipeline accumInstances;
  etna::ComputePipeline flattenInstances;
  etna::ComputePipeline copyInstances;
  etna::ComputePipeline diffCommands;
  etna::GraphicsPipeline renderPipeline;

  etna::VertexByteStreamFormatDescription vertexDesc;

  std::vector<etna::Image> textures;
  vk::DescriptorPool textureSetPool;
  vk::DescriptorSet textureSet;
  vk::DescriptorSetLayout textureSetLayout;

  glm::mat4 matrVfW{};
  etna::Sampler sampler{etna::Sampler::CreateInfo{.name = "SM_DefaultSampler"}};

  size_t instanceCount;
  size_t commandCount;

  constexpr static size_t MAX_DESCRIPTOR_NUM = 2048;
};

#endif // STATICMESHRENDERER_HPP
