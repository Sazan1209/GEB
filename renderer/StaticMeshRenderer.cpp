#include "StaticMeshRenderer.hpp"
#include <etna/Assert.hpp>
#include <etna/BlockingTransferHelper.hpp>
#include <etna/OneShotCmdMgr.hpp>
#include <etna/PipelineManager.hpp>
#include <etna/Profiling.hpp>
#include <etna/Sampler.hpp>
#include "scene/scene_manager/SceneLoader.hpp"
#include "shaders/static/static.h"

static MaterialData makeMaterialData(Material val) {

  return MaterialData{.albedoIndex = val.albedoIndex,
                      .normalIndex = val.normalIndex,
                      .emissiveIndex = val.emissiveIndex,
                      .metallicRoughnessIndex = val.metallicRoughnessIndex,
                      .occlusionIndex = val.occlusionIndex,
                      .normalScale = val.normalScale,
                      .metallicFactor = val.metallicFactor,
                      .roughnessFactor = val.roughnessFactor,
                      .albedoFactor = val.albedoFactor,
                      .emissiveFactor = val.emissiveFactor,
                      .occlusionStrength = val.occlusionStrength};
}

void StaticMeshRenderer::loadScene(std::filesystem::path path) {
  ZoneScopedN("loadStaticData");
  SceneData sceneDesc;
  {
    ZoneScopedN("loadSceneGeometry");
    SceneLoader loader;
    auto maybeSceneDesc = loader.selectScene(path);
    if (!maybeSceneDesc) {
      spdlog::error("Failed to load scene at {}", path.string());
      std::exit(1);
    }
    sceneDesc = std::move(*maybeSceneDesc);
  }
  {
    ZoneScopedN("transferStaticData");
    etna::BlockingTransferHelper transfer(
        etna::BlockingTransferHelper::CreateInfo{
            .stagingSize = 1024 * 1024,
        });
    std::unique_ptr<etna::OneShotCmdMgr> mgr =
        etna::get_context().createOneShotCmdMgr();

    instanceCount = sceneDesc.instances.size();
    commandCount = sceneDesc.meshes.size();
    vertexDesc = sceneDesc.vertexDesc;

    auto& ctx = etna::get_context();

    transformData = ctx.createBuffer(etna::Buffer::CreateInfo{
        .size = sceneDesc.transforms.size() * sizeof(glm::mat4),
        .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                       vk::BufferUsageFlagBits::eTransferDst,
        .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
        .name = "SM_Matrices",
    });
    transfer.uploadBuffer(*mgr, transformData, 0,
                          std::span<const glm::mat4>(sceneDesc.transforms));

    instanceData = ctx.createBuffer(etna::Buffer::CreateInfo{
        .size = sceneDesc.instances.size() * sizeof(Instance),
        .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                       vk::BufferUsageFlagBits::eTransferDst,
        .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
        .name = "SM_Instances",
    });
    instanceDataCulled = ctx.createBuffer(etna::Buffer::CreateInfo{
        .size = sceneDesc.instances.size() * sizeof(Instance),
        .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                       vk::BufferUsageFlagBits::eTransferDst,
        .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
        .name = "SM_Instances",
    });
    cullingMask = ctx.createBuffer(etna::Buffer::CreateInfo{
        .size = (sceneDesc.instances.size() + 1) * sizeof(float),
        .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                       vk::BufferUsageFlagBits::eTransferDst,
        .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
        .name = "SM_Instances",
    });
    transfer.uploadBuffer(*mgr, instanceData, 0,
                          std::span<const Instance>(sceneDesc.instances));

    {
      std::vector<MaterialData> tmp(sceneDesc.materials.size());
      for (size_t i = 0; i < sceneDesc.materials.size(); ++i) {
        tmp[i] = makeMaterialData(sceneDesc.materials[i]);
      }
      materialData = ctx.createBuffer(etna::Buffer::CreateInfo{
          .size = sceneDesc.materials.size() * sizeof(MaterialData),
          .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                         vk::BufferUsageFlagBits::eTransferDst,
          .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
          .name = "SM_Instances",
      });
      transfer.uploadBuffer(*mgr, materialData, 0,
                            std::span<const MaterialData>(tmp));
    }

    {
      std::vector<CommandMeshData> tmp(sceneDesc.meshes.size());
      commandData = ctx.createBuffer(etna::Buffer::CreateInfo{
          .size = sceneDesc.meshes.size() * sizeof(CommandMeshData),
          .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                         vk::BufferUsageFlagBits::eIndirectBuffer |
                         vk::BufferUsageFlagBits::eTransferDst,
          .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
          .name = "SM_Drawcalls",
      });

      for (size_t i = 0; i < sceneDesc.meshes.size(); ++i) {
        auto& src = sceneDesc.meshes[i];
        auto& dst = tmp[i];
        dst.command = {
            .indexCount = src.indexCount,
            .instanceCount = 0,
            .firstIndex = src.indexOffset,
            .vertexOffset = static_cast<int32_t>(src.vertexOffset),
            .firstInstance = 0,
        };
        for (size_t i = 0; i < 3; ++i) {
          dst.maxCoord[i] = src.box.posMax[i];
          dst.minCoord[i] = src.box.posMin[i];
        }
      }
      transfer.uploadBuffer(*mgr, commandData, 0,
                            std::span<const CommandMeshData>(tmp));
    }

    vertexData = std::move(sceneDesc.vertexData);
    indexData = std::move(sceneDesc.indexData);
    textures = std::move(sceneDesc.textures);
  }
  createDescSet();
}

