#include "TonemapCLAHE.hpp"

#include <imgui.h>
#include <shaders/tonemap/tonemap.h>
#include <etna/Etna.hpp>
#include <etna/PipelineManager.hpp>
#include <etna/Profiling.hpp>
#include <etna/RenderTargetStates.hpp>

void TonemapCLAHE::TonemapImage(vk::CommandBuffer cmd_buf,
                                const etna::Image& luminances,
                                const etna::Image& albedo, bool useFxaa) {
  ETNA_PROFILE_GPU(cmd_buf, tonemap);

  // Possibly transfer layout for imageDownscaled

  etna::set_state(cmd_buf, tonemapHist.get(),
                  vk::PipelineStageFlagBits2::eTransfer,
                  vk::AccessFlagBits2::eTransferWrite);
  etna::flush_barriers(cmd_buf);

  cmd_buf.fillBuffer(tonemapHist.get(), 0, VK_WHOLE_SIZE, 0);

  etna::set_state(cmd_buf, luminances.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::set_state(cmd_buf, tonemapDownscaledImage.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::flush_barriers(cmd_buf);

  {
    auto info = etna::get_shader_program("tonemap_downscale");
    auto binding0 = luminances.genBinding({}, vk::ImageLayout::eGeneral,
                                          {.format = vk::Format::eR32Sfloat});
    auto binding1 =
        tonemapDownscaledImage.genBinding({}, vk::ImageLayout::eGeneral, {});
    auto set =
        etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                        etna::Binding{1, binding1},
                                    });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapDownscalePipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapDownscalePipeline.getVkPipelineLayout(),
                               0, 1, &vkSet, 0, nullptr);
    cmd_buf.dispatch(downscaledRes.x, downscaledRes.y, 1);
  }

  etna::set_state(cmd_buf, tonemapDownscaledImage.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::set_state(cmd_buf, tonemapHist.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite |
                      vk::AccessFlagBits2::eShaderStorageRead);

  etna::flush_barriers(cmd_buf);

  {
    auto info = etna::get_shader_program("tonemap_minmax");
    auto binding0 =
        tonemapDownscaledImage.genBinding({}, vk::ImageLayout::eGeneral, {});
    auto binding1 = tonemapHist.genBinding();
    auto set =
        etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                        etna::Binding{1, binding1},
                                    });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapMinmaxPipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapMinmaxPipeline.getVkPipelineLayout(), 0,
                               1, &vkSet, 0, nullptr);
    cmd_buf.dispatch((downscaledRes.x + 31) / 32, (downscaledRes.y + 31) / 32,
                     1);
  }

  etna::set_state(cmd_buf, tonemapHist.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite |
                      vk::AccessFlagBits2::eShaderStorageRead,
                  ForceSetState::eTrue);
  etna::flush_barriers(cmd_buf);

  {
    auto histInfo = etna::get_shader_program("tonemap_hist");
    auto binding0 =
        tonemapDownscaledImage.genBinding({}, vk::ImageLayout::eGeneral, {});
    auto binding1 = tonemapHist.genBinding();
    auto set =
        etna::create_descriptor_set(histInfo.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                        etna::Binding{1, binding1},
                                    });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapHistPipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapHistPipeline.getVkPipelineLayout(), 0, 1,
                               &vkSet, 0, nullptr);
    cmd_buf.dispatch((downscaledRes.x + 31) / 32, (downscaledRes.y + 31) / 32,
                     1);
  }

  etna::set_state(cmd_buf, tonemapHist.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite |
                      vk::AccessFlagBits2::eShaderStorageRead,
                  ForceSetState::eTrue);
  etna::flush_barriers(cmd_buf);

  {
    auto info = etna::get_shader_program("tonemap_equalize");
    auto binding0 = tonemapHist.genBinding();
    auto set =
        etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                    });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapEqualizePipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapEqualizePipeline.getVkPipelineLayout(), 0,
                               1, &vkSet, 0, nullptr);
    cmd_buf.dispatch(1, 1, 1);
  }

  etna::set_state(cmd_buf, tonemapHist.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite |
                      vk::AccessFlagBits2::eShaderStorageRead,
                  ForceSetState::eTrue);
  etna::flush_barriers(cmd_buf);

  {
    auto cumsumInfo = etna::get_shader_program("tonemap_cumsum");
    auto binding0 = tonemapHist.genBinding();
    auto set = etna::create_descriptor_set(cumsumInfo.getDescriptorLayoutId(0),
                                           cmd_buf,
                                           {
                                               etna::Binding{0, binding0},
                                           });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapCumsumPipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapCumsumPipeline.getVkPipelineLayout(), 0,
                               1, &vkSet, 0, nullptr);
    cmd_buf.dispatch(1, 1, 1);  // beautiful
  }

  etna::set_state(
      cmd_buf, tonemapHist.get(), vk::PipelineStageFlagBits2::eComputeShader,
      vk::AccessFlagBits2::eShaderStorageRead, ForceSetState::eTrue);
  etna::set_state(cmd_buf, albedo.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead |
                      vk::AccessFlagBits2::eShaderStorageRead,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::flush_barriers(cmd_buf);

  {
    auto tonemapInfo = etna::get_shader_program("tonemap");
    auto binding0 =
        albedo.genBinding({}, vk::ImageLayout::eGeneral,
                          {.format = vk::Format::eA8B8G8R8UnormPack32});
    auto binding1 = luminances.genBinding({}, vk::ImageLayout::eGeneral,
                                          {.format = vk::Format::eR32Sfloat});
    auto binding2 = tonemapHist.genBinding();
    auto set = etna::create_descriptor_set(tonemapInfo.getDescriptorLayoutId(0),
                                           cmd_buf,
                                           {
                                               etna::Binding{0, binding0},
                                               etna::Binding{1, binding1},
                                               etna::Binding{2, binding2},
                                           });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         tonemapPipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               tonemapPipeline.getVkPipelineLayout(), 0, 1,
                               &vkSet, 0, nullptr);
    tonemapPushConstants.useFxaa = useFxaa;
    cmd_buf.pushConstants<decltype(tonemapPushConstants)>(
        tonemapPipeline.getVkPipelineLayout(),
        vk::ShaderStageFlagBits::eCompute, 0, tonemapPushConstants);
    cmd_buf.dispatch((resolution.x + 31) / 32, (resolution.y + 31) / 32, 1);
  }
}

