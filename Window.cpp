#include "Window.h"

bool Window::Create(int width, int height, WNDPROC wndProc)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = wndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"DX12Window";

    if (!RegisterClassExW(&wc))
    {
        return false;
    }

    RECT rect = { 0, 0, width, height };

    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"DirectX 12 App",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rect.right - rect.left,
        rect.bottom - rect.top,
        nullptr,
        nullptr,
        instance,
        nullptr
    );

    return hwnd != nullptr;
}

void Window::Show()
{
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
}

HWND Window::GetHandle() const
{
    return hwnd;
}

bool Window::ProcessMessages()
{
    MSG msg = {};

    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
    {
        if (msg.message == WM_QUIT)
        {
            return false;
        }

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return true;
}

void Window::SetTitle(const wchar_t* title)
{
    if (hwnd != nullptr)
    {
        SetWindowTextW(hwnd, title);
    }
}