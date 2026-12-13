#include <winsock2.h>
#include <windows.h>
#include <mutex>
#include <atomic>
#pragma comment(lib, "ws2_32.lib")
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fcntl.h>
#include <io.h>
#include <regex>
#include <string>
#include <thread>

namespace {
constexpr UINT kBoard = WM_APP + 1;
constexpr UINT kResult = WM_APP + 2;
constexpr UINT kEngineClosed = WM_APP + 3;
constexpr int kToggle = 100;
constexpr int kDepth = 101;
constexpr int kBestMove = 102;
HWND toggleButton, depthBox, moveLabel;
HANDLE engineIn = nullptr, engineProcess = nullptr;
std::string fen;
std::string waiting;
bool running = false, searching = false, restart = false;
std::string latestReply = R"({"move":null})";
std::mutex replyLock;
int depth = 11;
constexpr UINT kGeometry = WM_APP + 4;
HWND markers[2]{};
HWND guide{};
POINT guideStart{}, guideEnd{};
RECT boardBounds{}, clipBounds{};
bool flipped = false, hidden = false;
bool formHidden = false;
std::atomic<unsigned> refreshId{0};
ULONGLONG geometryTime = 0;
std::string markedMove;

LRESULT CALLBACK PaintMarker(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg != WM_PAINT) return DefWindowProcW(window, msg, w, l);
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(window, &paint);
    RECT rect;
    GetClientRect(window, &rect);
    if (window == guide) {
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, RGB(90, 225, 125));
        MoveToEx(dc, guideStart.x, guideStart.y, nullptr);
        LineTo(dc, guideEnd.x, guideEnd.y);
        EndPaint(window, &paint);
        return 0;
    }
    for (COLORREF shade : {RGB(22, 160, 74), RGB(72, 254, 123), RGB(36, 200, 91)}) {
        HBRUSH brush = CreateSolidBrush(shade);
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        InflateRect(&rect, -2, -2);
    }
    EndPaint(window, &paint);
    return 0;
}

