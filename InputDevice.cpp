#include "InputDevice.h"
#include <iostream>

using namespace gfw;
using namespace DirectX::SimpleMath;

bool InputDevice::Initialize(HWND hwnd)
{
    hWnd = hwnd;

    RAWINPUTDEVICE devices[2] = {};

    devices[0].usUsagePage = 0x01;
    devices[0].usUsage = 0x02;
    devices[0].dwFlags = 0;
    devices[0].hwndTarget = hWnd;

    devices[1].usUsagePage = 0x01;
    devices[1].usUsage = 0x06;
    devices[1].dwFlags = 0;
    devices[1].hwndTarget = hWnd;

    if (!RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE)))
    {
        std::cout << "Input error: " << GetLastError() << std::endl;
        return false;
    }

    return true;
}

void InputDevice::ProcessRawInput(LPARAM lParam)
{
    RAWINPUT raw = {};
    UINT size = sizeof(raw);

    if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
    {
        return;
    }

    if (raw.header.dwType == RIM_TYPEKEYBOARD)
    {
        OnKeyDown(raw.data.keyboard);
    }
    else if (raw.header.dwType == RIM_TYPEMOUSE)
    {
        OnMouseMove(raw.data.mouse);
    }
}

void InputDevice::OnKeyDown(const RAWKEYBOARD& keyboard)
{
    Keys key = static_cast<Keys>(keyboard.VKey);

    if (keyboard.MakeCode == 42)
    {
        key = Keys::LeftShift;
    }

    if (keyboard.MakeCode == 54)
    {
        key = Keys::RightShift;
    }

    if (keyboard.Flags & RI_KEY_BREAK)
    {
        RemovePressedKey(key);
    }
    else
    {
        AddPressedKey(key);
    }
}

void InputDevice::OnMouseMove(const RAWMOUSE& mouse)
{
    if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN)
        AddPressedKey(Keys::LeftButton);

    if (mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP)
        RemovePressedKey(Keys::LeftButton);

    if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN)
        AddPressedKey(Keys::RightButton);

    if (mouse.usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP)
        RemovePressedKey(Keys::RightButton);

    if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN)
        AddPressedKey(Keys::MiddleButton);

    if (mouse.usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_UP)
        RemovePressedKey(Keys::MiddleButton);

    POINT p = {};
    GetCursorPos(&p);
    ScreenToClient(hWnd, &p);

    MousePosition = Vector2((float)p.x, (float)p.y);
    MouseOffset = Vector2((float)mouse.lLastX, (float)mouse.lLastY);

    MouseWheelDelta = 0;

    if (mouse.usButtonFlags & RI_MOUSE_WHEEL)
    {
        MouseWheelDelta = (short)mouse.usButtonData;
    }
}

void InputDevice::AddPressedKey(Keys key)
{
    keys.insert(key);
}

void InputDevice::RemovePressedKey(Keys key)
{
    keys.erase(key);
}

bool InputDevice::IsKeyDown(Keys key)
{
    return keys.count(key) > 0;
}

void InputDevice::ClearState()
{
    keys.clear();

    MouseOffset = Vector2(0.0f, 0.0f);
    MouseWheelDelta = 0;
}