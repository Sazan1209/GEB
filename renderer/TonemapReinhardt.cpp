#include "TonemapReinhardt.hpp"

#include <imgui.h>
#include <shaders/tonemap/tonemap.h>
#include <etna/Etna.hpp>
#include <etna/PipelineManager.hpp>
#include <etna/Profiling.hpp>
#include <etna/RenderTargetStates.hpp>

void TonemapReinhardt::TonemapImage(vk::CommandBuffer cmd_buf,
                                    const etna::Image& luminances,
                                    const etna::Image& albedo, bool useFxaa) {
  ETNA_PROFILE_GPU(cmd_buf, tonemap);

  etna::set_state(cmd_buf, luminances.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageRead,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::set_state(cmd_buf, albedo.get(),
                  vk::PipelineStageFlagBits2::eComputeShader,
                  vk::AccessFlagBits2::eShaderStorageWrite |
                      vk::AccessFlagBits2::eShaderStorageRead,
                  vk::ImageLayout::eGeneral, vk::ImageAspectFlagBits::eColor);
  etna::flush_barriers(cmd_buf);

  {
    auto info = etna::get_shader_program("tonemap_reinhardt");
    auto binding0 = luminances.genBinding({}, vk::ImageLayout::eGeneral,
                                          {.format = vk::Format::eR32Sfloat});
    auto binding1 = albedo.genBinding({}, vk::ImageLayout::eGeneral,
                                      {.format = vk::Format::eR8G8B8A8Unorm});
    auto set =
        etna::create_descriptor_set(info.getDescriptorLayoutId(0), cmd_buf,
                                    {
                                        etna::Binding{0, binding0},
                                        etna::Binding{1, binding1},
                                    });
    vk::DescriptorSet vkSet = set.getVkSet();
    cmd_buf.bindPipeline(vk::PipelineBindPoint::eCompute,
                         reinhardtPipeline.getVkPipeline());
    cmd_buf.bindDescriptorSets(vk::PipelineBindPoint::eCompute,
                               reinhardtPipeline.getVkPipelineLayout(), 0, 1,
                               &vkSet, 0, nullptr);

    tonemapPushConstants.useFxaa = useFxaa;
    cmd_buf.pushConstants<decltype(tonemapPushConstants)>(
        reinhardtPipeline.getVkPipelineLayout(),
        vk::ShaderStageFlagBits::eCompute, 0, tonemapPushConstants);

    cmd_buf.dispatch((resolution.x + 63) / 64, resolution.y, 1);
  }
}

void TonemapReinhardt::loadShaders() {
  etna::create_program("tonemap_reinhardt",
                       {GEB_TARGET_SHADERS_ROOT "reinhardt.comp.spv"});
}

void TonemapReinhardt::allocateResources(glm::uvec2 swapchain_resolution) {
  resolution = swapchain_resolution;
}
void TonemapReinhardt::setupPipelines() {
  auto& pipelineManager = etna::get_context().getPipelineManager();
  reinhardtPipeline =
      pipelineManager.createComputePipeline("tonemap_reinhardt", {});
}

void TonemapReinhardt::drawGui() {
  if (ImGui::CollapsingHeader("Tonemapping")) {
    ImGui::InputFloat("ExposureAdj", &tonemapPushConstants.exposureCoef);
  }
}
