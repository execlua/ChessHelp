#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <windows.h>
#include <dwmapi.h>

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <random>
#include <regex>
#include <string>
#include <thread>

namespace {

// Messages & Timers
constexpr UINT kBoard = WM_APP + 1;
constexpr UINT kResult = WM_APP + 2;
constexpr UINT kEngineClosed = WM_APP + 3;
constexpr UINT kGeometry = WM_APP + 4;
constexpr UINT kOsInputDone = WM_APP + 5;

constexpr UINT_PTR kMarkerTimerId = 1;
constexpr UINT_PTR kAutoplayTimerId = 2;
constexpr UINT_PTR kStatusTimerId = 3;

// Control IDs
constexpr int kToggleAnalysis = 100;
constexpr int kToggleAutoplay = 101;
constexpr int kDepthCombo = 102;
constexpr int kMethodCombo = 103;
constexpr int kModeCombo = 104;
constexpr int kPresetCombo = 105;
constexpr int kDelayEdit = 106;
constexpr int kMinEdit = 107;
constexpr int kMaxEdit = 108;
constexpr int kMinimizeBtn = 109;
constexpr int kCloseBtn = 110;

// Autoplay Enums
enum AutoplayMethod {
    kMethodOsClick = 0,
    kMethodOsDrag = 1
};

enum AutoplayMode {
    kModeDelayed = 0,
    kModeRandomized = 1
};

enum PresetIndex {
    kPresetNatural = 0,
    kPresetFast = 1,
    kPresetCareful = 2,
    kPresetCustom = 3
};

// Modern Dark / Tournament Gold Theme Palette
constexpr COLORREF kColBg = RGB(18, 18, 24);
constexpr COLORREF kColHeader = RGB(24, 24, 34);
constexpr COLORREF kColCard = RGB(27, 27, 38);
constexpr COLORREF kColInput = RGB(35, 35, 49);
constexpr COLORREF kColInputHover = RGB(44, 44, 62);
constexpr COLORREF kColBorder = RGB(52, 52, 72);
constexpr COLORREF kColGold = RGB(212, 168, 75);
constexpr COLORREF kColGoldHover = RGB(230, 188, 95);
constexpr COLORREF kColYellow = RGB(250, 204, 21);
constexpr COLORREF kColYellowBg = RGB(58, 48, 18);
constexpr COLORREF kColYellowSoft = RGB(38, 34, 18);
constexpr COLORREF kColGreen = RGB(34, 197, 94);
constexpr COLORREF kColGreenBright = RGB(74, 222, 128);
constexpr COLORREF kColRed = RGB(220, 38, 38);
constexpr COLORREF kColRedHover = RGB(239, 68, 68);
constexpr COLORREF kColText = RGB(240, 240, 245);
constexpr COLORREF kColTextMuted = RGB(148, 148, 168);
constexpr COLORREF kColAmber = RGB(245, 158, 11);

// Window & Control Handles
HWND mainWindow = nullptr;
HWND toggleAnalysisBtn = nullptr;
HWND toggleAutoplayBtn = nullptr;
HWND depthCombo = nullptr;
HWND methodCombo = nullptr;
HWND modeCombo = nullptr;
HWND presetCombo = nullptr;
HWND delayEdit = nullptr;
HWND minEdit = nullptr;
HWND maxEdit = nullptr;
HWND minimizeBtn = nullptr;
HWND closeBtn = nullptr;

// GDI Resources
HBRUSH brushBg = nullptr;
HBRUSH brushCard = nullptr;
HBRUSH brushInput = nullptr;
HFONT fontUi = nullptr;
HFONT fontUiBold = nullptr;
HFONT fontSmall = nullptr;
HFONT fontMove = nullptr;
int currentDpi = 96;

// Engine & Game State (UI thread)
HANDLE engineIn = nullptr;
HANDLE engineProcess = nullptr;
std::string fen;
std::string waiting = "Open a board and click the Firefox toolbar icon.";
bool running = false;
bool searching = false;
bool restart = false;
int depth = 11;
std::string currentBestMove;
std::string markedMove;

// Autoplay State (UI thread + shared snapshot under stateLock)
bool autoplayEnabled = false;
AutoplayMethod autoplayMethod = kMethodOsClick;
AutoplayMode autoplayMode = kModeDelayed;
PresetIndex autoplayPreset = kPresetNatural;
int delayMs = 800;
int minDelayMs = 450;
int maxDelayMs = 1600;
bool updatingInputs = false;

std::string pendingAutoplayMove;
std::string pendingAutoplayFen;
std::string lastPlayedFen;
std::string autoplayStatus = "Autoplay idle";
bool osInputActive = false;
std::atomic<unsigned> autoplayGeneration{0};
std::atomic<bool> shuttingDown{false};

// Shared HTTP / Extension Bridge State
std::mutex stateLock;
std::atomic<unsigned> refreshId{0};
ULONGLONG lastExtensionPollTime = 0;

// Overlay State
HWND markers[2]{};
HWND guide = nullptr;
POINT guideStart{}, guideEnd{};
RECT boardBounds{}, clipBounds{};
bool flipped = false;
bool hidden = false;
bool formHidden = false;
ULONGLONG geometryTime = 0;

// ComboBox & Button original WndProcs
WNDPROC origComboProc = nullptr;
WNDPROC origBtnProc = nullptr;
int hoveredControlId = 0;
int activeComboId = 0;

int Scale(int px) {
    return MulDiv(px, currentDpi, 96);
}

std::wstring ToWide(const std::string& text) {
    if (text.empty()) return L"";
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return std::wstring(text.begin(), text.end());
    std::wstring out(needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], needed);
    return out;
}

std::string FormatMoveDisplay(const std::string& move) {
    if (move.size() < 4) return move;
    std::string out = move.substr(0, 2) + " -> " + move.substr(2, 2);
    if (move.size() >= 5) {
        out += "=";
        out += static_cast<char>(toupper(static_cast<unsigned char>(move[4])));
    }
    return out;
}

int ClampInt(int v, int lo, int hi) {
    return (std::max)(lo, (std::min)(hi, v));
}

int ReadEditInt(HWND edit, int fallback, int lo, int hi) {
    wchar_t buf[32]{};
    GetWindowTextW(edit, buf, 32);
    if (!buf[0]) return fallback;
    wchar_t* end = nullptr;
    long val = wcstol(buf, &end, 10);
    if (end == buf) return fallback;
    return ClampInt(static_cast<int>(val), lo, hi);
}

void WriteEditInt(HWND edit, int value) {
    updatingInputs = true;
    SetWindowTextW(edit, std::to_wstring(value).c_str());
    updatingInputs = false;
}

void SyncTimingVisibility() {
    const bool isRand = (autoplayMode == kModeRandomized);
    ShowWindow(delayEdit, isRand ? SW_HIDE : SW_SHOW);
    ShowWindow(minEdit, isRand ? SW_SHOW : SW_HIDE);
    ShowWindow(maxEdit, isRand ? SW_SHOW : SW_HIDE);
}

