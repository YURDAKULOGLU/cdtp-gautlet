#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <share.h>

#include <cstdio>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>

#include "serial_stream.h"

namespace {
using usb_sim::Direction;
using usb_sim::Status;
using usb_sim::TeachingStatus;

constexpr wchar_t kClass[] = L"CdtpUsbSimulator";
constexpr int kWidth = 800;
constexpr int kHeight = 530;
constexpr int kPort = 100;
constexpr int kRefresh = 101;
constexpr int kConnect = 102;
constexpr int kCalibrate = 103;
constexpr int kTeach = 104;
constexpr int kCancelTeaching = 105;
constexpr COLORREF kBackground = RGB(245, 247, 251);
constexpr COLORREF kBoard = RGB(21, 35, 56);
constexpr COLORREF kGrid = RGB(41, 59, 82);
constexpr COLORREF kInk = RGB(23, 37, 60);
constexpr COLORREF kMuted = RGB(82, 100, 126);
constexpr COLORREF kCyan = RGB(93, 227, 209);

const wchar_t* command(Direction direction);

struct Robot {
    double x = 272;
    double y = 330;
    double heading = 0;

    // speed and turn are -100..100. Both at once drive an arc.
    void advance(int speed, int turn, double dt) {
        heading += 2.0 * (turn / 100.0) * dt;
        move(115 * (speed / 100.0) * dt);
        heading = std::remainder(heading, 6.283185307179586);
    }

    POINT point(double right, double front) const {
        return {std::lround(x + right * std::cos(heading) + front * std::sin(heading)),
                std::lround(y + right * std::sin(heading) - front * std::cos(heading))};
    }

private:
    void move(double distance) {
        x = std::clamp(x + distance * std::sin(heading), 67.0, 477.0);
        y = std::clamp(y - distance * std::cos(heading), 192.0, 466.0);
    }
};

struct App {
    HWND port{};
    HWND connectButton{};
    HWND calibrateButton{};
    HWND teachButton{};
    HWND cancelTeachingButton{};
    HANDLE serial = INVALID_HANDLE_VALUE;
    usb_sim::Stream stream;
    Robot robot;
    uint64_t lastTick = 0;
    const wchar_t* notice = nullptr;
    // Session log: every serial line and button press, with PC milliseconds.
    FILE* log = nullptr;
    std::string logLine;
    std::wstring logPath;

    bool connected() const { return serial != INVALID_HANDLE_VALUE; }

    void openLog(const wchar_t* portName) {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring folder(exe);
        folder = folder.substr(0, folder.find_last_of(L"\\/") + 1) + L"logs";
        CreateDirectoryW(folder.c_str(), nullptr);
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t name[64]{};
        swprintf_s(name, L"\\cdtp-%04u%02u%02u-%02u%02u%02u.csv", t.wYear, t.wMonth, t.wDay,
                   t.wHour, t.wMinute, t.wSecond);
        logPath = folder + name;
        // Shared, so the log can be read while the panel is running.
        log = _wfsopen(logPath.c_str(), L"wb", _SH_DENYNO);
        if (!log) return;
        fprintf(log, "pc_ms,line\n");
        fprintf(log, "%llu,# connect %ls\n", GetTickCount64(), portName);
    }

    void logEvent(const char* text) {
        if (log) fprintf(log, "%llu,# %s\n", GetTickCount64(), text);
    }

    void logBytes(std::string_view bytes, uint64_t now) {
        if (!log) return;
        for (const char byte : bytes) {
            if (byte == '\n') {
                if (!logLine.empty() && logLine.back() == '\r') logLine.pop_back();
                fprintf(log, "%llu,%s\n", now, logLine.c_str());
                logLine.clear();
            } else if (logLine.size() < 200) {
                logLine.push_back(byte);
            }
        }
    }