void TonemapCLAHE::loadShaders() {
  etna::create_program("tonemap_downscale",
                       {GEB_TARGET_SHADERS_ROOT "downscale.comp.spv"});
  etna::create_program("tonemap_minmax",
                       {GEB_TARGET_SHADERS_ROOT "minmax.comp.spv"});
  etna::create_program("tonemap_equalize",
                       {GEB_TARGET_SHADERS_ROOT "equalize.comp.spv"});
  etna::create_program("tonemap_hist",
                       {GEB_TARGET_SHADERS_ROOT "hist.comp.spv"});
  etna::create_program("tonemap_cumsum",
                       {GEB_TARGET_SHADERS_ROOT "cumsum.comp.spv"});
  etna::create_program("tonemap", {GEB_TARGET_SHADERS_ROOT "tonemap.comp.spv"});
}

void TonemapCLAHE::allocateResources(glm::uvec2 swapchain_resolution) {
  resolution = swapchain_resolution;
  auto& ctx = etna::get_context();
  {
    // todo fix this
    // double aspect = double(resolution.x) / double(resolution.y);
    uint32_t yLen =
        45;  // static_cast<uint32_t>(glm::ceil(2 * tanFov / 0.01745));
    uint32_t xLen =
        80;  // static_cast<uint32_t>(glm::ceil(2 * tanFov * aspect / 0.01745));
    downscaledRes = glm::uvec2(xLen, yLen);

    tonemapDownscaledImage = ctx.createImage(etna::Image::CreateInfo{
        .extent = vk::Extent3D{xLen, yLen, 1},
        .name = "tonemap_image_downscaled",
        .format = vk::Format::eR32Sfloat,
        .imageUsage = vk::ImageUsageFlagBits::eStorage});
  }

  tonemapHist = ctx.createBuffer(etna::Buffer::CreateInfo{
      .size = (tonemap_const::bucketCount + 2) * 4,
      .bufferUsage = vk::BufferUsageFlagBits::eStorageBuffer |
                     vk::BufferUsageFlagBits::eTransferDst,
      .memoryUsage = VMA_MEMORY_USAGE_GPU_TO_CPU,
      .name = "tonemap_hist"});
}
void TonemapCLAHE::setupPipelines() {
  auto& pipelineManager = etna::get_context().getPipelineManager();
  tonemapDownscalePipeline =
      pipelineManager.createComputePipeline("tonemap_downscale", {});
  tonemapMinmaxPipeline =
      pipelineManager.createComputePipeline("tonemap_minmax", {});
  tonemapEqualizePipeline =
      pipelineManager.createComputePipeline("tonemap_equalize", {});
  tonemapHistPipeline =
      pipelineManager.createComputePipeline("tonemap_hist", {});
  tonemapCumsumPipeline =
      pipelineManager.createComputePipeline("tonemap_cumsum", {});
  tonemapPipeline = pipelineManager.createComputePipeline("tonemap", {});
}

void TonemapCLAHE::drawGui() {
  if (ImGui::CollapsingHeader("Tonemapping")) {
    bool tmp = tonemapPushConstants.forceLinear;
    if (ImGui::Checkbox("Force linear tonemapping", &tmp)) {
      tonemapPushConstants.forceLinear = tmp ? 1 : 0;
    }
  }
}
