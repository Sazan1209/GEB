#include "SceneLoader.hpp"

#include <stack>

#include <spdlog/spdlog.h>
#include <fmt/std.h>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <etna/GlobalContext.hpp>
#include <etna/OneShotCmdMgr.hpp>

std::optional<tinygltf::Model> SceneLoader::loadModel(std::filesystem::path path)
{
  tinygltf::Model model;

  std::string error;
  std::string warning;
  bool success = false;

  auto ext = path.extension();
  if (ext == ".gltf")
    success = loader.LoadASCIIFromFile(&model, &error, &warning, path.string());
  else if (ext == ".glb")
    success = loader.LoadBinaryFromFile(&model, &error, &warning, path.string());
  else
  {
    spdlog::error("glTF: Unknown glTF file extension: '{}'. Expected .gltf or .glb.", ext);
    return std::nullopt;
  }

  if (!success)
  {
    spdlog::error("glTF: Failed to load model!");
    if (!error.empty())
      spdlog::error("glTF: {}", error);
    return std::nullopt;
  }

  if (!warning.empty())
    spdlog::warn("glTF: {}", warning);

  if (
    !model.extensions.empty() || !model.extensionsRequired.empty() || !model.extensionsUsed.empty())
    spdlog::warn("glTF: No glTF extensions are currently implemented!");

  return model;
}

static Material getMaterial(const tinygltf::Model& model, int index) {
  if (index == -1) {
    return Material{};
  }

  const tinygltf::Material& material = model.materials[index];
  glm::vec4 albedoFactor;
  for (size_t i = 0; i < 4; ++i) {
    albedoFactor[i] = material.pbrMetallicRoughness.baseColorFactor[i];
  }
  glm::vec3 emissiveFactor;
  for (size_t i = 0; i < 3; ++i) {
    emissiveFactor[i] = material.emissiveFactor[i];
  }
  return {
      .albedoIndex = static_cast<uint32_t>(
          material.pbrMetallicRoughness.baseColorTexture.index),
      .albedoFactor = albedoFactor,
      .metallicRoughnessIndex = static_cast<uint32_t>(
          material.pbrMetallicRoughness.metallicRoughnessTexture.index),
      .metallicFactor =
          static_cast<float>(material.pbrMetallicRoughness.metallicFactor),
      .roughnessFactor =
          static_cast<float>(material.pbrMetallicRoughness.roughnessFactor),
      .normalIndex = static_cast<uint32_t>(material.normalTexture.index),
      .normalScale = static_cast<float>(material.normalTexture.scale),
      .occlusionIndex = static_cast<uint32_t>(material.occlusionTexture.index),
      .occlusionStrength =
          static_cast<float>(material.occlusionTexture.strength),
      .emissiveIndex = static_cast<uint32_t>(material.emissiveTexture.index),
      .emissiveFactor = emissiveFactor,
  };
}

std::vector<Material> SceneLoader::processMaterials(
    const tinygltf::Model& model) {
  std::vector<Material> res(model.materials.size() + 1);
  for (int i = -1; i < static_cast<int>(model.materials.size()); ++i) {
    res[1 + i] = getMaterial(model, i);
  }
  return res;
}

static Mesh gltfPrimitiveToMesh(const tinygltf::Primitive prim,
                                const tinygltf::Model& model) {
  auto& indAccessor = model.accessors[prim.indices];
  auto& posAccessor = model.accessors[prim.attributes.at("POSITION")];
  BoundingBox box;

  std::copy(posAccessor.maxValues.begin(), posAccessor.maxValues.end(),
            box.posMax.begin());
  std::copy(posAccessor.minValues.begin(), posAccessor.minValues.end(),
            box.posMin.begin());

  return Mesh{
      .vertexOffset =
          static_cast<std::uint32_t>(posAccessor.byteOffset / sizeof(Vertex)),
      .vertexCount = static_cast<std::uint32_t>(posAccessor.count),
      .indexOffset =
          static_cast<std::uint32_t>(indAccessor.byteOffset / sizeof(uint32_t)),
      .indexCount = static_cast<std::uint32_t>(indAccessor.count),
      .box = box,
  };
}

