#pragma once

#include <Windows.h>
#include <unordered_set>
#include "SimpleMath/SimpleMath.h"
#include "Keys.h"

namespace gfw
{
    class InputDevice
    {
    private:
        HWND hWnd = nullptr;
        std::unordered_set<Keys> keys;

    public:
        DirectX::SimpleMath::Vector2 MousePosition{};
        DirectX::SimpleMath::Vector2 MouseOffset{};
        int MouseWheelDelta = 0;

        bool Initialize(HWND hwnd);

        void AddPressedKey(Keys key);
        void RemovePressedKey(Keys key);
        bool IsKeyDown(Keys key);

        void ClearState();

        void ProcessRawInput(LPARAM lParam);
        void OnKeyDown(const RAWKEYBOARD& keyboard);
        void OnMouseMove(const RAWMOUSE& mouse);
    };
}