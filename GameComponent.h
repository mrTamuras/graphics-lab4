#pragma once

class GameComponent
{
public:
    virtual ~GameComponent() = default;

    virtual void Initialize() {}
    virtual void Update(float deltaTime) {}
    virtual void Draw() {}
    virtual void DestroyResources() {}
};