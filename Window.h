#pragma once

#include <Windows.h>

class Window
{
private:
    HWND hwnd = nullptr;

public:
    bool Create(int width, int height, WNDPROC wndProc);
    void Show();
    HWND GetHandle() const;
    bool ProcessMessages();

    void SetTitle(const wchar_t* title);
};