SceneLoader::ProcessedMeshes SceneLoader::processMeshes(
    const tinygltf::Model& model) {

  ProcessedMeshes res;

  for (auto& prim_group : model.meshes) {
    for (auto& prim : prim_group.primitives) {
      auto mesh = gltfPrimitiveToMesh(prim, model);
      if (res.indices.contains(mesh)) {
        continue;
      }
      res.indices[mesh] = res.meshes.size();
      res.meshes.push_back(mesh);
    }
  }

  return res;
}

std::optional<SceneData> SceneLoader::selectScene(std::filesystem::path path)
{
  auto maybeModel = loadModel(path);
  if (!maybeModel.has_value())
    return std::nullopt;

  auto model = std::move(*maybeModel);

  // Unpack vertex data and relems
  auto [meshes, indices] = processMeshes(model);
  // Resolve node transforms
  auto [instances, transforms] = processInstancesAndTransforms(model, indices);

  auto materials = processMaterials(model);

  auto vertexDesc = getVertexFormatDescription();

  auto [vertexData, indexData, textures] = uploadGpuData(model);

  return SceneData{
      .vertexData = std::move(vertexData),
      .indexData = std::move(indexData),
      .textures = std::move(textures),
      .instances = std::move(instances),
      .meshes = std::move(meshes),
      .materials = std::move(materials),
      .transforms = std::move(transforms),
      .vertexDesc = std::move(vertexDesc),
  };
}

SceneLoader::ProcessedInstTransforms SceneLoader::processInstancesAndTransforms(
    const tinygltf::Model& model,
    const std::unordered_map<Mesh, size_t>& indices) {
  std::vector nodeTransforms(model.nodes.size(), glm::identity<glm::mat4x4>());

  for (std::size_t nodeIdx = 0; nodeIdx < model.nodes.size(); ++nodeIdx)
  {
    const auto& node = model.nodes[nodeIdx];
    auto& transform = nodeTransforms[nodeIdx];

    if (!node.matrix.empty())
    {
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
          transform[i][j] = static_cast<float>(node.matrix[4 * i + j]);
    }
    else
    {
      if (!node.scale.empty())
        transform = scale(
          transform,
          glm::vec3(
            static_cast<float>(node.scale[0]),
            static_cast<float>(node.scale[1]),
            static_cast<float>(node.scale[2])));

      if (!node.rotation.empty())
        transform *= mat4_cast(glm::quat(
          static_cast<float>(node.rotation[3]),
          static_cast<float>(node.rotation[0]),
          static_cast<float>(node.rotation[1]),
          static_cast<float>(node.rotation[2])));

      if (!node.translation.empty())
        transform = translate(
          transform,
          glm::vec3(
            static_cast<float>(node.translation[0]),
            static_cast<float>(node.translation[1]),
            static_cast<float>(node.translation[2])));
    }
  }
  std::stack<std::size_t> vertices;
  for (auto vert : model.scenes[model.defaultScene].nodes)
    vertices.push(vert);

  while (!vertices.empty())
  {
    auto vert = vertices.top();
    vertices.pop();

    for (auto child : model.nodes[vert].children)
    {
      nodeTransforms[child] = nodeTransforms[vert] * nodeTransforms[child];
      vertices.push(child);
    }
  }

  ProcessedInstTransforms result;

  // Don't overallocate matrices, they are pretty chonky.
  {
    std::size_t totalNodesWithMeshes = 0;
    std::size_t totalInstanceCount = 0;
    for (const auto& node : model.nodes)
      if (node.mesh >= 0)
      {
        ++totalNodesWithMeshes;
        totalInstanceCount += model.meshes[node.mesh].primitives.size();
      }
    result.matrices.reserve(totalNodesWithMeshes);
    result.instances.reserve(totalInstanceCount);
  }

  for (std::size_t i = 0; i < model.nodes.size(); ++i) {
    auto& node = model.nodes[i];
    if (node.mesh >= 0) {
      for (auto prim : model.meshes[node.mesh].primitives) {
        Instance curr{
            .transformInd = static_cast<uint32_t>(result.matrices.size()),
            .meshInd = static_cast<uint32_t>(
                indices.at(gltfPrimitiveToMesh(prim, model))),
            .materialInd = static_cast<uint32_t>(1 + prim.material),
        };
        result.instances.push_back(curr);
      }
      result.matrices.push_back(nodeTransforms[i]);
    }

  }
  return result;
}

