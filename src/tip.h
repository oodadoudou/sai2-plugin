#pragma once
#include <windows.h>
#include <functional>
#include <string>

namespace tip {
void at(HWND host, const RECT& client, const std::wstring& text);
int over(HWND host, POINT mouse, int count, const std::function<RECT(int)>& rect, const std::function<std::wstring(int)>& name);
void off();
void close();
}
