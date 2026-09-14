include(common)

# todo fix
# add_subdirectory(scene/baker/)
add_subdirectory(scene/scene_manager/)

add_library(GEB_target
  GEB.cpp
  Renderer.cpp
  WorldRenderer.cpp
  StaticMeshRenderer.cpp
  TerrainGenerator.cpp
  GrassRenderer.cpp
  TonemapCLAHE.cpp
  TonemapReinhardt.cpp
)

target_link_libraries(GEB_target
  PUBLIC wsi
  PRIVATE glfw etna glm::glm gui scene render_utils cr_scene)

target_include_directories(GEB_target
  PUBLIC include
  PRIVATE .
)

target_add_shaders(GEB_target
  shaders/resolve.comp

  shaders/terrain/perlin.comp
  shaders/terrain/normal.comp
  shaders/terrain/lightgen.comp
  shaders/terrain/terrain.vert
  shaders/terrain/terrain.tesc
  shaders/terrain/terrain.tese
  shaders/terrain/terrain.frag

  shaders/tonemap/downscale.comp
  shaders/tonemap/minmax.comp
  shaders/tonemap/hist.comp
  shaders/tonemap/equalize.comp
  shaders/tonemap/cumsum.comp
  shaders/tonemap/tonemap.comp

  shaders/static/render.frag
  shaders/static/render.vert

  shaders/static/static_copy.comp
  shaders/static/static_diff.comp
  shaders/static/cull_instances.comp

  shaders/accumulate/accum.comp
  shaders/accumulate/flatten.comp

  shaders/cube.frag
  shaders/cube.vert

  shaders/grass/grass.frag
  shaders/grass/grass.vert
  shaders/grass/grassGen.comp

  shaders/fxaa.frag
  shaders/fxaa.vert

  shaders/tonemap/reinhardt.comp
)