    void disconnect(const wchar_t* reason = nullptr) {
        if (connected()) {
            CloseHandle(serial);
            serial = INVALID_HANDLE_VALUE;
        }
        if (log) {
            logEvent("disconnect");
            fclose(log);
            log = nullptr;
            logLine.clear();
        }
        stream.disconnect();
        notice = reason;
        SetWindowTextW(connectButton, L"Ba\u011Flan");
        EnableWindow(calibrateButton, FALSE);
        teachingControls();
        EnableWindow(port, TRUE);
    }

    void ports() {
        if (connected()) {
            return;
        }
        wchar_t previous[32]{};
        GetWindowTextW(port, previous, 32);
        SendMessageW(port, CB_RESETCONTENT, 0, 0);
        std::vector<wchar_t> names(65536);
        if (!QueryDosDeviceW(nullptr, names.data(), static_cast<DWORD>(names.size()))) {
            notice = L"COM listesi okunamad\u0131";
            return;
        }
        for (const wchar_t* name = names.data(); *name; name += std::wcslen(name) + 1) {
            if (wcsncmp(name, L"COM", 3) == 0 && name[3] && name[3 + wcsspn(name + 3, L"0123456789")] == 0) {
                SendMessageW(port, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
            }
        }
        const LRESULT selected = SendMessageW(port, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                              reinterpret_cast<LPARAM>(previous));
        SendMessageW(port, CB_SETCURSEL, selected == CB_ERR ? 0 : static_cast<WPARAM>(selected), 0);
        notice = SendMessageW(port, CB_GETCOUNT, 0, 0) == 0 ? L"COM portu bulunamad\u0131" : nullptr;
    }

    void connect() {
        if (connected()) {
            disconnect();
            return;
        }
        wchar_t name[32]{};
        if (!GetWindowTextW(port, name, 32)) {
            notice = L"Bir COM portu se\u00E7in";
            return;
        }
        const std::wstring path = std::wstring(L"\\\\.\\") + name;
        serial = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                             nullptr, OPEN_EXISTING, 0, nullptr);
        DCB settings{};
        settings.DCBlength = sizeof(settings);
        COMMTIMEOUTS timeouts{};
        timeouts.ReadIntervalTimeout = MAXDWORD;
        timeouts.WriteTotalTimeoutConstant = 100;
        if (!connected() || !GetCommState(serial, &settings)) {
            disconnect(L"Port a\u00E7\u0131lamad\u0131");
            return;
        }
        settings.BaudRate = CBR_115200;
        settings.ByteSize = 8;
        settings.Parity = NOPARITY;
        settings.StopBits = ONESTOPBIT;
        settings.fBinary = TRUE;
        settings.fParity = FALSE;
        settings.fOutxCtsFlow = FALSE;
        settings.fOutxDsrFlow = FALSE;
        settings.fDtrControl = DTR_CONTROL_DISABLE;
        settings.fDsrSensitivity = FALSE;
        settings.fOutX = FALSE;
        settings.fInX = FALSE;
        settings.fNull = FALSE;
        settings.fRtsControl = RTS_CONTROL_DISABLE;
        settings.fAbortOnError = FALSE;
        if (!SetCommState(serial, &settings) || !SetCommTimeouts(serial, &timeouts)
            || !PurgeComm(serial, PURGE_RXCLEAR)) {
            disconnect(L"115200 baud ayarlanamad\u0131");
            return;
        }
        stream.connect(GetTickCount64());
        openLog(name);
        notice = nullptr;
        SetWindowTextW(connectButton, L"Ba\u011Flant\u0131y\u0131 kes");
        EnableWindow(calibrateButton, TRUE);
        teachingControls();
        EnableWindow(port, FALSE);
    }

    bool send(char commandByte) {
        if (!connected()) return false;
        const char event[] = {'s', 'e', 'n', 'd', ' ', commandByte, 0};
        logEvent(event);
        DWORD written = 0;
        if (!WriteFile(serial, &commandByte, 1, &written, nullptr) || written != 1) {
            disconnect(L"Komut g\u00F6nderilemedi");
            return false;
        }
        return true;
    }

