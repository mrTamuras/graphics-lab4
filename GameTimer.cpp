#include "GameTimer.h"

GameTimer::GameTimer()
{
    Reset();
}

void GameTimer::Reset()
{
    startTime = Clock::now();
    previousTime = startTime;
    stopTime = startTime;

    pausedTime = std::chrono::duration<double>(0);
    deltaTime = 0.0f;
    stopped = false;
}

void GameTimer::Tick()
{
    if (stopped)
    {
        deltaTime = 0.0f;
        return;
    }

    auto currentTime = Clock::now();

    deltaTime = std::chrono::duration<float>(
        currentTime - previousTime).count();

    previousTime = currentTime;
}

void GameTimer::Stop()
{
    if (!stopped)
    {
        stopTime = Clock::now();
        stopped = true;
        deltaTime = 0.0f;
    }
}

void GameTimer::Start()
{
    if (stopped)
    {
        auto currentTime = Clock::now();

        pausedTime += currentTime - stopTime;
        previousTime = currentTime;

        stopped = false;
    }
}

float GameTimer::DeltaTime() const
{
    return deltaTime;
}

float GameTimer::TotalTime() const
{
    auto currentTime = stopped ? stopTime : Clock::now();

    return std::chrono::duration<float>(
        currentTime - startTime - pausedTime).count();
}