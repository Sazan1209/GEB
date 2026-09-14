#include "WorldRenderer.hpp"

#include <etna/GlobalContext.hpp>
#include <etna/PipelineManager.hpp>
#include <etna/RenderTargetStates.hpp>
#include <etna/Profiling.hpp>
#include <glm/ext.hpp>
#include "shaders/resolve.h"
#include "shaders/terrain/terrain.h"
#include "TerrainGenerator.hpp"
#include <imgui.h>

void WorldRenderer::allocateResources(glm::uvec2 swapchain_resolution)
{
  resolution = swapchain_resolution;
  grassRenderer.allocateResources();
  tonemapper.allocateResources(swapchain_resolution);

  auto& ctx = etna::get_context();
  defaultSampler = etna::Sampler(
    etna::Sampler::CreateInfo{.filter = vk::Filter::eLinear, .name = "default_sampler"});

  gBuffer.colorMetallic = ctx.createImage(etna::Image::CreateInfo{
      .extent = vk::Extent3D{resolution.x, resolution.y, 1},
      .name = "gBuffer_colorMetallic_or_color",
      .format = vk::Format::eR8G8B8A8Srgb,
      .imageUsage = vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eStorage |
                    vk::ImageUsageFlagBits::eTransferSrc |
                    vk::ImageUsageFlagBits::eSampled,
      .flags = vk::ImageCreateFlagBits::eMutableFormat |
               vk::ImageCreateFlagBits::eExtendedUsage,
  });

  gBuffer.normalOcclusion = ctx.createImage(etna::Image::CreateInfo{
      .extent = vk::Extent3D{resolution.x, resolution.y, 1},
      .name = "gBuffer_normalOcclusion",
      .format = vk::Format::eR8G8B8A8Snorm,
      .imageUsage = vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eStorage});

  gBuffer.emissiveRoughness = ctx.createImage(etna::Image::CreateInfo{
      .extent = vk::Extent3D{resolution.x, resolution.y, 1},
      .name = "gBuffer_emissiveRoughness_or_luminances",
      .format = vk::Format::eR8G8B8A8Srgb,
      .imageUsage = vk::ImageUsageFlagBits::eColorAttachment |
                    vk::ImageUsageFlagBits::eStorage,
      .flags = vk::ImageCreateFlagBits::eMutableFormat |
               vk::ImageCreateFlagBits::eExtendedUsage,
  });

  gBuffer.depth = ctx.createImage(etna::Image::CreateInfo{
    .extent = vk::Extent3D{resolution.x, resolution.y, 1},
    .name = "gBuffer_depth",
    .format = vk::Format::eD32Sfloat,
    .imageUsage =
      vk::ImageUsageFlagBits::eDepthStencilAttachment | vk::ImageUsageFlagBits::eSampled,
  });

  resolveUniformParamsBuffer = ctx.createBuffer(etna::Buffer::CreateInfo{
      .size = sizeof(resolveUniformParams),
      .bufferUsage = vk::BufferUsageFlagBits::eUniformBuffer,
      .memoryUsage = VMA_MEMORY_USAGE_CPU_TO_GPU,
      .name = "resolve_uniform_params"});
  resolveUniformParamsBuffer.map();

  TerrainGenerator generator;
  auto terrainInfo = generator.generate();
  heightMap = std::move(terrainInfo.heightMap);
  normalMap = std::move(terrainInfo.normalMap);
  lightList = std::move(terrainInfo.lightList);

  // shadowMapArray = ctx.createImage(etna::Image::CreateInfo{
  //     .extent = vk::Extent3D{shadowMapResolution.x, shadowMapResolution.y,
  //                            shadowMapCascadeCount},
  //     .name = "gBuffer_depth",
  //     .format = vk::Format::eD32Sfloat,
  //     .imageUsage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
  //                   vk::ImageUsageFlagBits::eSampled,
  // });
}

void WorldRenderer::loadScene(std::filesystem::path path)
{
  staticRenderer.loadScene(path);
}

void WorldRenderer::loadShaders()
{
  staticRenderer.loadShaders();
  grassRenderer.loadShaders();
  tonemapper.loadShaders();
  etna::create_program("terrain_render",
                       {GEB_TARGET_SHADERS_ROOT "terrain.vert.spv",
                        GEB_TARGET_SHADERS_ROOT "terrain.tesc.spv",
                        GEB_TARGET_SHADERS_ROOT "terrain.tese.spv",
                        GEB_TARGET_SHADERS_ROOT "terrain.frag.spv"});
  etna::create_program("resolve", {GEB_TARGET_SHADERS_ROOT "resolve.comp.spv"});
  etna::create_program(
    "cube",
    {GEB_TARGET_SHADERS_ROOT "cube.frag.spv",
     GEB_TARGET_SHADERS_ROOT "cube.vert.spv"});
  etna::create_program(
    "fxaa",
    {GEB_TARGET_SHADERS_ROOT "fxaa.frag.spv",
     GEB_TARGET_SHADERS_ROOT "fxaa.vert.spv"});
}

