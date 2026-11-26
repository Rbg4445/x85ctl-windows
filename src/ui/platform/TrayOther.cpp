#include "Tray.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <QEvent>
#include <QObject>
#include <QWindow>
#include <QCoreApplication>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace kcc {

namespace {

constexpr UINT WM_TRAYICON = WM_USER + 200;
constexpr UINT ID_TRAY_OPEN = 1001;
constexpr UINT ID_TRAY_QUIT = 1002;
constexpr UINT ID_TRAY_STATUS = 1003;
constexpr UINT ID_TRAY_PROFILE_BASE = 2000;

HWND g_trayHwnd = nullptr;
NOTIFYICONDATAW g_nid = {};
TrayActions g_actions;
QString g_title;
QString g_statusLine;
QStringList g_profileNames;
QString g_activeProfile;
std::function<void(const QString&)> g_onPickProfile;
QWindow* g_mainWindow = nullptr;

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_TRAYICON) {
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            if (g_actions.open) g_actions.open();
            return 0;
        } else if (lParam == WM_RBUTTONUP) {
            HMENU hMenu = CreatePopupMenu();
            if (!hMenu) return 0;

            // Status line (disabled)
            if (!g_statusLine.isEmpty()) {
                AppendMenuW(hMenu, MF_STRING | MF_DISABLED | MF_GRAYED, ID_TRAY_STATUS, (LPCWSTR)g_statusLine.utf16());
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            }

            // Profiles submenu
            if (!g_profileNames.isEmpty()) {
                HMENU hProfilesMenu = CreatePopupMenu();
                for (int i = 0; i < g_profileNames.size(); ++i) {
                    const QString& name = g_profileNames[i];
                    UINT flags = MF_STRING;
                    if (name == g_activeProfile) flags |= MF_CHECKED;
                    AppendMenuW(hProfilesMenu, flags, ID_TRAY_PROFILE_BASE + i, (LPCWSTR)name.utf16());
                }
                AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hProfilesMenu, L"Profiles");
                AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            }

            // Open item (Bold)
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_OPEN, L"Open ATTACK SHARK Control Center");
            SetMenuDefaultItem(hMenu, ID_TRAY_OPEN, FALSE);

            AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hMenu, MF_STRING, ID_TRAY_QUIT, L"Quit");

            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(hMenu);

            if (cmd == ID_TRAY_OPEN) {
                if (g_actions.open) g_actions.open();
            } else if (cmd == ID_TRAY_QUIT) {
                if (g_actions.quit) g_actions.quit();
            } else if (cmd >= ID_TRAY_PROFILE_BASE && cmd < ID_TRAY_PROFILE_BASE + g_profileNames.size()) {
                int idx = cmd - ID_TRAY_PROFILE_BASE;
                if (g_onPickProfile && idx < g_profileNames.size()) {
                    g_onPickProfile(g_profileNames[idx]);
                }
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CloseToHideFilter : public QObject {
    std::function<void()> m_hide;
    QWindow* m_window;
public:
    CloseToHideFilter(QWindow* win, std::function<void()> h) : QObject(win), m_hide(h), m_window(win) {}
protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::Close) {
            ev->ignore();
            if (m_hide) m_hide();
            else m_window->hide();
            return true;
        }
        return QObject::eventFilter(obj, ev);
    }
};

} // namespace

bool trayAvailable() {
    return true;
}

void installTray(const QByteArray& /*iconPng*/, const QString& title, TrayActions actions) {
    if (g_trayHwnd) return;
    g_actions = actions;
    g_title = title;

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = TrayWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"KCCTrayWindowClass";
    RegisterClassExW(&wc);

    g_trayHwnd = CreateWindowExW(0, L"KCCTrayWindowClass", L"KCCTrayWindow",
                                 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_trayHwnd) return;

    HICON hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                   IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    if (!hIcon) {
        hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }

    g_nid = { sizeof(g_nid) };
    g_nid.hWnd = g_trayHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = hIcon;
    wcsncpy_s(g_nid.szTip, (LPCWSTR)title.utf16(), _countof(g_nid.szTip) - 1);

    Shell_NotifyIconW(NIM_ADD, &g_nid);

    if (auto* app = QCoreApplication::instance()) {
        QObject::connect(app, &QCoreApplication::aboutToQuit, [] {
            if (g_trayHwnd) {
                Shell_NotifyIconW(NIM_DELETE, &g_nid);
                DestroyWindow(g_trayHwnd);
                g_trayHwnd = nullptr;
            }
        });
    }
}

void setTrayStatus(const QString& line) {
    g_statusLine = line;
    if (g_trayHwnd) {
        QString tip = g_title;
        if (!line.isEmpty()) tip += " - " + line;
        wcsncpy_s(g_nid.szTip, (LPCWSTR)tip.utf16(), _countof(g_nid.szTip) - 1);
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

void setTrayProfiles(const QStringList& names, const QString& active, std::function<void(const QString&)> onPick) {
    g_profileNames = names;
    g_activeProfile = active;
    g_onPickProfile = onPick;
}

void setDockIconVisible(bool /*visible*/) {
    // Windows automatically manages the taskbar button on QWindow::show() / QWindow::hide().
}

void bringAppToFront() {
    if (g_mainWindow) {
        HWND hwnd = (HWND)g_mainWindow->winId();
        if (hwnd) {
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
        }
    }
}

void hideApp() {
    // Windows hides the app from view when QWindow::hide() is called.
}

void installCloseToHide(QWindow* window, std::function<void()> hide) {
    g_mainWindow = window;
    window->installEventFilter(new CloseToHideFilter(window, hide));
}

} // namespace kcc

#else // !_WIN32

namespace kcc {
bool trayAvailable() { return false; }
void installTray(const QByteArray&, const QString&, TrayActions) {}
void setTrayStatus(const QString&) {}
void setTrayProfiles(const QStringList&, const QString&, std::function<void(const QString&)>) {}
void setDockIconVisible(bool) {}
void bringAppToFront() {}
void hideApp() {}
void installCloseToHide(QWindow*, std::function<void()>) {}
}

#endif // _WIN32