etna::VertexByteStreamFormatDescription SceneLoader::getVertexFormatDescription() const
{
  return etna::VertexByteStreamFormatDescription{
    .stride = sizeof(Vertex),
    .attributes = {
      etna::VertexByteStreamFormatDescription::Attribute{
        .format = vk::Format::eR32G32B32A32Sfloat,
        .offset = 0,
      },
      etna::VertexByteStreamFormatDescription::Attribute{
        .format = vk::Format::eR32G32B32A32Sfloat,
        .offset = sizeof(glm::vec4),
      },
    }};
}

static vk::Format getImageFormat(const tinygltf::Image& image)
{
  if (image.bits == 8)
  {
    switch (image.component)
    {
    case 1:
      return vk::Format::eR8Unorm;
    case 2:
      return vk::Format::eR8G8Unorm;
    case 3:
      return vk::Format::eR8G8B8Unorm;
    case 4:
      return vk::Format::eR8G8B8A8Unorm;
    default:
      break;
    }
  }
  ETNA_PANIC("Non-8bit formats aren't supported yet!");
}

SceneLoader::GpuData SceneLoader::uploadGpuData(const tinygltf::Model& model) const
{
  auto& ctx = etna::get_context();
  auto mgr = ctx.createOneShotCmdMgr();
  auto transfer = etna::BlockingTransferHelper({.stagingSize = 1024 * 1024});

  const std::byte* data = reinterpret_cast<const std::byte*>(model.buffers[0].data.data());
  auto vertexDataCpu = std::span{data, model.bufferViews[0].byteLength};

  etna::Buffer vertexData = ctx.createBuffer(etna::Buffer::CreateInfo{
    .size = model.bufferViews[0].byteLength,
    .bufferUsage = vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst,
    .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
    .name = "SM_VertexData"});

  transfer.uploadBuffer(*mgr, vertexData, 0, vertexDataCpu);

  auto indexDataCpu =
    std::span{data + model.bufferViews[0].byteLength, model.bufferViews[1].byteLength};

  etna::Buffer indexData = ctx.createBuffer(etna::Buffer::CreateInfo{
    .size = model.bufferViews[0].byteLength,
    .bufferUsage = vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst,
    .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
    .name = "SM_IndexData"});

  transfer.uploadBuffer(*mgr, indexData, 0, indexDataCpu);

  std::vector<etna::Image> textures;

  for (auto& image : model.images)
  {
    textures.emplace_back(ctx.createImage(etna::Image::CreateInfo{
      .extent =
        vk::Extent3D{
          .width = static_cast<uint32_t>(image.width),
          .height = static_cast<uint32_t>(image.height),
          .depth = 1},
      .name = "texture",
      .format = getImageFormat(image),
      .imageUsage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
      .memoryUsage = VMA_MEMORY_USAGE_GPU_ONLY,
    }));
    const std::byte* imageData = reinterpret_cast<const std::byte*>(image.image.data());
    transfer.uploadImage(*mgr, textures.back(), 0, 0, {imageData, image.image.size()});
  }
  return {std::move(vertexData), std::move(indexData), std::move(textures)};
}