void ApplyPreset(PresetIndex preset) {
    std::lock_guard<std::mutex> guard(stateLock);
    autoplayPreset = preset;
    if (preset == kPresetNatural) {
        delayMs = 800;
        minDelayMs = 450;
        maxDelayMs = 1600;
    } else if (preset == kPresetFast) {
        delayMs = 250;
        minDelayMs = 150;
        maxDelayMs = 450;
    } else if (preset == kPresetCareful) {
        delayMs = 1600;
        minDelayMs = 900;
        maxDelayMs = 2800;
    }
    if (preset != kPresetCustom) {
        WriteEditInt(delayEdit, delayMs);
        WriteEditInt(minEdit, minDelayMs);
        WriteEditInt(maxEdit, maxDelayMs);
    }
}

void CancelPendingAutoplay(const std::string& reason = "") {
    if (mainWindow) KillTimer(mainWindow, kAutoplayTimerId);
    pendingAutoplayMove.clear();
    pendingAutoplayFen.clear();
    ++autoplayGeneration;
    if (!reason.empty()) autoplayStatus = reason;
    if (mainWindow) InvalidateRect(mainWindow, nullptr, FALSE);
}

std::string MethodJsonName() {
    return autoplayMethod == kMethodOsDrag ? "os_drag" : "os_click";
}

std::string ModeJsonName() {
    return autoplayMode == kModeRandomized ? "randomized" : "delayed";
}

bool IsFirefoxForeground() {
    wchar_t foreground[80]{};
    GetClassNameW(GetForegroundWindow(), foreground, 80);
    return wcscmp(foreground, L"MozillaWindowClass") == 0;
}