void DrawMarkers() {
    wchar_t foreground[80]{};
    GetClassNameW(GetForegroundWindow(), foreground, 80);
    const bool visible = !hidden && running && markedMove.size() >= 4 &&
        GetTickCount64() - geometryTime < 1500 && !wcscmp(foreground, L"MozillaWindowClass");
    POINT centers[2]{};
    for (int i = 0; i < 2; ++i) {
        HWND marker = markers[i];
        if (!marker) continue;
        RECT clipped{};
        if (visible) {
            int col = markedMove[2*i] - 'a', row = '8' - markedMove[2*i+1];
            if (flipped) { col = 7-col; row = 7-row; }
            const int width = boardBounds.right - boardBounds.left;
            const int height = boardBounds.bottom - boardBounds.top;
            RECT square{boardBounds.left + col*width/8, boardBounds.top + row*height/8,
                boardBounds.left + (col+1)*width/8, boardBounds.top + (row+1)*height/8};
            IntersectRect(&clipped, &square, &clipBounds);
            centers[i] = {(square.left + square.right)/2, (square.top + square.bottom)/2};
        }
        if (formHidden || IsRectEmpty(&clipped)) ShowWindow(marker, SW_HIDE);
        else SetWindowPos(marker, HWND_TOPMOST, clipped.left, clipped.top,
            clipped.right-clipped.left, clipped.bottom-clipped.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }
    if (!guide) return;
    if (!visible || !formHidden) {
        ShowWindow(guide, SW_HIDE);
        return;
    }
    RECT line{min(centers[0].x,centers[1].x), min(centers[0].y,centers[1].y),
              max(centers[0].x,centers[1].x)+1, max(centers[0].y,centers[1].y)+1};
    RECT bounds;
    if (!IntersectRect(&bounds, &line, &clipBounds)) {
        ShowWindow(guide, SW_HIDE);
        return;
    }
    guideStart = {centers[0].x-bounds.left, centers[0].y-bounds.top};
    guideEnd = {centers[1].x-bounds.left, centers[1].y-bounds.top};
    SetWindowPos(guide, HWND_TOPMOST, bounds.left, bounds.top, bounds.right-bounds.left,
                 bounds.bottom-bounds.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(guide, nullptr, FALSE);
}

void Reply(const std::string& json) {
    std::lock_guard<std::mutex> guard(replyLock);
    latestReply = json;
}

void ShowMove(const std::string& value) {
    SetWindowTextW(moveLabel, std::wstring(value.begin(), value.end()).c_str());
}

bool WriteEngine(const std::string& text) {
    DWORD written = 0;
    return engineIn && WriteFile(engineIn, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
        && written == text.size();
}

void ReadEngine(HWND window, HANDLE output) {
    char buffer[2048];
    std::string line;
    DWORD count;
    while (ReadFile(output, buffer, sizeof(buffer), &count, nullptr) && count) {
        for (DWORD i = 0; i < count; ++i) {
            if (buffer[i] == '\n') {
                if (line.rfind("bestmove ", 0) == 0) {
                    const auto move = line.substr(9, line.find_first_of(" \r", 9) - 9);
                    SendMessageW(window, kResult, 0, reinterpret_cast<LPARAM>(&move));
                }
                line.clear();
            } else {
                line += buffer[i];
            }
        }
    }
    CloseHandle(output);
    PostMessageW(window, kEngineClosed, 0, 0);
}

bool StartEngine(HWND window) {
    if (engineIn) return true;
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return false;
    const auto folder = std::filesystem::path(exe).parent_path() / L"engine" / L"stockfish";
    const auto executable = folder / L"stockfish-windows-x86-64-universal.exe";
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE inputRead = nullptr, outputRead = nullptr, outputWrite = nullptr;
    PROCESS_INFORMATION process{};
    bool started = false;
    if (CreatePipe(&inputRead, &engineIn, &inherit, 0) &&
        CreatePipe(&outputRead, &outputWrite, &inherit, 0) &&
        SetHandleInformation(engineIn, HANDLE_FLAG_INHERIT, 0) &&
        SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0)) {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = inputRead;
        startup.hStdOutput = outputWrite;
        startup.hStdError = outputWrite;
        started = CreateProcessW(executable.c_str(), nullptr, nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup, &process) != FALSE;
    }
    if (inputRead) CloseHandle(inputRead);
    if (outputWrite) CloseHandle(outputWrite);
    if (!started) {
        if (outputRead) CloseHandle(outputRead);
        if (engineIn) CloseHandle(engineIn);
        engineIn = nullptr;
        return false;
    }
    CloseHandle(process.hThread);
    engineProcess = process.hProcess;
    std::thread(ReadEngine, window, outputRead).detach();
    return WriteEngine("uci\n");
}

void BeginSearch() {
    if (!running || fen.empty()) {
        ShowMove(fen.empty() ? waiting : "-");
        return;
    }
    if (!WriteEngine("position fen " + fen + "\ngo depth " + std::to_string(depth) + "\n")) {
        ShowMove("Stockfish stopped responding.");
        return;
    }
    searching = true;
    ShowMove("Calculating...");
}

void RefreshSearch() {
    markedMove.clear();
    DrawMarkers();
    Reply(R"({"move":null})");
    if (searching) {
        if (!restart) WriteEngine("stop\n");
        restart = true;
        ShowMove(!running ? "-" : fen.empty() ? waiting : "Calculating...");
    } else {
        BeginSearch();
    }
}

void ServeBoard(HWND window, SOCKET listener) {
    for (;;) {
        SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET) break;
        DWORD timeout = 1500;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
        char buffer[2048];
        std::string request;
        while (request.size() < 8192 && request.find("\r\n\r\n") == std::string::npos) {
            const int count = recv(client, buffer, sizeof(buffer), 0);
            if (count <= 0) break;
            request.append(buffer, count);
        }
        const auto end = request.find("\r\n\r\n");
        std::string headers = request.substr(0, end);
        for (auto& ch : headers) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        const std::string prefix = "\r\nx-chess-board: ";
        const auto field = headers.find(prefix);
        std::string body = "{}";
        bool ok = end != std::string::npos && field != std::string::npos &&
            request.rfind("GET /42dd077a63d84dda8af896952832fe0c HTTP/1.1\r\n", 0) == 0;
        if (ok) {
            const auto start = field + prefix.size();
            const auto payload = request.substr(start, request.find("\r\n", start) - start);
            ok = payload.size() <= 512;
            if (ok) {
                SendMessageW(window, kBoard, 0, reinterpret_cast<LPARAM>(&payload));
                const std::string geometryHeader = "\r\nx-chess-geometry: ";
                const auto where = headers.find(geometryHeader);
                const char* geometry = where == std::string::npos ? "" :
                    request.c_str() + where + geometryHeader.size();
                SendMessageW(window, kGeometry, 0, reinterpret_cast<LPARAM>(geometry));
                std::lock_guard<std::mutex> guard(replyLock);
                body = "{\"refreshId\":" + std::to_string(refreshId.load()) + "}";
            }
        }
        const std::string response = std::string("HTTP/1.1 ") + (ok ? "200 OK" : "403 Forbidden") +
            "\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
            std::to_string(body.size()) + "\r\n\r\n" + body;
        send(client, response.data(), static_cast<int>(response.size()), 0);
        closesocket(client);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case kGeometry: {
        int orientation = 0;
        RECT board{}, clip{};
        int count = sscanf_s(reinterpret_cast<const char*>(lparam), "%ld %ld %ld %ld %ld %ld %ld %ld %d",
            &board.left,&board.top,&board.right,&board.bottom,&clip.left,&clip.top,&clip.right,&clip.bottom,&orientation);
        if (count == 9 && board.left >= -100000 && board.right <= 100000 && board.top >= -100000 &&
            board.bottom <= 100000 && !IsRectEmpty(&board)) {
            boardBounds = board; clipBounds = clip; flipped = orientation != 0;
            geometryTime = GetTickCount64();
        } else SetRectEmpty(&clipBounds);
        DrawMarkers();
        return 0;
    }
    case WM_TIMER:
        DrawMarkers();
        return 0;
    case WM_HOTKEY:
        if (wparam == 3) {
            ++refreshId;
            fen.clear();
            waiting = "Refreshing the Firefox position...";
            RefreshSearch();
            return 0;
        }
        if (wparam == 2) formHidden = !formHidden;
        else hidden = !hidden;
        ShowWindow(hwnd, hidden || formHidden ? SW_HIDE : SW_SHOWNOACTIVATE);
        DrawMarkers();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == kToggle && HIWORD(wparam) == BN_CLICKED) {
            if (!running && !StartEngine(hwnd)) {
                ShowMove("Could not start Stockfish.");
                return 0;
            }
            running = !running;
            SetWindowTextW(toggleButton, running ? L"Stop analysis" : L"Start analysis");
            RefreshSearch();
        } else if (LOWORD(wparam) == kDepth && HIWORD(wparam) == CBN_SELCHANGE) {
            depth = 1 + static_cast<int>(SendMessageW(depthBox, CB_GETCURSEL, 0, 0));
            if (running) RefreshSearch();
        }
        return 0;
    case kBoard: {
        const auto& payload = *reinterpret_cast<const std::string*>(lparam);
        static const std::regex position(R"(^fen ([prnbqkPRNBQK1-8]+/){7}[prnbqkPRNBQK1-8]+ [wb] [KQkq-]{1,4} ([-]|[a-h][36]) [0-9]+ [0-9]+$)");
        if (std::regex_match(payload, position)) {
            if (payload.substr(4) == fen) return 0;
            fen = payload.substr(4);
        } else {
            fen.clear();
            waiting = payload.rfind("status ", 0) == 0 ? payload.substr(7) : "Waiting for a board.";
        }
        RefreshSearch();
        return 0;
    }
    case kResult: {
        if (!searching) return 0;
        searching = false;
        if (restart) {
            restart = false;
            BeginSearch();
        } else if (running) {
            const auto& move = *reinterpret_cast<const std::string*>(lparam);
            static const std::regex uciMove("[a-h][1-8][a-h][1-8][qrbn]?");
            const bool valid = std::regex_match(move, uciMove);
            markedMove = valid ? move : "";
            DrawMarkers();
            ShowMove(valid ? move : "No legal move.");
            if (valid) Reply("{\"move\":\"" + move + "\",\"fen\":\"" + fen + "\"}");
        }
        return 0;
    }
    case kEngineClosed:
        if (engineIn) CloseHandle(engineIn);
        if (engineProcess) CloseHandle(engineProcess);
        engineIn = engineProcess = nullptr;
        running = searching = restart = false;
        SetWindowTextW(toggleButton, L"Start analysis");
        ShowMove("Stockfish exited.");
        Reply(R"({"move":null})");
        return 0;
    case WM_DESTROY:
        if (guide) DestroyWindow(guide);
        UnregisterHotKey(hwnd, 1);
        UnregisterHotKey(hwnd, 2);
        UnregisterHotKey(hwnd, 3);
        for (auto marker : markers) if (marker) DestroyWindow(marker);
        if (engineIn) {
            WriteEngine("quit\n");
            CloseHandle(engineIn);
        }
        if (engineProcess) CloseHandle(engineProcess);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

HWND Control(HWND parent, const wchar_t* type, const wchar_t* caption, DWORD style,
             int x, int y, int width, int height, int id = 0) {
    const auto child = CreateWindowW(type, caption, WS_CHILD | WS_VISIBLE | style, x, y, width, height,
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    return child;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    waiting = "Open a board and click the Firefox toolbar icon.";
    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProc;
    cls.hInstance = instance;
    cls.lpszClassName = L"ChessLearnDesktop";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    if (!RegisterClassW(&cls)) return 1;
    const HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"Chesshelp Pro",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 320, 189,
        nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    WNDCLASSW squareClass{};
    squareClass.lpfnWndProc = PaintMarker;
    squareClass.hInstance = instance;
    squareClass.lpszClassName = L"ChessLearnGlow";
    if (!RegisterClassW(&squareClass)) return 1;
    for (auto& marker : markers) {
        marker = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED |
            WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, squareClass.lpszClassName, L"", WS_POPUP,
            0,0,0,0,nullptr,nullptr,instance,nullptr);
        if (!marker || !SetLayeredWindowAttributes(marker, 0, 94, LWA_ALPHA) ||
            !SetWindowDisplayAffinity(marker, 0x11)) {
            MessageBoxW(window, L"Windows could not enable capture exclusion for the board highlights.",
                        L"Chesshelp Pro", MB_ICONERROR);
            return 1;
        }
    }
    if (!RegisterHotKey(window, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F8) ||
        !RegisterHotKey(window, 2, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F7) ||
        !RegisterHotKey(window, 3, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9)) {
        MessageBoxW(window, L"A Chesshelp shortcut (Ctrl+Alt+F7, F8 or F9) is already in use.", L"Chesshelp Pro", MB_ICONERROR);
        return 1;
    }
    SetTimer(window, 1, 150, nullptr);
    toggleButton = Control(window, L"BUTTON", L"Start analysis", WS_TABSTOP | BS_PUSHBUTTON,
        14, 14, 282, 29, kToggle);

    Control(window, L"STATIC", L"Analysis depth", 0, 14, 55, 125, 22);
    depthBox = Control(window, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
        157, 51, 139, 230, kDepth);
    for (int i = 1; i <= 30; ++i) {
        const auto label = std::to_wstring(i);
        SendMessageW(depthBox, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(depthBox, CB_SETCURSEL, depth - 1, 0);
    Control(window, L"STATIC", L"Best move", 0, 14, 91, 282, 20);
    moveLabel = Control(window, L"STATIC", L"", 0, 14, 113, 282, 38, kBestMove);
    ShowMove(waiting);
    guide = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED |
        WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, squareClass.lpszClassName, L"", WS_POPUP,
        0,0,0,0,nullptr,nullptr,instance,nullptr);
    DWORD affinity = 0;
    if (!guide || !SetLayeredWindowAttributes(guide, RGB(0,0,0), 73, LWA_COLORKEY | LWA_ALPHA) ||
        !SetWindowDisplayAffinity(guide, 0x11) || !SetWindowDisplayAffinity(window, 0x11) ||
        !GetWindowDisplayAffinity(window, &affinity) || affinity != 0x11) {
        MessageBoxW(nullptr, L"Windows could not confirm capture exclusion.", L"Chesshelp Pro", MB_ICONERROR);
        return 1;
    }
    ShowWindow(window, SW_SHOWNOACTIVATE);
    WSADATA networking{};
    if (WSAStartup(MAKEWORD(2, 2), &networking)) return 1;
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(43871);
    BOOL exclusive = TRUE;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&exclusive), sizeof(exclusive));
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) || listen(listener, 4)) {
        MessageBoxW(window, L"Local port 43871 is already in use.", L"Chesshelp Pro", MB_ICONERROR);
        return 1;
    }
    std::thread(ServeBoard, window, listener).detach();
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return 0;
}