void WorldRenderer::setupPipelines()
{
  auto& pipelineManager = etna::get_context().getPipelineManager();
  staticRenderer.setupPipelines();
  grassRenderer.setupPipelines();
  tonemapper.setupPipelines();

  cubePipeline = pipelineManager.createGraphicsPipeline(
      "cube", etna::GraphicsPipeline::CreateInfo{
                  .rasterizationConfig =
                      vk::PipelineRasterizationStateCreateInfo{
                          .polygonMode = vk::PolygonMode::eFill,
                          .cullMode = vk::CullModeFlagBits::eBack,
                          .frontFace = vk::FrontFace::eCounterClockwise,
                          .lineWidth = 1.f,
                      },
                  .blendingConfig =
                      {.attachments = {vk::PipelineColorBlendAttachmentState{
                                           .blendEnable = vk::False,
                                           .colorWriteMask =
                                               vk::ColorComponentFlagBits::eR |
                                               vk::ColorComponentFlagBits::eG |
                                               vk::ColorComponentFlagBits::eB |
                                               vk::ColorComponentFlagBits::eA,
                                       },
                                       vk::PipelineColorBlendAttachmentState{
                                           .blendEnable = vk::False,
                                           .colorWriteMask =
                                               vk::ColorComponentFlagBits::eR |
                                               vk::ColorComponentFlagBits::eG |
                                               vk::ColorComponentFlagBits::eB |
                                               vk::ColorComponentFlagBits::eA,
                                       },
                                       vk::PipelineColorBlendAttachmentState{
                                           .blendEnable = vk::False,
                                           .colorWriteMask =
                                               vk::ColorComponentFlagBits::eR |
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
  terrainPipeline =
      pipelineManager.createGraphicsPipeline(
          "terrain_render",
          etna::GraphicsPipeline::CreateInfo{
              .inputAssemblyConfig = {.topology =
                                          vk::PrimitiveTopology::ePatchList},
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

  fxaaPipeline = pipelineManager.createGraphicsPipeline(
      "fxaa", etna::GraphicsPipeline::CreateInfo{
                  .depthConfig =
                      {
                          .depthTestEnable = vk::False,
                          .depthWriteEnable = vk::False,
                      },
                  .fragmentShaderOutput =
                      {
                          .colorAttachmentFormats =
                              {
                                  vk::Format::eB8G8R8A8Unorm,
                              },
                      },
              });

  resolvePipeline = pipelineManager.createComputePipeline("resolve", {});
}

void WorldRenderer::debugInput(const Keyboard&) {}

void WorldRenderer::update(const FramePacket& packet)
{
  ZoneScoped;
  // calc camera matrix
  {
    const float aspect = float(resolution.x) / float(resolution.y);
    worldViewProj = packet.mainCam.projTm(aspect) * packet.mainCam.viewTm();
    resolveUniformParams.near = packet.mainCam.zNear;
    resolveUniformParams.far = packet.mainCam.zFar;
    resolveUniformParams.tanFov = glm::tan(glm::radians(packet.mainCam.fov) / 2.0f);
    resolveUniformParams.mView = packet.mainCam.viewTm();
    eye = packet.mainCam.position;
  }
  staticRenderer.update(worldViewProj);
  grassRenderer.update(worldViewProj, packet.currentTime, packet.mainCam.position);
}

void WorldRenderer::drawGui()
{
  ImGui::Begin("Menu");
  tonemapper.drawGui();
  if (ImGui::CollapsingHeader("Lighting"))
  {
    ImGui::InputFloat("Attenuation coefficient", &resolveUniformParams.attenuationCoef);
    ImGui::InputFloat("Ambient", &resolveUniformParams.sunlight.ambient);
  }
  if (ImGui::CollapsingHeader("Sunlight"))
  {
    if (ImGui::DragFloat2("Angle", sunlightAngles, 1.0f, -89.0f, 89.0f))
    {
      float a0 = glm::radians(sunlightAngles[0]);
      float a1 = glm::radians(sunlightAngles[1]);
      float x = glm::sin(a1) * glm::cos(a0);
      float y = -glm::cos(a0) * glm::cos(a1);
      float z = -glm::sin(a0) * glm::cos(a1);

      resolveUniformParams.sunlight.dir = glm::normalize(glm::vec3(x, y, z));
    };
    ImGui::InputFloat("Strength", &resolveUniformParams.sunlight.strength);
    ImGui::ColorPicker3("Color", (float*)&resolveUniformParams.sunlight.color);
  }
  if (ImGui::CollapsingHeader("Fxaa"))
  {
    ImGui::Checkbox("Enable FXAA", &useFxaa);
    ImGui::InputFloat("Subpix", &fxaaPushConstants.subpix);
    ImGui::InputFloat("Edge threshold", &fxaaPushConstants.edgeThreshold);
    ImGui::InputFloat("Edge threshold min", &fxaaPushConstants.edgeThresholdMin);
  }
  grassRenderer.drawGui();
  ImGui::End();
}

void WorldRenderer::renderWorld(
  vk::CommandBuffer cmd_buf, vk::Image target_image, vk::ImageView target_image_view)
{
  ETNA_PROFILE_GPU(cmd_buf, renderWorld);
  if (staticEnabled) {
    staticRenderer.prepareForRender(cmd_buf);
  }
  if (grassEnabled) {
    grassRenderer.prepareForRender(cmd_buf, heightMap);
  }
  {
    ETNA_PROFILE_GPU(cmd_buf, renderForward);
    etna::set_state(
      cmd_buf,
      gBuffer.colorMetallic.get(),
      vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite,
      vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageAspectFlagBits::eColor);
    etna::set_state(
      cmd_buf,
      gBuffer.normalOcclusion.get(),
      vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite,
      vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageAspectFlagBits::eColor);
    etna::set_state(
      cmd_buf,
      gBuffer.emissiveRoughness.get(),
      vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      vk::AccessFlagBits2::eColorAttachmentWrite,
      vk::ImageLayout::eColorAttachmentOptimal,
      vk::ImageAspectFlagBits::eColor);

    etna::set_state(
      cmd_buf,
      gBuffer.depth.get(),
      vk::PipelineStageFlagBits2::eEarlyFragmentTests |
        vk::PipelineStageFlagBits2::eLateFragmentTests,
      vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
      vk::ImageLayout::eDepthAttachmentOptimal,
      vk::ImageAspectFlagBits::eDepth);
    etna::flush_barriers(cmd_buf);

    etna::RenderTargetState renderTargets(
      cmd_buf,
      {{0, 0}, {resolution.x, resolution.y}},
      {{.image = gBuffer.colorMetallic.get(),
        .view =
          gBuffer.colorMetallic.getView({.usageFlags = vk::ImageUsageFlagBits::eColorAttachment})},
       {.image = gBuffer.normalOcclusion.get(), .view = gBuffer.normalOcclusion.getView({})},
       {.image = gBuffer.emissiveRoughness.get(),
        .view = gBuffer.emissiveRoughness.getView(
          {.usageFlags = vk::ImageUsageFlagBits::eColorAttachment})}},
      {.image = gBuffer.depth.get(), .view = gBuffer.depth.getView({})});
    if (staticEnabled) {
      staticRenderer.renderScene(cmd_buf);
    }
    if (terrainEnabled) {
      renderTerrain(cmd_buf);
    }
    if (cubeEnabled) {
      renderCube(cmd_buf);
    }
    if (grassEnabled) {
      grassRenderer.renderScene(cmd_buf);
    }
  }

  resolve(cmd_buf);

  tonemap(cmd_buf);
  if (useFxaa)
  {
    fxaaPresent(cmd_buf, target_image, target_image_view);
  }
  else
  {
    present(cmd_buf, target_image);
  }
}

void WorldRenderer::fxaaPresent(
  vk::CommandBuffer cmd_buf, vk::Image target_image, vk::ImageView target_image_view)
{
  ETNA_PROFILE_GPU(cmd_buf, fxaa);
  etna::set_state(
    cmd_buf,
    gBuffer.colorMetallic.get(),
    vk::PipelineStageFlagBits2::eFragmentShader,
    vk::AccessFlagBits2::eShaderSampledRead,
    vk::ImageLayout::eShaderReadOnlyOptimal,
    vk::ImageAspectFlagBits::eColor);

  etna::set_state(
    cmd_buf,
    target_image,
    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
    vk::AccessFlagBits2::eColorAttachmentWrite,
    vk::ImageLayout::eColorAttachmentOptimal,
    vk::ImageAspectFlagBits::eColor);
  etna::flush_barriers(cmd_buf);
  etna::RenderTargetState renderTargets(
    cmd_buf,
    {{0, 0}, {resolution.x, resolution.y}},
    {
      {.image = target_image, .view = target_image_view, .loadOp = vk::AttachmentLoadOp::eDontCare},
    },
    {});


  auto info = etna::get_shader_program("fxaa");

  auto bind0 = gBuffer.colorMetallic.genBinding(
      defaultSampler.get(), vk::ImageLayout::eShaderReadOnlyOptimal,
      {.format = vk::Format::eR8G8B8A8Unorm});

  auto descSet =
    etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf, {etna::Binding{0, bind0}});
  auto vkSet = descSet.getVkSet();
  auto layout = fxaaPipeline.getVkPipelineLayout();

  cmd_buf.bindPipeline(vk::PipelineBindPoint::eGraphics, fxaaPipeline.getVkPipeline());
  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout, 0, 1, &vkSet, 0, nullptr);

  fxaaPushConstants.rcpFrame = 1.0f / glm::vec2(resolution);
  cmd_buf.pushConstants<decltype(fxaaPushConstants)>(
    layout, vk::ShaderStageFlagBits::eFragment, 0, fxaaPushConstants);

  cmd_buf.draw(3, 1, 0, 0);
}

void WorldRenderer::present(vk::CommandBuffer cmd_buf, vk::Image target_image)
{

  etna::set_state(
    cmd_buf,
    gBuffer.colorMetallic.get(),
    vk::PipelineStageFlagBits2::eBlit,
    vk::AccessFlagBits2::eTransferRead,
    vk::ImageLayout::eTransferSrcOptimal,
    vk::ImageAspectFlagBits::eColor);

  etna::set_state(
    cmd_buf,
    target_image,
    vk::PipelineStageFlagBits2::eBlit,
    vk::AccessFlagBits2::eTransferWrite,
    vk::ImageLayout::eTransferDstOptimal,
    vk::ImageAspectFlagBits::eColor);

  etna::flush_barriers(cmd_buf);

  std::array offsets = {
    vk::Offset3D{},
    vk::Offset3D{static_cast<int32_t>(resolution.x), static_cast<int32_t>(resolution.y), 1}};

  auto imageBlit = vk::ImageBlit{
    .srcSubresource =
      vk::ImageSubresourceLayers{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .mipLevel = 0,
        .baseArrayLayer = 0,
        .layerCount = 1},
    .srcOffsets = offsets,
    .dstSubresource =
      vk::ImageSubresourceLayers{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .mipLevel = 0,
        .baseArrayLayer = 0,
        .layerCount = 1},
    .dstOffsets = offsets};

  cmd_buf.blitImage(
    gBuffer.colorMetallic.get(),
    vk::ImageLayout::eTransferSrcOptimal,
    target_image,
    vk::ImageLayout::eTransferDstOptimal,
    1,
    &imageBlit,
    vk::Filter::eLinear);
}

void WorldRenderer::renderTerrain(vk::CommandBuffer cmd_buf)
{
  ETNA_PROFILE_GPU(cmd_buf, renderTerrain);
  auto info = etna::get_shader_program("terrain_render");
  auto bind0 = heightMap.genBinding(defaultSampler.get(), vk::ImageLayout::eShaderReadOnlyOptimal);
  auto bind1 = normalMap.genBinding(defaultSampler.get(), vk::ImageLayout::eShaderReadOnlyOptimal);

  auto descSet = etna::create_descriptor_set(
    info.getDescriptorLayoutId(0), cmd_buf, {etna::Binding{0, bind0}, etna::Binding{1, bind1}});
  auto vkSet = descSet.getVkSet();
  auto layout = terrainPipeline.getVkPipelineLayout();

  cmd_buf.bindPipeline(vk::PipelineBindPoint::eGraphics, terrainPipeline.getVkPipeline());
  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout, 0, 1, &vkSet, 0, nullptr);

  cmd_buf.pushConstants<TerrainPushConst>(
    layout,
    vk::ShaderStageFlagBits::eTessellationEvaluation |
      vk::ShaderStageFlagBits::eTessellationControl,
    0,
    {TerrainPushConst{worldViewProj, eye}});

  cmd_buf.draw(3, terrain::gridSize.x * terrain::gridSize.y, 0, 0);
}

void WorldRenderer::renderCube(vk::CommandBuffer cmd_buf)
{

  ETNA_PROFILE_GPU(cmd_buf, cube);
  auto info = etna::get_shader_program("cube");
  auto bind0 = lightList.genBinding();

  auto descSet =
    etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf, {etna::Binding{0, bind0}});
  auto vkSet = descSet.getVkSet();
  auto layout = cubePipeline.getVkPipelineLayout();

  cmd_buf.bindPipeline(vk::PipelineBindPoint::eGraphics, cubePipeline.getVkPipeline());
  cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, layout, 0, 1, &vkSet, 0, nullptr);

  cmd_buf.pushConstants<glm::mat4>(layout, vk::ShaderStageFlagBits::eVertex, 0, worldViewProj);

  cmd_buf.draw(36, 32, 0, 0);
}


void WorldRenderer::resolve(vk::CommandBuffer cmd_buf)
{
  ETNA_PROFILE_GPU(cmd_buf, resolve);
  std::memcpy(
    resolveUniformParamsBuffer.data(), &resolveUniformParams, sizeof(resolveUniformParams));

  auto info = etna::get_shader_program("resolve");
  etna::set_state(
    cmd_buf,
    gBuffer.colorMetallic.get(),
    vk::PipelineStageFlagBits2::eComputeShader,
    vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
    vk::ImageLayout::eGeneral,
    vk::ImageAspectFlagBits::eColor);
  etna::set_state(
    cmd_buf,
    gBuffer.normalOcclusion.get(),
    vk::PipelineStageFlagBits2::eComputeShader,
    vk::AccessFlagBits2::eShaderStorageRead,
    vk::ImageLayout::eGeneral,
    vk::ImageAspectFlagBits::eColor);
  etna::set_state(
    cmd_buf,
    gBuffer.emissiveRoughness.get(),
    vk::PipelineStageFlagBits2::eComputeShader,
    vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
    vk::ImageLayout::eGeneral,
    vk::ImageAspectFlagBits::eColor);
  etna::set_state(
    cmd_buf,
    gBuffer.depth.get(),
    vk::PipelineStageFlagBits2::eComputeShader,
    vk::AccessFlagBits2::eShaderSampledRead,
    vk::ImageLayout::eShaderReadOnlyOptimal,
    vk::ImageAspectFlagBits::eDepth);
  etna::flush_barriers(cmd_buf);


  // Input
  auto binding0 = gBuffer.colorMetallic.genBinding(
      {}, vk::ImageLayout::eGeneral, {.format = vk::Format::eR8G8B8A8Unorm});
  auto binding1 = gBuffer.normalOcclusion.genBinding({}, vk::ImageLayout::eGeneral, {});
  auto binding2 = gBuffer.emissiveRoughness.genBinding(
      {}, vk::ImageLayout::eGeneral, {.format = vk::Format::eR8G8B8A8Unorm});
  auto binding3 =
    gBuffer.depth.genBinding(defaultSampler.get(), vk::ImageLayout::eShaderReadOnlyOptimal, {});
  // Output
  auto binding4 = gBuffer.colorMetallic.genBinding(
      {}, vk::ImageLayout::eGeneral, {.format = vk::Format::eR8G8B8A8Unorm});
  auto binding5 = gBuffer.emissiveRoughness.genBinding(
    {}, vk::ImageLayout::eGeneral, {.format = vk::Format::eR32Sfloat});

  auto binding6 = lightList.genBinding();
  auto binding7 = resolveUniformParamsBuffer.genBinding();
  auto set = etna::create_descriptor_set(
    info.getDescriptorLayoutId(0),
    cmd_buf,
    {
      etna::Binding{0, binding0},
      etna::Binding{1, binding1},
      etna::Binding{2, binding2},
      etna::Binding{3, binding3},
      etna::Binding{4, binding4},
      etna::Binding{5, binding5},
      etna::Binding{6, binding6},
      etna::Binding{7, binding7},
    });
  vk::DescriptorSet vkSet = set.getVkSet();
  cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute, resolvePipeline.getVkPipeline());
  cmd_buf.bindDescriptorSets(
    vk::PipelineBindPoint::eCompute,
    resolvePipeline.getVkPipelineLayout(),
    0,
    1,
    &vkSet,
    0,
    nullptr);
  cmd_buf.dispatch((resolution.x + 31) / 32, (resolution.y + 31) / 32, 1);
}

void WorldRenderer::tonemap(vk::CommandBuffer cmd_buf) {
  tonemapper.TonemapImage(cmd_buf, gBuffer.emissiveRoughness,
                          gBuffer.colorMetallic, useFxaa);
}

// void WorldRenderer::renderShadowMap() {
//   std::array<glm::mat4, maxShadowMapCascadeCount> tmp;
//   std::span<glm::mat4> projMatrices(tmp.data(), shadowMapCascadeCount);
// }

//void WorldRenderer::calcShadowMapProjMatrices(std::span<glm::mat4>) {}
