#include "App.hpp"

App::App()
{

}

void App::run() {
  {
    GEB geb;
    // geb.enableTerrainRenderer();
    // geb.enableCubeRenderer();
    // geb.enableGrassRenderer();
    geb.enableStaticRenderer();
    geb.run();
  }
}
