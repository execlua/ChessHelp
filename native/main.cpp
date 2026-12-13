#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <string>
#include <thread>

namespace {
constexpr UINT kMoveMessage = WM_APP + 1;
constexpr WPARAM kWaiting = 1;
constexpr DWORD kExcludeFromCapture = 0x11;
std::wstring moveText;

void Reply(const std::string& json) {
    const auto size = static_cast<std::uint32_t>(json.size());
    std::fwrite(&size, sizeof(size), 1, stdout);
    std::fwrite(json.data(), 1, size, stdout);
    std::fflush(stdout);
}

void ReadMoves(HWND window) {
    std::uint32_t size;
    char json[7];
    while (std::fread(&size, sizeof(size), 1, stdin) == 1) {
        if (size < 2 || size > sizeof(json) ||
            std::fread(json, 1, size, stdin) != size) break;
        if (json[0] != '"' || json[size - 1] != '"') continue;
        if (size == 2) {
            PostMessageW(window, kMoveMessage, 0, 0);
            continue;
        }
        if (size == 3 && json[1] == '?') {
            PostMessageW(window, kMoveMessage, kWaiting, 0);
            continue;
        }
        if (size != 6 && size != 7) continue;
        if (json[1] < 'a' || json[1] > 'h' || json[3] < 'a' || json[3] > 'h' ||
            json[2] < '1' || json[2] > '8' || json[4] < '1' || json[4] > '8') continue;
        const char promotion = size == 7 ? json[5] : 0;
        if (promotion && std::string("qrbn").find(promotion) == std::string::npos) continue;
        WPARAM squares = 0;
        for (unsigned i = 0; i < 4; ++i) {
            squares |= static_cast<WPARAM>(json[i + 1]) << (8 * i);
        }
        PostMessageW(window, kMoveMessage, squares, promotion);
    }
    PostMessageW(window, WM_CLOSE, 0, 0);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case kMoveMessage:
        if (wparam == 0) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        if (wparam == kWaiting) {
            moveText = L"Connected. Waiting for a move.";
        } else {
            moveText = L"Best move  ";
            for (unsigned i = 0; i < 4; ++i) {
                if (i == 2) moveText += L" \u2192 ";
                moveText += static_cast<wchar_t>((wparam >> (8 * i)) & 0xff);
            }
            if (lparam) moveText += static_cast<wchar_t>(lparam);
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT area;
        GetClientRect(hwnd, &area);
        FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        DrawTextW(dc, moveText.c_str(), -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    const bool nativeMode = GetFileType(GetStdHandle(STD_INPUT_HANDLE)) == FILE_TYPE_PIPE;
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);

    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProc;
    cls.hInstance = instance;
    cls.lpszClassName = L"ChessLearnOverlay";
    if (!RegisterClassW(&cls)) {
        Reply(R"({"error":"Could not register the overlay window class"})");
        return 1;
    }

    const DWORD extendedStyle = nativeMode ? WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0;
    const DWORD style = nativeMode ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    HWND window = CreateWindowExW(extendedStyle, cls.lpszClassName, L"ChessLearn Overlay", style,
                                  40, 40, 220, 48, nullptr, nullptr, instance, nullptr);
    if (!window) {
        Reply(R"({"error":"Could not create the overlay window"})");
        return 1;
    }
    if (!SetWindowDisplayAffinity(window, kExcludeFromCapture)) {
        if (!nativeMode) MessageBoxW(window, L"Windows rejected the capture exclusion setting.",
                                     L"ChessLearn Overlay", MB_OK | MB_ICONERROR);
        Reply("{\"error\":\"SetWindowDisplayAffinity failed (Win32 " +
              std::to_string(GetLastError()) + ")\"}");
        DestroyWindow(window);
        return 1;
    }

    std::thread reader;
    if (nativeMode) {
        Reply(R"({"ready":true})");
        reader = std::thread(ReadMoves, window);
    } else {
        moveText = L"Start analysis in Firefox.";
        ShowWindow(window, SW_SHOWNORMAL);
    }
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (reader.joinable()) reader.join();
    return 0;
}
