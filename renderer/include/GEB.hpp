#ifndef GEB_HPP
#define GEB_HPP


#include "wsi/OsWindowingManager.hpp"
#include "scene/Camera.hpp"

class Renderer;

class GEB
{
 public:
  GEB();
  void enableGrassRenderer();
  void enableTerrainRenderer();
  void enableStaticRenderer();
  void enableCubeRenderer();
  ~GEB();
  void run();
 private:
  void processInput(float dt);
  void drawFrame();

  void moveCam(Camera& cam, const Keyboard& kb, float dt);
  void rotateCam(Camera& cam, const Mouse& ms, float dt);

 private:
  OsWindowingManager windowing;
  std::unique_ptr<OsWindow> mainWindow;

  float camMoveSpeed = 1;
  float camRotateSpeed = 0.1f;
  float zoomSensitivity = 2.0f;
  Camera mainCam;

  std::unique_ptr<Renderer> renderer;
};

#endif