void StaticMeshRenderer::loadShaders() {
  ZoneScoped;
  etna::create_program("accum", {GEB_TARGET_SHADERS_ROOT "accum.comp.spv"});
  etna::create_program("flatten", {GEB_TARGET_SHADERS_ROOT "flatten.comp.spv"});
  etna::create_program("cull_instances",
                       {GEB_TARGET_SHADERS_ROOT "cull_instances.comp.spv"});
  etna::create_program("static_copy",
                       {GEB_TARGET_SHADERS_ROOT "static_copy.comp.spv"});
  etna::create_program("static_diff",
                       {GEB_TARGET_SHADERS_ROOT "static_diff.comp.spv"});
  etna::create_program("render", {GEB_TARGET_SHADERS_ROOT "render.frag.spv",
                                  GEB_TARGET_SHADERS_ROOT "render.vert.spv"});
}

void StaticMeshRenderer::setupPipelines() {
  ZoneScoped;
  auto& pipelineManager = etna::get_context().getPipelineManager();
  etna::VertexShaderInputDescription sceneVertexInputDesc{
      .bindings = {etna::VertexShaderInputDescription::Binding{
          .byteStreamDescription = vertexDesc,
      }},
  };
  renderPipeline =
      pipelineManager.createGraphicsPipeline(
          "render",
          etna::GraphicsPipeline::CreateInfo{
              .vertexShaderInput = sceneVertexInputDesc,
              .rasterizationConfig =
                  vk::PipelineRasterizationStateCreateInfo{
                      .polygonMode = vk::PolygonMode::eFill,
                      .cullMode = vk::CullModeFlagBits::eBack,
                      .frontFace = vk::FrontFace::eCounterClockwise,
                      .lineWidth = 1.f,
                  },
              .blendingConfig =
                  {.attachments =
                       {vk::PipelineColorBlendAttachmentState{
                            .blendEnable = vk::False,
                            .colorWriteMask = vk::ColorComponentFlagBits::eR |
                                              vk::ColorComponentFlagBits::eG |
                                              vk::ColorComponentFlagBits::eB |
                                              vk::ColorComponentFlagBits::eA,
                        },
                        vk::PipelineColorBlendAttachmentState{
                            .blendEnable = vk::False,
                            .colorWriteMask = vk::ColorComponentFlagBits::eR |
                                              vk::ColorComponentFlagBits::eG |
                                              vk::ColorComponentFlagBits::eB |
                                              vk::ColorComponentFlagBits::eA,
                        },
                        vk::PipelineColorBlendAttachmentState{
                            .blendEnable = vk::False,
                            .colorWriteMask = vk::ColorComponentFlagBits::eR |
                                              vk::ColorComponentFlagBits::eG |
                                              vk::ColorComponentFlagBits::eB |
                                              vk::ColorComponentFlagBits::eA,
                        }},
                   .logicOp = vk::LogicOp::eSet},
              .fragmentShaderOutput =
                  {
                      .colorAttachmentFormats =
                          {vk::Format::eR8G8B8A8Srgb,
                           vk::Format::eR8G8B8A8Snorm,
                           vk::Format::eR8G8B8A8Srgb},
                      .depthAttachmentFormat = vk::Format::eD32Sfloat,
                  },
          });
  copyInstances = pipelineManager.createComputePipeline("static_copy", {});
  diffCommands = pipelineManager.createComputePipeline("static_diff", {});
  cullInstances = pipelineManager.createComputePipeline("cull_instances", {});
  accumInstances = pipelineManager.createComputePipeline("accum", {});
  flattenInstances = pipelineManager.createComputePipeline("flatten", {});
}

