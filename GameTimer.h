#pragma once

#include <chrono>

class GameTimer
{
private:
    using Clock = std::chrono::steady_clock;

    Clock::time_point startTime;
    Clock::time_point previousTime;
    Clock::time_point stopTime;

    std::chrono::duration<double> pausedTime{ 0 };

    float deltaTime = 0.0f;
    bool stopped = false;

public:
    GameTimer();

    void Reset();
    void Tick();

    void Start();
    void Stop();

    float DeltaTime() const;
    float TotalTime() const;
};