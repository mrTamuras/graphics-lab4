#pragma once

#include <vector>
#include "Window.h"
#include "GameComponent.h"
#include "GameTimer.h"

class Game
{
private:
    Window window;

    GameTimer timer;

    std::vector<GameComponent*> components;

    bool Initialize();
    void MainLoop();
    void Shutdown();

public:
    int Run();
    void AddComponent(GameComponent* component);
};