void StaticMeshRenderer::createDescSet() {
  auto& ctx = etna::get_context();
  auto device = ctx.getDevice();
  {
    vk::DescriptorPoolSize poolSize{
        .type = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = MAX_DESCRIPTOR_NUM,
    };

    vk::DescriptorPoolCreateInfo info{
        .flags = vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind,
        .maxSets = 1,
        .poolSizeCount = 1,
        .pPoolSizes = &poolSize,
    };

    textureSetPool = etna::unwrap_vk_result(device.createDescriptorPool(info));
  }
  {
    auto binding = vk::DescriptorSetLayoutBinding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = MAX_DESCRIPTOR_NUM,
        .stageFlags = vk::ShaderStageFlagBits::eFragment,
        .pImmutableSamplers = nullptr,
    };

    auto bindlessFlags = vk::DescriptorBindingFlags{
        vk::DescriptorBindingFlagBits::ePartiallyBound |
        vk::DescriptorBindingFlagBits::eVariableDescriptorCount};
    auto extendedInfo = vk::DescriptorSetLayoutBindingFlagsCreateInfoEXT{
        .bindingCount = 1,
        .pBindingFlags = &bindlessFlags,
    };

    auto layoutInfo = vk::DescriptorSetLayoutCreateInfo{
        .pNext = &extendedInfo,
        .bindingCount = 1,
        .pBindings = &binding,
    };

    textureSetLayout =
        etna::unwrap_vk_result(device.createDescriptorSetLayout(layoutInfo));
  }
  {
    uint32_t descriptorCount = static_cast<uint32_t>(MAX_DESCRIPTOR_NUM);

    vk::DescriptorSetVariableDescriptorCountAllocateInfo extraInfo{
        .descriptorSetCount = 1,
        .pDescriptorCounts = &descriptorCount,
    };

    vk::DescriptorSetAllocateInfo setAllocInfo{
        .pNext = &extraInfo,
        .descriptorPool = textureSetPool,
        .descriptorSetCount = 1,
        .pSetLayouts = &textureSetLayout,
    };

    textureSet =
        etna::unwrap_vk_result(device.allocateDescriptorSets(setAllocInfo))[0];
  }
  {
    std::vector<vk::DescriptorImageInfo> imageInfos;
    imageInfos.reserve(textures.size());
    for (auto& texture : textures) {
      imageInfos.push_back(vk::DescriptorImageInfo{
          .sampler = sampler.get(),
          .imageView = texture.getView(
              {0, vk::RemainingMipLevels, 0, vk::RemainingArrayLayers, {}, {}}),
          .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
      });
    }

    vk::WriteDescriptorSet write{
        .dstSet = textureSet,
        .dstBinding = 0,
        .dstArrayElement = 0,
        .descriptorCount = static_cast<uint32_t>(textures.size()),
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .pImageInfo = imageInfos.data(),
    };

    device.updateDescriptorSets(1, &write, 0, nullptr);
  }
}

///////////////////////////////////////////////////////////////////////////////

