#pragma once

#include <etna/Buffer.hpp>
#include <etna/ComputePipeline.hpp>
#include <etna/Image.hpp>
#include <glm/glm.hpp>

class TonemapCLAHE {
 public:
  void TonemapImage(vk::CommandBuffer cmd_buf, const etna::Image& Luminances,
                    const etna::Image& Albedo, bool useFxaa);
  void loadShaders();
  void allocateResources(glm::uvec2 swapchain_resolution);
  void setupPipelines();
  void drawGui();

 private:
  etna::ComputePipeline tonemapDownscalePipeline{};
  etna::ComputePipeline tonemapMinmaxPipeline{};
  etna::ComputePipeline tonemapEqualizePipeline{};
  etna::ComputePipeline tonemapHistPipeline{};
  etna::ComputePipeline tonemapCumsumPipeline{};
  etna::ComputePipeline tonemapPipeline{};

  etna::Image tonemapDownscaledImage;
  etna::Buffer tonemapHist;

  glm::uvec2 resolution;
  glm::uvec2 downscaledRes;

  struct {
    glm::uint forceLinear = false;
    glm::uint useFxaa;
  } tonemapPushConstants;
};
