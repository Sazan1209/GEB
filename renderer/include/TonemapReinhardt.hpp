#pragma once

#include <etna/Buffer.hpp>
#include <etna/ComputePipeline.hpp>
#include <etna/Image.hpp>
#include <glm/glm.hpp>

class TonemapReinhardt {
 public:
  void TonemapImage(vk::CommandBuffer cmd_buf, const etna::Image& Luminances,
                    const etna::Image& Albedo, bool useFxaa);
  void loadShaders();
  void allocateResources(glm::uvec2 swapchain_resolution);
  void setupPipelines();
  void drawGui();

 private:
  glm::uvec2 resolution;

  struct {
    glm::float32 exposureCoef = 20.0;
    glm::uint useFxaa;
  } tonemapPushConstants;

  etna::ComputePipeline reinhardtPipeline;
};