void StaticMeshRenderer::renderScene(vk::CommandBuffer cmd_buf) {
  ETNA_PROFILE_GPU(cmd_buf, renderStatic);
  auto info = etna::get_shader_program("render");
  auto binding0 = transformData.genBinding();
  auto binding1 = instanceDataCulled.genBinding();
  auto binding2 = materialData.genBinding();

  auto set = etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                         {
                                             etna::Binding{0, binding0},
                                             etna::Binding{1, binding1},
                                             etna::Binding{2, binding2},
                                         });
  vk::DescriptorSet vkSet = set.getVkSet();
  auto& pipeline = renderPipeline;
  cmd_buf.bindPipeline(vk::PipelineBindPoint::eGraphics,
                       pipeline.getVkPipeline());
  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                             info.getPipelineLayout(), 0, {vkSet, textureSet},
                             {});
  cmd_buf.bindVertexBuffers(0, {vertexData.get()}, {0});
  cmd_buf.bindIndexBuffer(indexData.get(), 0, vk::IndexType::eUint32);
  cmd_buf.pushConstants<glm::mat4>(
      info.getPipelineLayout(), vk::ShaderStageFlagBits::eVertex, 0, {matrVfW});
  cmd_buf.drawIndexedIndirect(commandData.get(),
                              offsetof(CommandMeshData, command), commandCount,
                              sizeof(CommandMeshData));
}

void StaticMeshRenderer::prepareForRender(vk::CommandBuffer cmd_buf) {
  ETNA_PROFILE_GPU(cmd_buf, staticCull);

  etna::set_state(cmd_buf, cullingMask.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite);
  etna::flush_barriers(cmd_buf);
  // cull
  {
    auto info = etna::get_shader_program("cull_instances");
    auto binding0 = this->commandData.genBinding();
    auto binding1 = this->transformData.genBinding();
    auto binding2 = this->instanceData.genBinding();
    // some indexing magic; cullingMask[0] is always zero
    // to facilitate accumulation
    auto binding3 = this->cullingMask.genBinding(1 * sizeof(float));

    auto set =
        etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                        etna::Binding{1, binding1},
                                        etna::Binding{2, binding2},
                                        etna::Binding{3, binding3},
                                    });

    vk::DescriptorSet vkSet = set.getVkSet();
    auto& pipeline = this->cullInstances;
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         pipeline.getVkPipeline());

    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               pipeline.getVkPipelineLayout(), 0, vkSet, {});

    cmd_buf.pushConstants<glm::mat4>(pipeline.getVkPipelineLayout(),
                                     vk::ShaderStageFlagBits::eCompute, 0,
                                     this->matrVfW);

    // todo remove magic constants
    cmd_buf.dispatch((instanceCount + 63) / 64, 1, 1);
  }
  accumulate(cmd_buf, cullingMask, instanceCount + 1);
  // copy
  {
    etna::set_state(cmd_buf, cullingMask.get(),
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageRead);
    etna::set_state(cmd_buf, commandData.get(),
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite);
    etna::set_state(cmd_buf, instanceDataCulled.get(),
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageWrite);
    etna::flush_barriers(cmd_buf);

    {
      auto info = etna::get_shader_program("static_copy");
      auto binding0 = commandData.genBinding();
      auto binding1 = instanceData.genBinding();
      auto binding2 = cullingMask.genBinding();
      auto binding3 = instanceDataCulled.genBinding();

      auto set =
          etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                      {
                                          etna::Binding{0, binding0},
                                          etna::Binding{1, binding1},
                                          etna::Binding{2, binding2},
                                          etna::Binding{3, binding3},
                                      });

      vk::DescriptorSet vkSet = set.getVkSet();
      auto& pipeline = this->copyInstances;
      cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                           pipeline.getVkPipeline());

      cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                                 pipeline.getVkPipelineLayout(), 0, vkSet, {});
      // todo remove magic constants
      cmd_buf.dispatch((instanceCount + 63) / 64, 1, 1);
    }
  }
  // diff
  {
    etna::set_state(cmd_buf, commandData.get(),
                    vk::PipelineStageFlagBits2::eComputeShader,
                    vk::AccessFlagBits2::eShaderStorageRead |
                        vk::AccessFlagBits2::eShaderStorageWrite);
    etna::flush_barriers(cmd_buf);

    {
      auto info = etna::get_shader_program("static_diff");
      auto binding0 = commandData.genBinding();

      auto set =
          etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                      {
                                          etna::Binding{0, binding0},
                                      });

      vk::DescriptorSet vkSet = set.getVkSet();
      auto& pipeline = diffCommands;
      cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                           pipeline.getVkPipeline());

      cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                                 pipeline.getVkPipelineLayout(), 0, vkSet, {});
      // todo remove magic constants
      cmd_buf.dispatch((commandCount + 63) / 64, 1, 1);
    }
  }
  // Barriers for render
  {
    etna::set_state(cmd_buf, commandData.get(),
                    vk::PipelineStageFlagBits2::eDrawIndirect,
                    vk::AccessFlagBits2::eIndirectCommandRead);
    etna::set_state(cmd_buf, instanceDataCulled.get(),
                    vk::PipelineStageFlagBits2::eVertexShader,
                    vk::AccessFlagBits2::eShaderStorageRead);
  }
}