void DrawMarkers() {
    const bool visible = !hidden && running && markedMove.size() >= 4 &&
        GetTickCount64() - geometryTime < 1500 && IsFirefoxForeground();
    POINT centers[2]{};
    for (int i = 0; i < 2; ++i) {
        HWND marker = markers[i];
        if (!marker) continue;
        RECT clipped{};
        if (visible) {
            int col = markedMove[2 * i] - 'a';
            int row = '8' - markedMove[2 * i + 1];
            if (flipped) {
                col = 7 - col;
                row = 7 - row;
            }
            const int width = boardBounds.right - boardBounds.left;
            const int height = boardBounds.bottom - boardBounds.top;
            RECT square{
                boardBounds.left + col * width / 8,
                boardBounds.top + row * height / 8,
                boardBounds.left + (col + 1) * width / 8,
                boardBounds.top + (row + 1) * height / 8
            };
            IntersectRect(&clipped, &square, &clipBounds);
            centers[i] = {(square.left + square.right) / 2, (square.top + square.bottom) / 2};
        }
        if (formHidden || IsRectEmpty(&clipped)) {
            ShowWindow(marker, SW_HIDE);
        } else {
            SetWindowPos(marker, HWND_TOPMOST, clipped.left, clipped.top,
                clipped.right - clipped.left, clipped.bottom - clipped.top,
                SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
    }
    if (!guide) return;
    if (!visible || !formHidden) {
        ShowWindow(guide, SW_HIDE);
        return;
    }
    RECT line{
        (std::min)(centers[0].x, centers[1].x),
        (std::min)(centers[0].y, centers[1].y),
        (std::max)(centers[0].x, centers[1].x) + 1,
        (std::max)(centers[0].y, centers[1].y) + 1
    };
    RECT bounds{};
    if (!IntersectRect(&bounds, &line, &clipBounds)) {
        ShowWindow(guide, SW_HIDE);
        return;
    }
    guideStart = {centers[0].x - bounds.left, centers[0].y - bounds.top};
    guideEnd = {centers[1].x - bounds.left, centers[1].y - bounds.top};
    SetWindowPos(guide, HWND_TOPMOST, bounds.left, bounds.top,
        bounds.right - bounds.left, bounds.bottom - bounds.top,
        SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(guide, nullptr, FALSE);
}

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

void InvalidateCardArea() {
    if (mainWindow) InvalidateRect(mainWindow, nullptr, FALSE);
}

void ShowMoveStatus(const std::string& value) {
    currentBestMove = value;
    InvalidateCardArea();
}

bool WriteEngine(const std::string& text) {
    DWORD written = 0;
    return engineIn && WriteFile(engineIn, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
        && written == text.size();
}

void ReadEngine(HWND window, HANDLE output) {
    char buffer[2048];
    std::string line;
    DWORD count = 0;
    while (ReadFile(output, buffer, sizeof(buffer), &count, nullptr) && count) {
        for (DWORD i = 0; i < count; ++i) {
            if (buffer[i] == '\n') {
                if (line.rfind("bestmove ", 0) == 0) {
                    const auto move = line.substr(9, line.find_first_of(" \r", 9) - 9);
                    if (!shuttingDown.load()) {
                        SendMessageW(window, kResult, 0, reinterpret_cast<LPARAM>(&move));
                    }
                }
                line.clear();
            } else {
                line += buffer[i];
            }
        }
    }
    CloseHandle(output);
    if (!shuttingDown.load() && IsWindow(window)) {
        PostMessageW(window, kEngineClosed, 0, 0);
    }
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
        ShowMoveStatus(fen.empty() ? waiting : "-");
        return;
    }
    if (!WriteEngine("position fen " + fen + "\ngo depth " + std::to_string(depth) + "\n")) {
        ShowMoveStatus("Stockfish stopped responding.");
        return;
    }
    searching = true;
    ShowMoveStatus("Calculating...");
}

void RefreshSearch() {
    markedMove.clear();
    CancelPendingAutoplay(autoplayEnabled ? (running ? "Waiting for best move..." : "Autoplay armed") : "Autoplay idle");
    DrawMarkers();
    if (searching) {
        if (!restart) WriteEngine("stop\n");
        restart = true;
        ShowMoveStatus(!running ? "-" : fen.empty() ? waiting : "Calculating...");
    } else {
        BeginSearch();
    }
}

void SendMouseAbsolute(int px, int py, DWORD flags) {
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = (std::max)(1, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1);
    const int vh = (std::max)(1, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = static_cast<LONG>(((px - vx) * 65535.0) / vw + 0.5);
    input.mi.dy = static_cast<LONG>(((py - vy) * 65535.0) / vh + 0.5);
    input.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | flags;
    SendInput(1, &input, sizeof(INPUT));
}

POINT SquarePoint(const RECT& bounds, const RECT& clip, bool isFlipped, int fileIdx, int rankIdx,
                  bool randomize, std::mt19937& rng) {
    int col = fileIdx;
    int row = 7 - rankIdx;
    if (isFlipped) {
        col = 7 - col;
        row = 7 - row;
    }
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    const int sqLeft = bounds.left + col * width / 8;
    const int sqTop = bounds.top + row * height / 8;
    const int sqW = (std::max)(1, width / 8);
    const int sqH = (std::max)(1, height / 8);
    int px = sqLeft + sqW / 2;
    int py = sqTop + sqH / 2;
    if (randomize) {
        const int jitterX = (std::max)(1, sqW / 5);
        const int jitterY = (std::max)(1, sqH / 5);
        std::uniform_int_distribution<int> dx(-jitterX, jitterX);
        std::uniform_int_distribution<int> dy(-jitterY, jitterY);
        px += dx(rng);
        py += dy(rng);
    }
    px = ClampInt(px, clip.left + 2, (std::max)(clip.left + 2, clip.right - 2));
    py = ClampInt(py, clip.top + 2, (std::max)(clip.top + 2, clip.bottom - 2));
    return {px, py};
}

void ExecuteOsAutoplayWorker(HWND window, std::string move, RECT bounds, RECT clip,
                             bool isFlipped, bool isDrag, bool randomize, unsigned gen) {
    std::mt19937 rng(static_cast<unsigned>(GetTickCount64()) ^ (gen * 2654435761u));
    const int fromFile = move[0] - 'a';
    const int fromRank = move[1] - '1';
    const int toFile = move[2] - 'a';
    const int toRank = move[3] - '1';

    const POINT p1 = SquarePoint(bounds, clip, isFlipped, fromFile, fromRank, randomize, rng);
    const POINT p2 = SquarePoint(bounds, clip, isFlipped, toFile, toRank, randomize, rng);

    auto aborted = [&]() -> bool {
        return shuttingDown.load() || autoplayGeneration.load() != gen || !IsFirefoxForeground();
    };

    bool ok = false;
    if (!aborted()) {
        if (isDrag) {
            SendMouseAbsolute(p1.x, p1.y, MOUSEEVENTF_MOVE);
            Sleep(randomize ? 35 : 20);
            if (!aborted()) {
                SendMouseAbsolute(p1.x, p1.y, MOUSEEVENTF_LEFTDOWN);
                const int steps = randomize ? 12 : 8;
                const int stepMs = randomize ? 14 : 10;
                for (int i = 1; i <= steps; ++i) {
                    if (aborted()) break;
                    const double t = static_cast<double>(i) / steps;
                    const double ease = 1.0 - (1.0 - t) * (1.0 - t);
                    const int ix = static_cast<int>(p1.x + (p2.x - p1.x) * ease + 0.5);
                    const int iy = static_cast<int>(p1.y + (p2.y - p1.y) * ease + 0.5);
                    SendMouseAbsolute(ix, iy, MOUSEEVENTF_MOVE);
                    Sleep(stepMs);
                }
                SendMouseAbsolute(p2.x, p2.y, MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTUP);
                ok = !aborted();
            }
        } else {
            SendMouseAbsolute(p1.x, p1.y, MOUSEEVENTF_MOVE);
            Sleep(randomize ? 30 : 15);
            if (!aborted()) {
                SendMouseAbsolute(p1.x, p1.y, MOUSEEVENTF_LEFTDOWN);
                Sleep(randomize ? 28 : 15);
                SendMouseAbsolute(p1.x, p1.y, MOUSEEVENTF_LEFTUP);
                Sleep(randomize ? 55 : 35);
                if (!aborted()) {
                    SendMouseAbsolute(p2.x, p2.y, MOUSEEVENTF_MOVE);
                    Sleep(randomize ? 25 : 15);
                    SendMouseAbsolute(p2.x, p2.y, MOUSEEVENTF_LEFTDOWN);
                    Sleep(randomize ? 28 : 15);
                    SendMouseAbsolute(p2.x, p2.y, MOUSEEVENTF_LEFTUP);
                    ok = !aborted();
                }
            }
        }

        // Promotion picker on chess.com: Q=0, N=1, R=2, B=3 squares inward from destination square
        if (ok && move.size() >= 5) {
            Sleep(130);
            if (!aborted()) {
                int slot = 0;
                switch (move[4]) {
                case 'q': slot = 0; break;
                case 'n': slot = 1; break;
                case 'r': slot = 2; break;
                case 'b': slot = 3; break;
                }
                const int screenToRow = isFlipped ? toRank : (7 - toRank);
                const int rankDelta = (screenToRow == 0) ? (isFlipped ? slot : -slot)
                                                         : (isFlipped ? -slot : slot);
                const int promoRank = ClampInt(toRank + rankDelta, 0, 7);
                const POINT pPromo = SquarePoint(bounds, clip, isFlipped, toFile, promoRank, false, rng);
                SendMouseAbsolute(pPromo.x, pPromo.y, MOUSEEVENTF_MOVE);
                Sleep(25);
                SendMouseAbsolute(pPromo.x, pPromo.y, MOUSEEVENTF_LEFTDOWN);
                Sleep(20);
                SendMouseAbsolute(pPromo.x, pPromo.y, MOUSEEVENTF_LEFTUP);
            }
        }
    }

    if (!shuttingDown.load() && IsWindow(window)) {
        PostMessageW(window, kOsInputDone, ok ? 1 : 0, static_cast<LPARAM>(gen));
    }
}

void ScheduleAutoplayIfNeeded() {
    if (!running || !autoplayEnabled || fen.empty() || markedMove.size() < 4) return;
    if (lastPlayedFen == fen || osInputActive) return;

    int waitMs = delayMs;
    if (autoplayMode == kModeRandomized) {
        const int lo = (std::min)(minDelayMs, maxDelayMs);
        const int hi = (std::max)(minDelayMs, maxDelayMs);
        static std::mt19937 rng(static_cast<unsigned>(GetTickCount64()));
        std::uniform_int_distribution<int> dist(lo, hi);
        waitMs = dist(rng);
    }
    waitMs = ClampInt(waitMs, 20, 30000);
    pendingAutoplayMove = markedMove;
    pendingAutoplayFen = fen;
    autoplayStatus = "Playing " + FormatMoveDisplay(markedMove) + " in " + std::to_string(waitMs) + " ms";
    SetTimer(mainWindow, kAutoplayTimerId, static_cast<UINT>(waitMs), nullptr);
    InvalidateCardArea();
}

void ExecuteScheduledAutoplay() {
    KillTimer(mainWindow, kAutoplayTimerId);
    if (!running || !autoplayEnabled || pendingAutoplayMove.empty() || fen != pendingAutoplayFen) {
        CancelPendingAutoplay();
        return;
    }
    if (lastPlayedFen == fen) return;

    // OS Click / Drag methods require Firefox focused & fresh geometry
    if (!IsFirefoxForeground() || IsRectEmpty(&clipBounds) || GetTickCount64() - geometryTime >= 1500) {
        autoplayStatus = "Focus Firefox board to autoplay";
        SetTimer(mainWindow, kAutoplayTimerId, 160, nullptr);
        InvalidateCardArea();
        return;
    }

    if (osInputActive) return;
    osInputActive = true;
    lastPlayedFen = fen;
    const unsigned gen = ++autoplayGeneration;
    const std::string moveToPlay = pendingAutoplayMove;
    pendingAutoplayMove.clear();
    pendingAutoplayFen.clear();
    autoplayStatus = (autoplayMethod == kMethodOsDrag ? "Dragging " : "Clicking ") + FormatMoveDisplay(moveToPlay);
    InvalidateCardArea();

    std::thread(ExecuteOsAutoplayWorker, mainWindow, moveToPlay, boardBounds, clipBounds,
        flipped, autoplayMethod == kMethodOsDrag, autoplayMode == kModeRandomized, gen).detach();
}

std::string BuildStatusJson() {
    std::lock_guard<std::mutex> guard(stateLock);
    return "{\"refreshId\":" + std::to_string(refreshId.load()) +
        ",\"autoplay\":{\"enabled\":" + std::string(autoplayEnabled ? "true" : "false") +
        ",\"method\":\"" + MethodJsonName() + "\"" +
        ",\"mode\":\"" + ModeJsonName() + "\"" +
        ",\"delayMs\":" + std::to_string(delayMs) +
        ",\"minMs\":" + std::to_string(minDelayMs) +
        ",\"maxMs\":" + std::to_string(maxDelayMs) + "}}";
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
        std::string headers = end == std::string::npos ? "" : request.substr(0, end);
        for (auto& ch : headers) {
            if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        }
        const std::string prefix = "\r\nx-chess-board: ";
        const auto field = headers.find(prefix);
        std::string body = "{}";
        bool ok = end != std::string::npos && field != std::string::npos &&
            request.rfind("GET /42dd077a63d84dda8af896952832fe0c HTTP/1.1\r\n", 0) == 0;
        if (ok) {
            const auto start = field + prefix.size();
            const auto lineEnd = request.find("\r\n", start);
            const auto payload = lineEnd == std::string::npos ? "" : request.substr(start, lineEnd - start);
            ok = !payload.empty() && payload.size() <= 512;
            if (ok) {
                {
                    std::lock_guard<std::mutex> guard(stateLock);
                    lastExtensionPollTime = GetTickCount64();
                }
                SendMessageW(window, kBoard, 0, reinterpret_cast<LPARAM>(&payload));
                const std::string geometryHeader = "\r\nx-chess-geometry: ";
                const auto where = headers.find(geometryHeader);
                std::string geometryStr;
                if (where != std::string::npos) {
                    const auto gStart = where + geometryHeader.size();
                    const auto gEnd = request.find("\r\n", gStart);
                    if (gEnd != std::string::npos && gEnd >= gStart) {
                        geometryStr = request.substr(gStart, gEnd - gStart);
                    }
                }
                SendMessageW(window, kGeometry, 0, reinterpret_cast<LPARAM>(geometryStr.c_str()));
                body = BuildStatusJson();
            }
        }
        const std::string response = std::string("HTTP/1.1 ") + (ok ? "200 OK" : "403 Forbidden") +
            "\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
            std::to_string(body.size()) + "\r\n\r\n" + body;
        send(client, response.data(), static_cast<int>(response.size()), 0);
        closesocket(client);
    }
}

void FillSharpRect(HDC dc, const RECT& r, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void FillRoundRect(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    if (radius <= 0) {
        FillSharpRect(dc, r, fill, border);
        return;
    }
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void EnsureComboListStealth(HWND combo) {
    COMBOBOXINFO cbi{};
    cbi.cbSize = sizeof(cbi);
    if (!GetComboBoxInfo(combo, &cbi) || !cbi.hwndList) return;
    const LONG_PTR ex = GetWindowLongPtrW(cbi.hwndList, GWL_EXSTYLE);
    if ((ex & WS_EX_LAYERED) == 0) {
        SetWindowLongPtrW(cbi.hwndList, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        SetLayeredWindowAttributes(cbi.hwndList, 0, 255, LWA_ALPHA);
    }
    SetWindowDisplayAffinity(cbi.hwndList, 0x11);
}

void DrawOwnerButton(const DRAWITEMSTRUCT* dis) {
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    const bool hovered = (hoveredControlId == static_cast<int>(dis->CtlID));
    const int id = static_cast<int>(dis->CtlID);

    if (id == kMinimizeBtn || id == kCloseBtn) {
        COLORREF bg = kColHeader;
        COLORREF border = kColHeader;
        if (id == kCloseBtn && (hovered || pressed)) {
            bg = kColRed;
            border = kColRedHover;
        } else if (hovered || pressed) {
            bg = kColInputHover;
            border = kColYellow;
        }
        FillSharpRect(dc, r, bg, border);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kColText);
        SelectObject(dc, fontUiBold);
        DrawTextW(dc, id == kCloseBtn ? L"\u00D7" : L"\u2014", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    COLORREF fill = kColInput;
    COLORREF border = kColBorder;
    COLORREF textCol = kColText;
    std::wstring label;

    if (id == kToggleAnalysis) {
        if (running) {
            fill = hovered ? kColRedHover : kColRed;
            border = hovered ? RGB(252, 165, 165) : fill;
            textCol = RGB(255, 255, 255);
            label = L"Stop Analysis";
        } else {
            fill = hovered ? kColYellow : kColGold;
            border = hovered ? RGB(254, 240, 138) : kColGoldHover;
            textCol = RGB(20, 20, 26);
            label = L"Start Analysis";
        }
    } else if (id == kToggleAutoplay) {
        if (autoplayEnabled) {
            fill = hovered ? kColGreenBright : kColGreen;
            border = hovered ? RGB(187, 247, 208) : fill;
            textCol = RGB(14, 24, 18);
            label = L"Autoplay: ON";
        } else {
            fill = hovered ? kColInputHover : kColInput;
            border = hovered ? kColYellow : kColBorder;
            textCol = kColText;
            label = L"Autoplay: OFF";
        }
    }

    if (pressed) OffsetRect(&r, 0, 1);
    FillSharpRect(dc, r, fill, border);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, textCol);
    SelectObject(dc, fontUiBold);
    DrawTextW(dc, label.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void DrawOwnerComboItem(const DRAWITEMSTRUCT* dis) {
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    const LRESULT curSel = SendMessageW(dis->hwndItem, CB_GETCURSEL, 0, 0);
    const bool isCurrent = (dis->itemID != static_cast<UINT>(-1) &&
                            static_cast<LRESULT>(dis->itemID) == curSel);
    const bool highlighted = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF bg = kColInput;
    COLORREF textCol = kColText;
    if (highlighted) {
        bg = kColYellowBg;
        textCol = kColYellow;
    } else if (isCurrent) {
        bg = kColYellowSoft;
        textCol = kColYellow;
    }

    HBRUSH br = CreateSolidBrush(bg);
    FillRect(dc, &r, br);
    DeleteObject(br);

    if (highlighted || isCurrent) {
        RECT bar{r.left, r.top, r.left + Scale(3), r.bottom};
        HBRUSH barBr = CreateSolidBrush(highlighted ? kColYellow : kColGold);
        FillRect(dc, &bar, barBr);
        DeleteObject(barBr);
    }

    if (dis->itemID != static_cast<UINT>(-1)) {
        wchar_t text[128]{};
        const LRESULT len = SendMessageW(dis->hwndItem, CB_GETLBTEXT, dis->itemID, reinterpret_cast<LPARAM>(text));
        if (len != CB_ERR) {
            RECT textRect = r;
            textRect.left += Scale(10);
            textRect.right -= Scale(8);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, textCol);
            SelectObject(dc, (highlighted || isCurrent) ? fontUiBold : fontUi);
            DrawTextW(dc, text, -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
}

LRESULT CALLBACK ComboSubclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT r;
        GetClientRect(hwnd, &r);
        const int id = GetDlgCtrlID(hwnd);
        const bool dropped = (SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0) != 0);
        const bool focused = (GetFocus() == hwnd);
        const bool hovered = (hoveredControlId == id);
        const bool activeLit = (activeComboId == id);
        const bool litYellow = (dropped || focused || hovered || activeLit);

        FillSharpRect(dc, r, (dropped || hovered) ? kColInputHover : kColInput,
                      litYellow ? kColYellow : kColBorder);
        if (litYellow) {
            RECT inner = r;
            InflateRect(&inner, -1, -1);
            HPEN glowPen = CreatePen(PS_SOLID, 1, kColGold);
            HGDIOBJ oldPen = SelectObject(dc, glowPen);
            HGDIOBJ oldBr = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, inner.left, inner.top, inner.right, inner.bottom);
            SelectObject(dc, oldBr);
            SelectObject(dc, oldPen);
            DeleteObject(glowPen);
        }

        const LRESULT idx = SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
        if (idx != CB_ERR) {
            wchar_t text[128]{};
            if (SendMessageW(hwnd, CB_GETLBTEXT, idx, reinterpret_cast<LPARAM>(text)) != CB_ERR) {
                RECT tr = r;
                tr.left += Scale(10);
                tr.right -= Scale(24);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, litYellow ? kColYellow : kColText);
                SelectObject(dc, fontUi);
                DrawTextW(dc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
        }

        // Draw chevron arrow
        RECT ar = r;
        ar.left = ar.right - Scale(22);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, litYellow ? kColYellow : kColTextMuted);
        SelectObject(dc, fontSmall);
        DrawTextW(dc, L"\u25BE", -1, &ar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_MOUSEMOVE) {
        const int id = GetDlgCtrlID(hwnd);
        if (hoveredControlId != id) {
            hoveredControlId = id;
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (hoveredControlId == GetDlgCtrlID(hwnd)) {
            hoveredControlId = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    return CallWindowProcW(origComboProc, hwnd, msg, wparam, lparam);
}

void PaintMainWindow(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC memDc = nullptr;
    HBITMAP memBmp = nullptr;
    HGDIOBJ oldBmp = nullptr;

    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    const int W = client.right;
    const int H = client.bottom;

    memDc = CreateCompatibleDC(dc);
    memBmp = CreateCompatibleBitmap(dc, W, H);
    oldBmp = SelectObject(memDc, memBmp);

    // Base background & 1px outer frame
    FillRect(memDc, &client, brushBg);
    HPEN borderPen = CreatePen(PS_SOLID, 1, kColBorder);
    HGDIOBJ oldPen = SelectObject(memDc, borderPen);
    HGDIOBJ oldBr = SelectObject(memDc, GetStockObject(NULL_BRUSH));
    Rectangle(memDc, 0, 0, W, H);
    SelectObject(memDc, oldBr);
    SelectObject(memDc, oldPen);
    DeleteObject(borderPen);

    // Custom Header Bar
    RECT headerRect{1, 1, W - 1, Scale(44)};
    HBRUSH hdrBr = CreateSolidBrush(kColHeader);
    FillRect(memDc, &headerRect, hdrBr);
    DeleteObject(hdrBr);

    HPEN divPen = CreatePen(PS_SOLID, 1, kColBorder);
    oldPen = SelectObject(memDc, divPen);
    MoveToEx(memDc, 1, Scale(44), nullptr);
    LineTo(memDc, W - 1, Scale(44));
    SelectObject(memDc, oldPen);
    DeleteObject(divPen);

    // Logo Badge + Title + Stealth Pill
    RECT logoBox{Scale(14), Scale(10), Scale(38), Scale(34)};
    FillRoundRect(memDc, logoBox, Scale(7), kColGold, kColGold);
    SetBkMode(memDc, TRANSPARENT);
    SetTextColor(memDc, RGB(20, 20, 26));
    SelectObject(memDc, fontUiBold);
    DrawTextW(memDc, L"\u265E", -1, &logoBox, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT titleRect{Scale(46), Scale(10), Scale(180), Scale(34)};
    SetTextColor(memDc, kColText);
    SelectObject(memDc, fontUiBold);
    DrawTextW(memDc, L"Chesshelp Pro", -1, &titleRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT stealthPill{Scale(156), Scale(13), Scale(224), Scale(31)};
    FillRoundRect(memDc, stealthPill, Scale(10), RGB(22, 42, 32), kColGreen);
    SetTextColor(memDc, kColGreenBright);
    SelectObject(memDc, fontSmall);
    DrawTextW(memDc, L"STEALTH", -1, &stealthPill, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Connection Status Row
    ULONGLONG lastPoll = 0;
    {
        std::lock_guard<std::mutex> guard(stateLock);
        lastPoll = lastExtensionPollTime;
    }
    const bool linked = (lastPoll > 0 && GetTickCount64() - lastPoll < 1800);
    RECT statusCard{Scale(14), Scale(54), W - Scale(14), Scale(80)};
    FillRoundRect(memDc, statusCard, Scale(8), kColCard, kColBorder);

    HBRUSH dotBr = CreateSolidBrush(linked ? kColGreenBright : kColAmber);
    HPEN dotPen = CreatePen(PS_SOLID, 1, linked ? kColGreenBright : kColAmber);
    oldBr = SelectObject(memDc, dotBr);
    oldPen = SelectObject(memDc, dotPen);
    Ellipse(memDc, Scale(24), Scale(63), Scale(32), Scale(71));
    SelectObject(memDc, oldBr);
    SelectObject(memDc, oldPen);
    DeleteObject(dotBr);
    DeleteObject(dotPen);

    RECT statusTextRect{Scale(38), Scale(54), W - Scale(22), Scale(80)};
    SetTextColor(memDc, linked ? kColText : kColTextMuted);
    SelectObject(memDc, fontSmall);
    DrawTextW(memDc, linked ? L"Firefox link active  \u2022  127.0.0.1:43871"
                            : L"Waiting for Firefox extension link...",
              -1, &statusTextRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Best Move Card
    RECT moveCard{Scale(14), Scale(138), W - Scale(14), Scale(224)};
    FillRoundRect(memDc, moveCard, Scale(12), kColCard, kColBorder);

    RECT moveHeaderLeft{Scale(26), Scale(146), Scale(140), Scale(164)};
    SetTextColor(memDc, kColTextMuted);
    SelectObject(memDc, fontSmall);
    DrawTextW(memDc, L"BEST MOVE", -1, &moveHeaderLeft, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT moveHeaderRight{Scale(130), Scale(146), W - Scale(26), Scale(164)};
    SetTextColor(memDc, autoplayEnabled ? kColGreenBright : kColTextMuted);
    DrawTextW(memDc, ToWide(autoplayStatus).c_str(), -1, &moveHeaderRight,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT moveBody{Scale(24), Scale(168), W - Scale(24), Scale(214)};
    FillRoundRect(memDc, moveBody, Scale(8), kColInput, RGB(44, 44, 60));
    const bool isMoveReady = (running && markedMove.size() >= 4 && currentBestMove == markedMove);
    SetTextColor(memDc, isMoveReady ? kColGreenBright : kColText);
    SelectObject(memDc, isMoveReady ? fontMove : fontUi);
    const std::wstring moveText = ToWide(isMoveReady ? FormatMoveDisplay(currentBestMove) : currentBestMove);
    DrawTextW(memDc, moveText.c_str(), -1, &moveBody, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Engine Settings Card
    RECT engineCard{Scale(14), Scale(234), W - Scale(14), Scale(288)};
    FillRoundRect(memDc, engineCard, Scale(12), kColCard, kColBorder);

    RECT depthLbl{Scale(26), Scale(244), Scale(180), Scale(278)};
    SetTextColor(memDc, kColText);
    SelectObject(memDc, fontUi);
    DrawTextW(memDc, L"Search Depth", -1, &depthLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Autoplay Settings Card
    RECT autoCard{Scale(14), Scale(298), W - Scale(14), Scale(476)};
    FillRoundRect(memDc, autoCard, Scale(12), kColCard, kColBorder);

    RECT autoTitle{Scale(26), Scale(306), W - Scale(26), Scale(324)};
    SetTextColor(memDc, kColGold);
    SelectObject(memDc, fontSmall);
    DrawTextW(memDc, L"AUTOPLAY CONFIGURATION", -1, &autoTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SetTextColor(memDc, kColText);
    SelectObject(memDc, fontUi);
    RECT methodLbl{Scale(26), Scale(332), Scale(140), Scale(360)};
    DrawTextW(memDc, L"Input Method", -1, &methodLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT modeLbl{Scale(26), Scale(368), Scale(140), Scale(396)};
    DrawTextW(memDc, L"Timing Mode", -1, &modeLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT presetLbl{Scale(26), Scale(404), Scale(140), Scale(432)};
    DrawTextW(memDc, L"Preset", -1, &presetLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (autoplayMode == kModeDelayed) {
        RECT delayLbl{Scale(26), Scale(440), Scale(140), Scale(468)};
        DrawTextW(memDc, L"Delay (ms)", -1, &delayLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT box{Scale(164), Scale(440), W - Scale(26), Scale(466)};
        FillRoundRect(memDc, box, Scale(8), kColInput, kColBorder);
    } else {
        RECT minLbl{Scale(26), Scale(440), Scale(95), Scale(468)};
        DrawTextW(memDc, L"Min (ms)", -1, &minLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT minBox{Scale(96), Scale(440), Scale(182), Scale(466)};
        FillRoundRect(memDc, minBox, Scale(8), kColInput, kColBorder);

        RECT maxLbl{Scale(194), Scale(440), Scale(256), Scale(468)};
        DrawTextW(memDc, L"Max", -1, &maxLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT maxBox{Scale(246), Scale(440), W - Scale(26), Scale(466)};
        FillRoundRect(memDc, maxBox, Scale(8), kColInput, kColBorder);
    }

    // Footer Hotkey Hints
    RECT footer{Scale(14), Scale(482), W - Scale(14), Scale(504)};
    SetTextColor(memDc, kColTextMuted);
    SelectObject(memDc, fontSmall);
    DrawTextW(memDc, L"Ctrl+Alt+F7 Guide  \u2022  F8 Hide All  \u2022  F9 Resync", -1, &footer,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    BitBlt(dc, 0, 0, W, H, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    EndPaint(hwnd, &ps);
}

void CreateFonts() {
    if (fontUi) DeleteObject(fontUi);
    if (fontUiBold) DeleteObject(fontUiBold);
    if (fontSmall) DeleteObject(fontSmall);
    if (fontMove) DeleteObject(fontMove);

    fontUi = CreateFontW(-Scale(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    fontUiBold = CreateFontW(-Scale(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    fontSmall = CreateFontW(-Scale(11), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    fontMove = CreateFontW(-Scale(20), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, L"Consolas");
}

LRESULT CALLBACK ButtonHoverProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_MOUSEMOVE) {
        const int id = GetDlgCtrlID(hwnd);
        if (hoveredControlId != id) {
            hoveredControlId = id;
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (hoveredControlId == GetDlgCtrlID(hwnd)) {
            hoveredControlId = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    return CallWindowProcW(origBtnProc, hwnd, msg, wparam, lparam);
}

HWND MakeControl(HWND parent, const wchar_t* type, const wchar_t* caption, DWORD style,
                 int x, int y, int w, int h, int id) {
    HWND child = CreateWindowW(type, caption, WS_CHILD | WS_VISIBLE | style,
        Scale(x), Scale(y), Scale(w), Scale(h),
        parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(fontUi), TRUE);
    if ((style & BS_OWNERDRAW) == BS_OWNERDRAW) {
        WNDPROC prev = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(child, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ButtonHoverProc)));
        if (!origBtnProc) origBtnProc = prev;
    }
    return child;
}

HWND MakeDarkCombo(HWND parent, int x, int y, int w, int dropH, int id) {
    HWND cb = MakeControl(parent, L"COMBOBOX", L"",
        WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        x, y, w, dropH, id);
    if (!origComboProc) {
        origComboProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(cb, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ComboSubclassProc)));
    } else {
        SetWindowLongPtrW(cb, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ComboSubclassProc));
    }
    SendMessageW(cb, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Scale(24));
    SendMessageW(cb, CB_SETITEMHEIGHT, 0, Scale(24));
    EnsureComboListStealth(cb);
    return cb;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_NCHITTEST: {
        POINT pt{static_cast<short>(LOWORD(lparam)), static_cast<short>(HIWORD(lparam))};
        ScreenToClient(hwnd, &pt);
        if (pt.y >= 0 && pt.y <= Scale(44) && pt.x < Scale(364 - 72)) {
            return HTCAPTION;
        }
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintMainWindow(hwnd);
        return 0;
    case WM_MEASUREITEM: {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
        if (mis) mis->itemHeight = Scale(24);
        return TRUE;
    }
    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lparam);
        if (!dis) return FALSE;
        if (dis->CtlType == ODT_BUTTON) {
            DrawOwnerButton(dis);
            return TRUE;
        }
        if (dis->CtlType == ODT_COMBOBOX) {
            DrawOwnerComboItem(dis);
            return TRUE;
        }
        return FALSE;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        SetTextColor(hdc, kColText);
        SetBkColor(hdc, kColInput);
        return reinterpret_cast<LRESULT>(brushInput);
    }
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = reinterpret_cast<HDC>(wparam);
        SetTextColor(hdc, kColText);
        SetBkColor(hdc, kColInput);
        return reinterpret_cast<LRESULT>(brushInput);
    }
    case WM_MOUSEMOVE:
        if (hoveredControlId != 0) {
            hoveredControlId = 0;
            InvalidateRect(toggleAnalysisBtn, nullptr, FALSE);
            InvalidateRect(toggleAutoplayBtn, nullptr, FALSE);
            InvalidateRect(minimizeBtn, nullptr, FALSE);
            InvalidateRect(closeBtn, nullptr, FALSE);
        }
        return 0;
    case kGeometry: {
        int orientation = 0;
        RECT board{}, clip{};
        const int count = sscanf_s(reinterpret_cast<const char*>(lparam),
            "%ld %ld %ld %ld %ld %ld %ld %ld %d",
            &board.left, &board.top, &board.right, &board.bottom,
            &clip.left, &clip.top, &clip.right, &clip.bottom, &orientation);
        if (count == 9 && board.left >= -100000 && board.right <= 100000 &&
            board.top >= -100000 && board.bottom <= 100000 && !IsRectEmpty(&board)) {
            boardBounds = board;
            clipBounds = clip;
            flipped = (orientation != 0);
            geometryTime = GetTickCount64();
        } else {
            SetRectEmpty(&clipBounds);
        }
        DrawMarkers();
        return 0;
    }
    case WM_TIMER:
        if (wparam == kMarkerTimerId) {
            DrawMarkers();
        } else if (wparam == kAutoplayTimerId) {
            ExecuteScheduledAutoplay();
        } else if (wparam == kStatusTimerId) {
            InvalidateCardArea();
        }
        return 0;
    case kOsInputDone: {
        if (static_cast<unsigned>(lparam) == autoplayGeneration.load()) {
            osInputActive = false;
            autoplayStatus = wparam ? "Move placed; awaiting next turn" : "OS move cancelled";
            InvalidateCardArea();
        }
        return 0;
    }
    case WM_HOTKEY:
        if (wparam == 3) {
            ++refreshId;
            fen.clear();
            lastPlayedFen.clear();
            waiting = "Refreshing the Firefox position...";
            RefreshSearch();
            return 0;
        }
        if (wparam == 2) formHidden = !formHidden;
        else hidden = !hidden;
        ShowWindow(hwnd, hidden || formHidden ? SW_HIDE : SW_SHOWNOACTIVATE);
        DrawMarkers();
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wparam);
        const int code = HIWORD(wparam);
        if (id == kDepthCombo || id == kMethodCombo || id == kModeCombo || id == kPresetCombo) {
            if (code == CBN_DROPDOWN) {
                EnsureComboListStealth(reinterpret_cast<HWND>(lparam));
                activeComboId = id;
                InvalidateRect(depthCombo, nullptr, FALSE);
                InvalidateRect(methodCombo, nullptr, FALSE);
                InvalidateRect(modeCombo, nullptr, FALSE);
                InvalidateRect(presetCombo, nullptr, FALSE);
                return 0;
            }
            if (code == CBN_CLOSEUP) {
                InvalidateRect(reinterpret_cast<HWND>(lparam), nullptr, FALSE);
                return 0;
            }
        }
        if (id == kCloseBtn && code == BN_CLICKED) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == kMinimizeBtn && code == BN_CLICKED) {
            ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        if (id == kToggleAnalysis && code == BN_CLICKED) {
            if (!running && !StartEngine(hwnd)) {
                ShowMoveStatus("Could not start Stockfish.");
                return 0;
            }
            running = !running;
            lastPlayedFen.clear();
            InvalidateRect(toggleAnalysisBtn, nullptr, FALSE);
            RefreshSearch();
        } else if (id == kToggleAutoplay && code == BN_CLICKED) {
            {
                std::lock_guard<std::mutex> guard(stateLock);
                autoplayEnabled = !autoplayEnabled;
            }
            lastPlayedFen.clear();
            if (!autoplayEnabled) {
                CancelPendingAutoplay("Autoplay idle");
            } else {
                autoplayStatus = running ? "Autoplay armed" : "Start analysis to autoplay";
                ScheduleAutoplayIfNeeded();
            }
            InvalidateRect(toggleAutoplayBtn, nullptr, FALSE);
            InvalidateCardArea();
        } else if (id == kDepthCombo && code == CBN_SELCHANGE) {
            activeComboId = kDepthCombo;
            depth = 1 + static_cast<int>(SendMessageW(depthCombo, CB_GETCURSEL, 0, 0));
            InvalidateRect(depthCombo, nullptr, FALSE);
            InvalidateRect(methodCombo, nullptr, FALSE);
            InvalidateRect(modeCombo, nullptr, FALSE);
            InvalidateRect(presetCombo, nullptr, FALSE);
            if (running) RefreshSearch();
        } else if (id == kMethodCombo && code == CBN_SELCHANGE) {
            activeComboId = kMethodCombo;
            const int sel = static_cast<int>(SendMessageW(methodCombo, CB_GETCURSEL, 0, 0));
            {
                std::lock_guard<std::mutex> guard(stateLock);
                autoplayMethod = static_cast<AutoplayMethod>(ClampInt(sel, 0, 1));
            }
            lastPlayedFen.clear();
            CancelPendingAutoplay();
            if (autoplayEnabled) ScheduleAutoplayIfNeeded();
            InvalidateRect(depthCombo, nullptr, FALSE);
            InvalidateRect(methodCombo, nullptr, FALSE);
            InvalidateRect(modeCombo, nullptr, FALSE);
            InvalidateRect(presetCombo, nullptr, FALSE);
            InvalidateCardArea();
        } else if (id == kModeCombo && code == CBN_SELCHANGE) {
            activeComboId = kModeCombo;
            const int sel = static_cast<int>(SendMessageW(modeCombo, CB_GETCURSEL, 0, 0));
            {
                std::lock_guard<std::mutex> guard(stateLock);
                autoplayMode = static_cast<AutoplayMode>(ClampInt(sel, 0, 1));
            }
            SyncTimingVisibility();
            CancelPendingAutoplay();
            if (autoplayEnabled) ScheduleAutoplayIfNeeded();
            InvalidateRect(depthCombo, nullptr, FALSE);
            InvalidateRect(methodCombo, nullptr, FALSE);
            InvalidateRect(modeCombo, nullptr, FALSE);
            InvalidateRect(presetCombo, nullptr, FALSE);
            InvalidateCardArea();
        } else if (id == kPresetCombo && code == CBN_SELCHANGE) {
            activeComboId = kPresetCombo;
            const int sel = static_cast<int>(SendMessageW(presetCombo, CB_GETCURSEL, 0, 0));
            ApplyPreset(static_cast<PresetIndex>(ClampInt(sel, 0, 3)));
            CancelPendingAutoplay();
            if (autoplayEnabled) ScheduleAutoplayIfNeeded();
            InvalidateRect(depthCombo, nullptr, FALSE);
            InvalidateRect(methodCombo, nullptr, FALSE);
            InvalidateRect(modeCombo, nullptr, FALSE);
            InvalidateRect(presetCombo, nullptr, FALSE);
            InvalidateCardArea();
        } else if ((id == kDelayEdit || id == kMinEdit || id == kMaxEdit) && code == EN_CHANGE && !updatingInputs) {
            {
                std::lock_guard<std::mutex> guard(stateLock);
                delayMs = ReadEditInt(delayEdit, delayMs, 20, 30000);
                minDelayMs = ReadEditInt(minEdit, minDelayMs, 20, 30000);
                maxDelayMs = ReadEditInt(maxEdit, maxDelayMs, 20, 30000);
                autoplayPreset = kPresetCustom;
            }
            SendMessageW(presetCombo, CB_SETCURSEL, kPresetCustom, 0);
            InvalidateRect(presetCombo, nullptr, FALSE);
        }
        return 0;
    }
    case kBoard: {
        const auto& payload = *reinterpret_cast<const std::string*>(lparam);
        static const std::regex position(
            R"(^fen ([prnbqkPRNBQK1-8]+/){7}[prnbqkPRNBQK1-8]+ [wb] [KQkq-]{1,4} ([-]|[a-h][36]) [0-9]+ [0-9]+$)");
        if (std::regex_match(payload, position)) {
            const std::string nextFen = payload.substr(4);
            if (nextFen == fen) return 0;
            fen = nextFen;
            lastPlayedFen.clear();
        } else {
            fen.clear();
            lastPlayedFen.clear();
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
            ShowMoveStatus(valid ? move : "No legal move.");
            if (valid) ScheduleAutoplayIfNeeded();
        }
        return 0;
    }
    case kEngineClosed:
        if (engineIn) CloseHandle(engineIn);
        if (engineProcess) CloseHandle(engineProcess);
        engineIn = engineProcess = nullptr;
        running = searching = restart = false;
        CancelPendingAutoplay("Autoplay idle");
        InvalidateRect(toggleAnalysisBtn, nullptr, FALSE);
        ShowMoveStatus("Stockfish exited.");
        return 0;
    case WM_DESTROY:
        shuttingDown.store(true);
        ++autoplayGeneration;
        KillTimer(hwnd, kMarkerTimerId);
        KillTimer(hwnd, kAutoplayTimerId);
        KillTimer(hwnd, kStatusTimerId);
        if (guide) DestroyWindow(guide);
        UnregisterHotKey(hwnd, 1);
        UnregisterHotKey(hwnd, 2);
        UnregisterHotKey(hwnd, 3);
        for (auto marker : markers) {
            if (marker) DestroyWindow(marker);
        }
        if (engineIn) {
            WriteEngine("quit\n");
            CloseHandle(engineIn);
            engineIn = nullptr;
        }
        if (engineProcess) {
            CloseHandle(engineProcess);
            engineProcess = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

void PopulateCombo(HWND cb, const wchar_t* const* items, int count, int selected) {
    for (int i = 0; i < count; ++i) {
        SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
    }
    SendMessageW(cb, CB_SETCURSEL, selected, 0);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    using GetDpiForSystemFn = UINT(WINAPI*)();
    if (user32) {
        FARPROC proc = GetProcAddress(user32, "GetDpiForSystem");
        if (proc) {
            GetDpiForSystemFn getDpiSys = nullptr;
            std::memcpy(&getDpiSys, &proc, sizeof(getDpiSys));
            currentDpi = static_cast<int>(getDpiSys());
        }
    }

    CreateFonts();
    brushBg = CreateSolidBrush(kColBg);
    brushCard = CreateSolidBrush(kColCard);
    brushInput = CreateSolidBrush(kColInput);

    WNDCLASSW cls{};
    cls.lpfnWndProc = WindowProc;
    cls.hInstance = instance;
    cls.lpszClassName = L"ChessLearnDesktop";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = brushBg;
    if (!RegisterClassW(&cls)) return 1;

    mainWindow = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        cls.lpszClassName,
        L"Chesshelp Pro",
        WS_POPUP | WS_CLIPCHILDREN,
        120, 120, Scale(364), Scale(512),
        nullptr, nullptr, instance, nullptr);
    if (!mainWindow || !SetLayeredWindowAttributes(mainWindow, 0, 255, LWA_ALPHA)) return 1;

    // Disable DWM non-client shadow/transitions so capture exclusion leaves no black box or shadow
    const DWORD ncrpDisabled = 1; // DWMNCRP_DISABLED
    const BOOL forceDisableTransitions = TRUE;
    DwmSetWindowAttribute(mainWindow, 2, &ncrpDisabled, sizeof(ncrpDisabled));
    DwmSetWindowAttribute(mainWindow, 3, &forceDisableTransitions, sizeof(forceDisableTransitions));

    WNDCLASSW squareClass{};
    squareClass.lpfnWndProc = PaintMarker;
    squareClass.hInstance = instance;
    squareClass.lpszClassName = L"ChessLearnGlow";
    if (!RegisterClassW(&squareClass)) return 1;

    for (auto& marker : markers) {
        marker = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            squareClass.lpszClassName, L"", WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
        if (!marker || !SetLayeredWindowAttributes(marker, 0, 94, LWA_ALPHA) ||
            !SetWindowDisplayAffinity(marker, 0x11)) {
            MessageBoxW(mainWindow, L"Windows could not enable capture exclusion for the board highlights.",
                        L"Chesshelp Pro", MB_ICONERROR);
            return 1;
        }
    }

    if (!RegisterHotKey(mainWindow, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F8) ||
        !RegisterHotKey(mainWindow, 2, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F7) ||
        !RegisterHotKey(mainWindow, 3, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9)) {
        MessageBoxW(mainWindow, L"A Chesshelp shortcut (Ctrl+Alt+F7, F8 or F9) is already in use.",
                    L"Chesshelp Pro", MB_ICONERROR);
        return 1;
    }

    // Build Modern Controls
    minimizeBtn = MakeControl(mainWindow, L"BUTTON", L"-", BS_OWNERDRAW, 364 - 66, 9, 26, 26, kMinimizeBtn);
    closeBtn = MakeControl(mainWindow, L"BUTTON", L"X", BS_OWNERDRAW, 364 - 36, 9, 26, 26, kCloseBtn);

    toggleAnalysisBtn = MakeControl(mainWindow, L"BUTTON", L"Start Analysis",
        WS_TABSTOP | BS_OWNERDRAW, 14, 90, 162, 38, kToggleAnalysis);
    toggleAutoplayBtn = MakeControl(mainWindow, L"BUTTON", L"Autoplay: OFF",
        WS_TABSTOP | BS_OWNERDRAW, 188, 90, 162, 38, kToggleAutoplay);

    depthCombo = MakeDarkCombo(mainWindow, 198, 248, 140, 240, kDepthCombo);
    for (int i = 1; i <= 30; ++i) {
        const auto label = std::to_wstring(i);
        SendMessageW(depthCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(depthCombo, CB_SETCURSEL, depth - 1, 0);

    methodCombo = MakeDarkCombo(mainWindow, 164, 332, 174, 120, kMethodCombo);
    const wchar_t* methods[] = {L"Win32 Click (OS)", L"Win32 Drag (OS)"};
    PopulateCombo(methodCombo, methods, 2, kMethodOsClick);

    modeCombo = MakeDarkCombo(mainWindow, 164, 368, 174, 120, kModeCombo);
    const wchar_t* modes[] = {L"Delayed", L"Randomized"};
    PopulateCombo(modeCombo, modes, 2, kModeDelayed);

    presetCombo = MakeDarkCombo(mainWindow, 164, 404, 174, 150, kPresetCombo);
    const wchar_t* presets[] = {
        L"Natural (800 / 450-1600)",
        L"Fast (250 / 150-450)",
        L"Careful (1600 / 900-2800)",
        L"Custom"
    };
    PopulateCombo(presetCombo, presets, 4, kPresetNatural);

    delayEdit = MakeControl(mainWindow, L"EDIT", L"800",
        WS_TABSTOP | ES_NUMBER | ES_CENTER, 170, 444, 162, 18, kDelayEdit);
    minEdit = MakeControl(mainWindow, L"EDIT", L"450",
        WS_TABSTOP | ES_NUMBER | ES_CENTER, 102, 444, 74, 18, kMinEdit);
    maxEdit = MakeControl(mainWindow, L"EDIT", L"1600",
        WS_TABSTOP | ES_NUMBER | ES_CENTER, 252, 444, 80, 18, kMaxEdit);
    SyncTimingVisibility();

    ShowMoveStatus(waiting);

    guide = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        squareClass.lpszClassName, L"", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    DWORD affinity = 0;
    if (!guide || !SetLayeredWindowAttributes(guide, RGB(0, 0, 0), 73, LWA_COLORKEY | LWA_ALPHA) ||
        !SetWindowDisplayAffinity(guide, 0x11) || !SetWindowDisplayAffinity(mainWindow, 0x11) ||
        !GetWindowDisplayAffinity(mainWindow, &affinity) || affinity != 0x11) {
        MessageBoxW(nullptr, L"Windows could not confirm capture exclusion.", L"Chesshelp Pro", MB_ICONERROR);
        return 1;
    }

    SetTimer(mainWindow, kMarkerTimerId, 150, nullptr);
    SetTimer(mainWindow, kStatusTimerId, 750, nullptr);
    ShowWindow(mainWindow, SW_SHOWNOACTIVATE);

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
        MessageBoxW(mainWindow, L"Local port 43871 is already in use.", L"Chesshelp Pro", MB_ICONERROR);
        closesocket(listener);
        WSACleanup();
        return 1;
    }
    std::thread(ServeBoard, mainWindow, listener).detach();

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(mainWindow, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    closesocket(listener);
    WSACleanup();
    DeleteObject(brushBg);
    DeleteObject(brushCard);
    DeleteObject(brushInput);
    DeleteObject(fontUi);
    DeleteObject(fontUiBold);
    DeleteObject(fontSmall);
    DeleteObject(fontMove);
    return 0;
}