    void calibrate() {
        if (send('c')) {
            PurgeComm(serial, PURGE_RXCLEAR);
            stream.connect(GetTickCount64());
            teachingControls();
        }
    }

    void poll(uint64_t now) {
        if (!connected()) {
            return;
        }
        std::array<char, 4096> data{};
        DWORD read = 0;
        if (!ReadFile(serial, data.data(), static_cast<DWORD>(data.size()), &read, nullptr)) {
            disconnect(L"COM ba\u011Flant\u0131s\u0131 kesildi");
            return;
        }
        const bool supported = stream.teachingAvailable;
        const auto status = stream.teachingStatus;
        const auto step = stream.teachingStep;
        logBytes(std::string_view(data.data(), read), now);
        if (log) fflush(log);
        stream.feed(std::string_view(data.data(), read), now);
        if (supported != stream.teachingAvailable || status != stream.teachingStatus || step != stream.teachingStep) {
            teachingControls();
        }
    }

    void teachingControls() {
        std::wstring buttonTitle = L"Y\u00F6nleri \u00F6\u011Fret";
        if (stream.teaching()) {
            buttonTitle = command(cdtp::kTeachingOrder[stream.teachingStep]);
            buttonTitle += L" kaydet";
        }
        SetWindowTextW(teachButton, buttonTitle.c_str());
        EnableWindow(teachButton, connected() && stream.teachingAvailable && stream.teachingStatus != TeachingStatus::Capturing);
        EnableWindow(cancelTeachingButton, connected() && stream.teaching());
        EnableWindow(calibrateButton, connected() && !stream.teaching());
    }
};

const wchar_t* command(Direction direction) {
    switch (direction) {
        case Direction::Forward: return L"\u0130LER\u0130";
        case Direction::Backward: return L"GER\u0130";
        case Direction::Left: return L"SOL";
        case Direction::Right: return L"SA\u011E";
        case Direction::Stop: return L"DUR";
    }
    return L"DUR";
}

// "İLERİ · SAĞ" for a diagonal, a single word otherwise.
std::wstring driveLabel(int speed, int turn) {
    if (speed == 0 && turn == 0) return L"DUR";
    std::wstring text;
    if (speed != 0) text = command(speed > 0 ? Direction::Forward : Direction::Backward);
    if (turn != 0) {
        if (!text.empty()) text += L" \u00B7 ";
        text += command(turn > 0 ? Direction::Right : Direction::Left);
    }
    return text;
}

const wchar_t* connectionStatus(const App& app) {
    if (app.notice) {
        return app.notice;
    }
    switch (app.stream.status) {
        case Status::Disconnected: return L"Ba\u011Flant\u0131 yok";
        case Status::Waiting: return L"Seri veri bekleniyor";
        case Status::Invalid: return L"Ge\u00E7ersiz veri veya \u00F6l\u00E7\u00FCm";
        case Status::Uncalibrated: return L"N\u00F6tr kalibrasyon gerekli";
        case Status::Ready: return L"USB ba\u011Fl\u0131 \u00B7 Canl\u0131 veri";
        case Status::Stale: return L"Veri ak\u0131\u015F\u0131 kesildi";
    }
    return L"Ba\u011Flant\u0131 yok";
}

void fill(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void label(HDC dc, RECT rect, const wchar_t* value, int size, COLORREF color,
           int weight = FW_NORMAL) {
    HFONT font = CreateFontW(-size, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, value, -1, &rect, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, previous);
    DeleteObject(font);
}

void polygon(HDC dc, const POINT* points, int count, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    Polygon(dc, points, count);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void drawRobot(HDC dc, const Robot& robot) {
    const POINT left[] = {robot.point(-35, -21), robot.point(-25, -21),
                          robot.point(-25, 21), robot.point(-35, 21)};
    const POINT right[] = {robot.point(25, -21), robot.point(35, -21),
                           robot.point(35, 21), robot.point(25, 21)};
    const POINT body[] = {robot.point(-27, -29), robot.point(27, -29), robot.point(27, 19),
                          robot.point(16, 29), robot.point(-16, 29), robot.point(-27, 19)};
    const POINT front[] = {robot.point(-11, 8), robot.point(11, 8), robot.point(0, 24)};
    const POINT cargo[] = {robot.point(-15, -23), robot.point(15, -23),
                           robot.point(15, 0), robot.point(-15, 0)};
    polygon(dc, left, 4, RGB(96, 120, 150));
    polygon(dc, right, 4, RGB(96, 120, 150));
    polygon(dc, body, 6, RGB(223, 235, 245));
    polygon(dc, front, 3, RGB(15, 139, 121));
    polygon(dc, cargo, 4, RGB(160, 183, 208));
}

void draw(HDC dc, const App& app) {
    fill(dc, {0, 0, kWidth, kHeight}, kBackground);
    label(dc, {28, 18, 768, 61}, L"\u00C7DTP Robot Sim\u00FClasyonu", 31, kInk, FW_SEMIBOLD);
    std::wstring guide = L"USB seri ba\u011Flant\u0131 \u00B7 Tek ESP32";
    const auto& stream = app.stream;
    if (stream.teaching()) {
        guide = std::to_wstring(stream.teachingStep + 1) + L"/" + std::to_wstring(cdtp::kTeachingSteps) + L"  "
            + command(cdtp::kTeachingOrder[stream.teachingStep]) + L"  \u00B7  ";
        switch (stream.teachingStatus) {
            case TeachingStatus::Waiting:
                guide += stream.teachingStep == 0 ? L"N\u00F6tr duru\u015Fta sabit tut, sonra kaydet."
                    : L"N\u00F6trden bu y\u00F6ne rahat\u00E7a e\u011Fil, sabit tut ve kaydet.";
                break;
            case TeachingStatus::Capturing: guide += L"\u00D6l\u00E7\u00FCm al\u0131n\u0131yor. Elini sabit tut."; break;
            case TeachingStatus::RetryPose: guide += L"E\u011Fim 12\u00B0'den az veya \u0130LER\u0130'ye \u00E7ok yak\u0131n. Tekrar dene."; break;
            case TeachingStatus::RetryStill: guide += L"Sabit duru\u015F bulunamad\u0131. Elini sabit tutup tekrar kaydet."; break;
            case TeachingStatus::RetryImu: guide += L"Sens\u00F6r yan\u0131t vermedi. Ba\u011Flant\u0131y\u0131 kontrol edip tekrar kaydet."; break;
            case TeachingStatus::RetrySave: guide += L"Kart kaydedemedi. Son hareketi tekrar kaydet."; break;
            default: break;
        }
    } else if (stream.teachingStatus == TeachingStatus::Done) {
        guide = L"Y\u00F6nler karta kaydedildi. N\u00F6tre d\u00F6n, sonra hareketleri dene.";
    } else if (!app.logPath.empty() && app.connected()) {
        guide = L"Log: " + app.logPath;
    }
    label(dc, {29, 63, 768, 88}, guide.c_str(), 17, kMuted);
    fill(dc, {28, 151, 515, 500}, kBoard);
    for (int x = 49; x < 510; x += 24) {
        fill(dc, {x, 167, x + 1, 484}, kGrid);
    }
    for (int y = 174; y < 490; y += 24) {
        fill(dc, {44, y, 499, y + 1}, kGrid);
    }
    drawRobot(dc, app.robot);
    label(dc, {46, 157, 360, 181}, L"\u00DCstten g\u00F6r\u00FCn\u00FCm", 14, kCyan);

    fill(dc, {532, 151, 772, 500}, RGB(255, 255, 255));
    label(dc, {551, 169, 760, 197}, L"Eldiven komutu", 16, kMuted);
    const std::wstring drive = driveLabel(app.stream.speed, app.stream.turn);
    label(dc, {549, 200, 755, 254}, drive.c_str(), drive.size() > 6 ? 27 : 43, kInk, FW_BOLD);
    fill(dc, {550, 264, 753, 265}, RGB(218, 227, 237));
    label(dc, {551, 279, 752, 301}, L"Pitch \u00B7 \u00D6n / arka", 15, kMuted);
    label(dc, {551, 357, 752, 379}, L"Roll \u00B7 Yan", 15, kMuted);

    wchar_t pitch[32] = L"\u2014";
    wchar_t roll[32] = L"\u2014";
    if (app.stream.status == Status::Ready || app.stream.status == Status::Uncalibrated) {
        swprintf_s(pitch, L"%+.2f\u00B0", static_cast<double>(app.stream.pitch));
        swprintf_s(roll, L"%+.2f\u00B0", static_cast<double>(app.stream.roll));
    }
    label(dc, {550, 306, 754, 342}, pitch, 28, kInk, FW_SEMIBOLD);
    label(dc, {550, 384, 754, 420}, roll, 28, kInk, FW_SEMIBOLD);
    wchar_t amounts[64]{};
    swprintf_s(amounts, L"H\u0131z %+d%%  \u00B7  D\u00F6n\u00FC\u015F %+d%%", app.stream.speed, app.stream.turn);
    label(dc, {551, 424, 762, 448}, amounts, 15, kInk, FW_SEMIBOLD);
    label(dc, {551, 454, 762, 482}, connectionStatus(app), 15,
          app.stream.status == Status::Ready ? RGB(9, 116, 99) : kMuted, FW_SEMIBOLD);
}

HWND control(HWND window, const wchar_t* type, const wchar_t* title,
             int id, int x, int width, int height, DWORD style) {
    HWND item = CreateWindowW(type, title, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                              x, 103, width, height, window,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    return item;
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!app) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
    switch (message) {
        case WM_CREATE:
            app->port = control(window, L"COMBOBOX", L"", kPort, 28, 140, 160, CBS_DROPDOWNLIST | CBS_SORT);
            control(window, L"BUTTON", L"Yenile", kRefresh, 179, 73, 30, BS_PUSHBUTTON);
            app->connectButton = control(window, L"BUTTON", L"Ba\u011Flan", kConnect, 263, 117, 30, BS_PUSHBUTTON);
            app->calibrateButton = control(window, L"BUTTON", L"N\u00F6tr\u00FC kalibre et", kCalibrate, 391, 132, 30, BS_PUSHBUTTON);
            app->teachButton = control(window, L"BUTTON", L"Y\u00F6nleri \u00F6\u011Fret", kTeach, 532, 148, 30, BS_PUSHBUTTON);
            app->cancelTeachingButton = control(window, L"BUTTON", L"\u0130ptal", kCancelTeaching, 689, 83, 30, BS_PUSHBUTTON);
            app->teachingControls();
            app->ports();
            app->lastTick = GetTickCount64();
            SetTimer(window, 1, 25, nullptr);
            return 0;
        case WM_COMMAND:
            if (HIWORD(wparam) == BN_CLICKED) {
                switch (LOWORD(wparam)) {
                    case kRefresh: app->ports(); return 0;
                    case kConnect: app->connect(); return 0;
                    case kCalibrate: app->calibrate(); return 0;
                    case kTeach: app->send(app->stream.teaching() ? 'n' : 't'); return 0;
                    case kCancelTeaching: app->send('x'); return 0;
                    default: break;
                }
            }
            break;
        case WM_TIMER: {
            const auto now = GetTickCount64();
            app->poll(now);
            const double dt = static_cast<double>(std::min<uint64_t>(now - app->lastTick, 50)) / 1000.0;
            app->robot.advance(app->stream.speed, app->stream.turn, dt);
            app->lastTick = now;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, kWidth, kHeight);
            if (memory && bitmap) {
                HGDIOBJ old = SelectObject(memory, bitmap);
                draw(memory, *app);
                BitBlt(dc, 0, 0, kWidth, kHeight, memory, 0, 0, SRCCOPY);
                SelectObject(memory, old);
            } else {
                draw(dc, *app);
            }
            DeleteObject(bitmap);
            DeleteDC(memory);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(window, 1);
            app->disconnect();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int selfTest() {
    usb_sim::Stream stream;
    Robot robot;
    stream.connect(0);
    stream.feed("CDTP2,1,1,3.50,-8.75,0,0,0\r", 10);
    if (stream.status != Status::Waiting) return 10;
    stream.feed("\n", 11);
    if (stream.status != Status::Uncalibrated || stream.direction != Direction::Stop
        || stream.pitch != 3.5f || stream.roll != -8.75f) return 11;
    stream.feed("CDTPCAL,0,1\nCDTPCAL,1,", 11);
    if (!stream.teachingAvailable || !stream.teaching() || stream.teachingStep != 0) return 12;
    stream.feed("2\n", 11);
    if (stream.teachingStatus != TeachingStatus::Capturing || stream.teachingStep != 1) return 13;
    stream.feed("CDTPCAL,3,2\n", 11);
    if (stream.teachingStep != 1 || stream.status != Status::Uncalibrated) return 14;
    stream.feed("CDTPCAL,3,7\n", 11);
    if (stream.teaching() || stream.teachingStatus != TeachingStatus::Done) return 15;

    // speed, turn and the dominant command they imply.
    struct Case { int speed; int turn; Direction direction; };
    const Case cases[] = {{0, 0, Direction::Stop}, {60, 0, Direction::Forward},
                          {-60, 0, Direction::Backward}, {0, -50, Direction::Left},
                          {0, 50, Direction::Right}, {60, 40, Direction::Forward}};
    uint32_t sequence = 2;
    for (int i = 0; i < 6; ++i) {
        const Case& c = cases[i];
        const std::string frame = "CDTP2," + std::to_string(sequence++) + ",2,25.00,-1.00,"
            + std::to_string(static_cast<int>(c.direction)) + "," + std::to_string(c.speed) + ","
            + std::to_string(c.turn) + "\r\n";
        stream.feed(frame, 12 + i);
        if (stream.status != Status::Ready || stream.direction != c.direction
            || stream.speed != c.speed || stream.turn != c.turn) return 20 + i;
        const Robot before = robot;
        robot.advance(stream.speed, stream.turn, 0.1);
        const bool moved = robot.x != before.x || robot.y != before.y;
        if (i == 0 && (moved || robot.heading != before.heading)) return 26;
        if (i == 1 && !(robot.y < before.y && robot.heading == before.heading)) return 27;
        if (i == 2 && !(robot.y > before.y && robot.heading == before.heading)) return 28;
        if (i == 3 && !(robot.heading < before.heading && !moved)) return 29;
        if (i == 4 && !(robot.heading > before.heading && !moved)) return 30;
        if (i == 5 && !(moved && robot.heading > before.heading)) return 31;
    }
    if (driveLabel(60, 40) != L"\u0130LER\u0130 \u00B7 SA\u011E") return 32;
    if (driveLabel(0, 0) != L"DUR") return 33;
    if (driveLabel(-30, -20) != L"GER\u0130 \u00B7 SOL") return 34;

    stream.feed("CDTP2,20,2,2,3,4,0,0\n", 19);  // Command 4 with no drive.
    if (stream.status != Status::Invalid || stream.direction != Direction::Stop) return 40;
    stream.feed("CDTP2,21,2,2,3,1,-50,0\n", 19);  // Forward command, backward speed.
    if (stream.status != Status::Invalid || stream.speed != 0) return 41;
    stream.feed("CDTP2,22,2,2,3,1,101,0\n", 19);  // Out of range.
    if (stream.status != Status::Invalid || stream.speed != 0) return 42;
    stream.feed("CDTP2,23,2,nan,0,1,50,0\n", 20);
    if (stream.status != Status::Invalid || stream.direction != Direction::Stop) return 43;
    stream.feed(std::string(110, 'x') + "\n", 21);
    if (stream.status != Status::Invalid || stream.direction != Direction::Stop) return 44;
    stream.feed("CDTP2,24,0,0,0,0,0,0\n", 22);
    if (stream.status != Status::Invalid || stream.direction != Direction::Stop) return 45;
    stream.feed("CDTP2,25,3,20.00,0.00,1,50,0\n", 22);  // Held drive keeps moving.
    if (stream.status != Status::Ready || stream.speed != 50) return 47;
    stream.feed("CDTP2,25,3,0.00,0.00,0,0,0\n", 22);  // Nothing to hold: invalid.
    if (stream.status != Status::Invalid || stream.speed != 0) return 48;
    stream.feed("CDTP1,25,2,20,0,1\n", 22);  // Version 1 lines are no longer accepted.
    if (stream.status != Status::Invalid) return 46;
    stream.feed("CDTP2,26,2,20,0,1,50,0\n", 23);
    stream.feed("", 23 + usb_sim::Stream::kTimeoutMs);
    if (stream.status != Status::Stale || stream.speed != 0 || stream.direction != Direction::Stop) return 50;
    stream.feed("CDTP2,0,2,20,0,1,50,0\n", 400);
    if (stream.direction != Direction::Forward || stream.speed != 50) return 51;
    stream.disconnect();
    if (stream.status != Status::Disconnected || stream.speed != 0) return 52;
    stream.feed("CDTP2,0,2,20,0,1,50,0\n", 401);
    if (stream.speed != 0) return 53;
    stream.connect(405);
    stream.feed("CDTP2,0,2,20,0,1,50,0\n", 406);
    return stream.speed == 50 ? 0 : 54;
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int show) {
    if (wcscmp(args, L"--self-test") == 0) {
        return selfTest();
    }
    WNDCLASSW type{};
    type.lpfnWndProc = windowProc;
    type.hInstance = instance;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.lpszClassName = kClass;
    if (!RegisterClassW(&type)) {
        return 1;
    }
    constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT size{0, 0, kWidth, kHeight};
    AdjustWindowRect(&size, style, FALSE);
    App app;
    HWND window = CreateWindowExW(0, kClass, L"\u00C7DTP Robot Sim\u00FClasyonu", style,
                                  CW_USEDEFAULT, CW_USEDEFAULT, size.right - size.left,
                                  size.bottom - size.top, nullptr, nullptr, instance, &app);
    if (!window) {
        return 2;
    }
    ShowWindow(window, show);
    // "--port COM7" connects at start and calibrates neutral, so a bench session
    // needs no clicks. Hold the glove neutral while the window opens.
    constexpr wchar_t kPortArgument[] = L"--port ";
    if (wcsncmp(args, kPortArgument, wcslen(kPortArgument)) == 0) {
        const wchar_t* name = args + wcslen(kPortArgument);
        const LRESULT index = SendMessageW(app.port, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                           reinterpret_cast<LPARAM>(name));
        if (index != CB_ERR) {
            SendMessageW(app.port, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
            app.connect();
            app.calibrate();
        } else {
            app.notice = L"Komut sat\u0131r\u0131ndaki port bulunamad\u0131";
        }
    }
    MSG message{};
    BOOL pending;
    while ((pending = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    return pending == 0 ? static_cast<int>(message.wParam) : 3;
}