///////////////////////////////////////////////////////////////////////////////

void StaticMeshRenderer::accumulateDispatch(vk::CommandBuffer cmd_buf,
                                            etna::Buffer& values,
                                            size_t buff_size, size_t offset,
                                            size_t stride) {
  etna::set_state(cmd_buf, values.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead |
                      vk::AccessFlagBits2::eShaderStorageWrite,
                  ForceSetState::eTrue);
  etna::flush_barriers(cmd_buf);
  auto info = etna::get_shader_program("accum");
  auto binding0 = values.genBinding(offset * 4);
  auto set = etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                         {
                                             etna::Binding{0, binding0},
                                         });
  vk::DescriptorSet vkSet = set.getVkSet();
  auto& pipeline = accumInstances;
  cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                       pipeline.getVkPipeline());

  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                             pipeline.getVkPipelineLayout(), 0, vkSet, {});

  cmd_buf.pushConstants<glm::uvec2>(pipeline.getVkPipelineLayout(),
                                    vk::ShaderStageFlagBits::eCompute, 0,
                                    glm::uvec2{stride, buff_size - offset});
  // todo remove magic constants
  size_t block_size = stride * 1024;
  cmd_buf.dispatch((buff_size - offset + block_size - 1) / block_size, 1, 1);
}

void StaticMeshRenderer::flattenDispatch(vk::CommandBuffer cmd_buf,
                                         etna::Buffer& values, size_t buff_size,
                                         size_t offset, size_t stride) {
  etna::set_state(cmd_buf, values.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead |
                      vk::AccessFlagBits2::eShaderStorageWrite,
                  ForceSetState::eTrue);
  etna::flush_barriers(cmd_buf);
  auto info = etna::get_shader_program("flatten");
  auto binding0 = values.genBinding(offset * 4);
  auto set = etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                         {
                                             etna::Binding{0, binding0},
                                         });
  vk::DescriptorSet vkSet = set.getVkSet();
  auto& pipeline = flattenInstances;
  cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                       pipeline.getVkPipeline());

  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                             pipeline.getVkPipelineLayout(), 0, vkSet, {});

  cmd_buf.pushConstants<glm::uvec2>(pipeline.getVkPipelineLayout(),
                                    vk::ShaderStageFlagBits::eCompute, 0,
                                    glm::uvec2{stride, buff_size - offset});
  // todo remove magic constants
  size_t block_size = stride * 64;
  cmd_buf.dispatch((buff_size - offset + block_size - 1) / block_size, 1, 1);
}

void StaticMeshRenderer::accumulate(vk::CommandBuffer cmd_buf,
                                    etna::Buffer& values, size_t buff_size,
                                    size_t offset, size_t stride) {
  // todo remove magic constants
  static constexpr size_t kBlockSize = 1024;
  auto tmp_stride = stride;
  auto tmp_offset = offset;
  while ((buff_size - tmp_offset) / tmp_stride > kBlockSize) {
    accumulateDispatch(cmd_buf, values, buff_size, tmp_offset, tmp_stride);
    tmp_offset += tmp_stride * (kBlockSize - 1);
    tmp_stride *= kBlockSize;
  }
  accumulateDispatch(cmd_buf, values, buff_size, tmp_offset, tmp_stride);
  while (stride < tmp_stride) {
    tmp_stride /= kBlockSize;
    flattenDispatch(cmd_buf, values, buff_size, tmp_offset, tmp_stride);
    tmp_offset -= tmp_stride * (kBlockSize - 1);
  }
}

/////////////////////////////////////////////////////////////////////////////////////

StaticMeshRenderer::~StaticMeshRenderer() {
  auto device = etna::get_context().getDevice();
  device.destroyDescriptorPool(textureSetPool);
  device.destroyDescriptorSetLayout(textureSetLayout);
}
