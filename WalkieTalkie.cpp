#define INITGUID
#include <cmath>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <windows.h>
using namespace std;
using S = wstring;
HWND win;
IMMDeviceEnumerator *devices;
IAudioEndpointVolume *audio;
vector<S> ids, names;
int selected = -1, key = 'V', level;
bool live, bindingKey, blocked = true, armed = true, fault, dragging;
bool bindClick;
ULONGLONG deadline;
S ini;
const auto mint = RGB(174, 151, 255), gray = RGB(165, 176, 194),
           white = RGB(244, 247, 252), dark = RGB(19, 18, 26),
           panel = RGB(40, 38, 53);

constexpr UINT trayEvent = WM_APP + 10, restoreEvent = WM_APP + 11;
UINT explorerReady;
NOTIFYICONDATA tray{};
HICON icons[3];
int lastState = -1;
bool inTray, startup;
S linkPath, exe;
S stateText() {
  return fault    ? L"Проверьте вход"
         : !armed ? L"Свободный режим"
         : live   ? L"В эфире"
                  : L"Тишина";
}
HICON badge(DWORD color) {
  DWORD pixels[32 * 32] = {};
  BYTE mask[128] = {};
  int heights[] = {4, 8, 12, 7, 4};
  for (int y = 0; y < 32; y++)
    for (int x = 0; x < 32; x++) {
      int dx = max(0, abs(2 * x - 31) - 15), dy = max(0, abs(2 * y - 31) - 15);
      if (dx * dx + dy * dy > 256) {
        mask[y * 4 + x / 8] |= 128 >> (x % 8);
        continue;
      }
      bool bar = x >= 4 && x < 29 && (x - 4) % 5 < 3 &&
                 abs(2 * y - 31) < 2 * heights[(x - 4) / 5];
      pixels[y * 32 + x] = bar ? 0xffffffff : color;
    }
  return CreateIcon(GetModuleHandle(nullptr), 32, 32, 1, 32, mask,
                    (BYTE *)pixels);
}
void syncIcon() {
  if (!tray.hWnd)
    return;
  int mode = fault ? 2 : (live || !armed ? 1 : 0);
  int state = mode * 2 + armed;
  if (inTray && state == lastState)
    return;
  tray.hIcon = icons[mode];
  S tip = L"Walkie-Talkie · " + stateText();
  lstrcpyn(tray.szTip, tip.c_str(), 128);
  if (inTray && !Shell_NotifyIcon(NIM_MODIFY, &tray))
    inTray = false;
  if (!inTray)
    inTray = Shell_NotifyIcon(NIM_ADD, &tray);
  lastState = state;
}
void refresh() {
  syncIcon();
  InvalidateRect(win, nullptr, FALSE);
}
void restore() {
  ShowWindow(win, SW_RESTORE);
  SetForegroundWindow(win);
}
void hideWindow() {
  bindingKey = false;
  blocked = true;
  syncIcon();
  if (inTray)
    ShowWindow(win, SW_HIDE);
  else
    ShowWindow(win, SW_MINIMIZE);
}
bool setStartup(bool on) {
  if (linkPath.empty())
    return false;
  if (!on)
    return DeleteFile(linkPath.c_str()) ||
           GetLastError() == ERROR_FILE_NOT_FOUND;
  IShellLinkW *link = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link));
  if (FAILED(hr))
    return false;
  hr = link->SetPath(exe.c_str());
  if (SUCCEEDED(hr))
    hr = link->SetArguments(L"--tray");
  IPersistFile *file = nullptr;
  if (SUCCEEDED(hr))
    hr = link->QueryInterface(IID_PPV_ARGS(&file));
  if (SUCCEEDED(hr)) {
    hr = file->Save(linkPath.c_str(), TRUE);
    file->Release();
  }
  link->Release();
  return SUCCEEDED(hr);
}
void toggleStartup() {
  if (setStartup(!startup))
    startup = !startup;
  else
    MessageBox(win, L"Не удалось изменить ярлык в папке автозагрузки.",
               L"Walkie-Talkie", MB_ICONWARNING);
  refresh();
}
void menuTray() {
  HMENU menu = CreatePopupMenu();
  AppendMenu(menu, MF_STRING, 1, L"Открыть Walkie-Talkie");
  AppendMenu(menu, MF_STRING | (startup ? MF_CHECKED : 0), 2, L"Автозапуск");
  AppendMenu(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenu(menu, MF_STRING, 3, L"Выйти");
  POINT p;
  GetCursorPos(&p);
  SetForegroundWindow(win);
  int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0,
                          win, nullptr);
  DestroyMenu(menu);
  PostMessage(win, WM_NULL, 0, 0);
  if (id == 1)
    restore();
  if (id == 2)
    toggleStartup();
  if (id == 3)
    DestroyWindow(win);
}
void save(const wchar_t *name, S value) {
  WritePrivateProfileString(L"Walkie-Talkie", name, value.c_str(), ini.c_str());
}
void releaseMic() {
  if (audio) {
    if (armed)
      audio->SetMute(TRUE, nullptr);
    audio->Release();
    audio = nullptr;
  }
  live = false;
  blocked = true;
}
void selectMic(int i) {
  releaseMic();
  selected = i;
  fault = true;
  armed = true;
  IMMDevice *d = nullptr;
  if (i >= 0 && SUCCEEDED(devices->GetDevice(ids[i].c_str(), &d))) {
    d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                (void **)&audio);
    d->Release();
    if (audio) {
      float v = 0;
      fault = FAILED(audio->SetMute(TRUE, nullptr));
      audio->GetMasterVolumeLevelScalar(&v);
      level = lround(v * 100);
      save(L"input", ids[i]);
    }
  }
  refresh();
}
void scan() {
  wchar_t saved[1024] = {};
  GetPrivateProfileString(L"Walkie-Talkie", L"input", L"", saved, 1024,
                          ini.c_str());
  ids.clear();
  names.clear();
  int found = -1;
  IMMDeviceCollection *list = nullptr;
  if (SUCCEEDED(
          devices->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &list))) {
    UINT n = 0;
    list->GetCount(&n);
    for (UINT i = 0; i < n; i++) {
      IMMDevice *d = nullptr;
      if (FAILED(list->Item(i, &d)))
        continue;
      LPWSTR id = nullptr;
      IPropertyStore *props = nullptr;
      if (SUCCEEDED(d->GetId(&id))) {
        S name = L"Микрофон " + to_wstring(i + 1);
        if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &props))) {
          PROPVARIANT value = {};
          if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) &&
              value.vt == VT_LPWSTR)
            name = value.pwszVal;
          PropVariantClear(&value);
          props->Release();
        }
        if (S(saved) == id)
          found = ids.size();
        ids.emplace_back(id);
        names.push_back(name);
        CoTaskMemFree(id);
      }
      d->Release();
    }
    list->Release();
  }
  if (!saved[0] && !ids.empty()) {
    IMMDevice *d = nullptr;
    if (SUCCEEDED(devices->GetDefaultAudioEndpoint(eCapture, eConsole, &d))) {
      LPWSTR id = nullptr;
      if (SUCCEEDED(d->GetId(&id))) {
        for (int i = 0; i < (int)ids.size(); i++)
          if (ids[i] == id)
            found = i;
        CoTaskMemFree(id);
      }
      d->Release();
    }
  }
  selectMic(found);
}
S keyName() {
  if (key <= 6)
    return S(L"Мышь  ") + to_wstring(key > 3 ? key - 1 : key);
  wchar_t buf[80] = {};
  UINT sc = MapVirtualKey(key, MAPVK_VK_TO_VSC_EX);
  return GetKeyNameText(((sc & 255) << 16) | ((sc & 0xff00) ? 1 << 24 : 0), buf,
                        80)
             ? S(buf)
             : L"VK " + to_wstring(key);
}
bool down(int k) { return GetAsyncKeyState(k) & 0x8000; }
void tick() {
  if (bindingKey) {
    if (GetTickCount64() > deadline) {
      bindingKey = false;
      refresh();
    } else
      for (int i = 1; i < 255; i++) {
        if (i == 16 || i == 17 || i == 18 || i == 3)
          continue;
        if (down(i)) {
          key = i;
          save(L"key", to_wstring(key));
          bindingKey = false;
          blocked = true;
          refresh();
          break;
        }
      }
  }
  if (!audio || !armed)
    return;
  bool pressed = down(key);
  if (!pressed)
    blocked = false;
  bool talk = pressed && !blocked && !bindingKey;
  BOOL mute = TRUE;
  bool error = FAILED(audio->GetMute(&mute));
  if (error || bool(mute) == talk) {
    error = FAILED(audio->SetMute(error ? TRUE : !talk, nullptr)) ||
            FAILED(audio->GetMute(&mute)) || bool(mute) == talk;
  }
  if (error)
    audio->SetMute(TRUE, nullptr);
  if (error != fault || live != (!error && talk)) {
    fault = error;
    live = !error && talk;
    refresh();
  }
}
void paint() {
  PAINTSTRUCT ps;
  auto dc = BeginPaint(win, &ps);
  auto g = CreateCompatibleDC(dc);
  auto bmp = CreateCompatibleBitmap(dc, 380, 392);
  auto old = SelectObject(g, bmp);
  SelectObject(g, GetStockObject(NULL_PEN));
  SetBkMode(g, TRANSPARENT);
  auto box = [&](int x, int y, int w, int h, COLORREF c, int r = 16) {
    auto b = CreateSolidBrush(c);
    auto o = SelectObject(g, b);
    RoundRect(g, x, y, x + w + 1, y + h + 1, r, r);
    SelectObject(g, o);
    DeleteObject(b);
  };
  auto label = [&](S s, int x, int y, int size, COLORREF c, int width = 390,
                   int weight = 500) {
    auto f = CreateFont(-size, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                        CLEARTYPE_QUALITY, 0, L"Segoe UI");
    auto o = SelectObject(g, f);
    SetTextColor(g, c);
    RECT r{x, y, x + width, y + size + 10};
    DrawText(g, s.c_str(), -1, &r,
             DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(g, o);
    DeleteObject(f);
  };

  box(0, 0, 380, 392, dark, 0);
  auto accent = fault ? RGB(255, 151, 131) : live ? RGB(106, 234, 184) : mint;
  box(22, 31, 11, 11, accent, 11);
  label(stateText(), 44, 17, 25, white, 300, 650);
  label(L"Микрофон", 22, 73, 14, gray);
  box(20, 97, 340, 40, panel, 18);
  label(selected < 0 ? L"Выбрать устройство" : names[selected], 33, 106, 16,
        white, 286);
  label(L"⌄", 330, 100, 20, mint);
  label(L"Кнопка передачи", 22, 158, 16, white);
  box(182, 150, 178, 38, panel, 16);
  label(bindingKey ? L"Нажмите кнопку…" : keyName(), 197, 158, 16, mint, 154,
        600);
  label(L"Усиление", 22, 205, 16, white);
  float db = 0;
  if (audio && SUCCEEDED(audio->GetMasterVolumeLevel(&db))) {
    wchar_t info[36];
    swprintf(info, 36, L"%+.1f дБ", db);
    label(info, 211, 206, 14, gray, 85);
  }
  label(audio ? to_wstring(level) + L" %" : L"—", 305, 205, 16, mint, 65);
  int pos = audio ? level * 326 / 100 : 0;
  box(27, 245, 326, 4, panel, 4);
  if (pos)
    box(27, 245, pos, 4, mint, 4);
  box(20 + pos, 240, 14, 14, audio ? white : gray, 14);
  box(22, 271, 336, 1, panel, 0);
  auto toggle = [&](int y, bool on) {
    box(316, y, 42, 23, on ? mint : RGB(70, 68, 82), 23);
    box(on ? 338 : 319, y + 3, 17, 17, on ? dark : white, 17);
  };
  label(L"Автозапуск в трее", 22, 288, 16, white);
  toggle(288, startup);
  label(fault ? L"Обновить устройства" : L"Говорить по кнопке", 22, 333, 16,
        fault ? mint : white);
  if (!fault)
    toggle(332, armed);
  else
    label(L"↻", 326, 327, 22, mint);
  BitBlt(dc, 0, 0, 380, 392, g, 0, 0, SRCCOPY);
  SelectObject(g, old);
  DeleteObject(bmp);
  DeleteDC(g);
  EndPaint(win, &ps);
}
void volume(int x) {
  if (!audio)
    return;
  int v = x <= 27 ? 0 : x >= 353 ? 100 : ((x - 27) * 100 + 163) / 326;
  if (SUCCEEDED(audio->SetMasterVolumeLevelScalar(v * .01f, nullptr)))
    level = v;
  refresh();
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  int x = short(LOWORD(l)), y = short(HIWORD(l));

  if (explorerReady && m == explorerReady) {
    inTray = false;
    syncIcon();
    return 0;
  }
  switch (m) {
  case restoreEvent:
    restore();
    return 0;
  case WM_SYSCOMMAND:
    if ((w & 0xfff0) == SC_MINIMIZE && inTray) {
      hideWindow();
      return 0;
    }
    break;
  case WM_CLOSE:
    if (inTray)
      hideWindow();
    else
      DestroyWindow(h);
    return 0;
  case WM_ENDSESSION:
    if (w)
      releaseMic();
    return 0;
  case trayEvent:
    if (l == WM_LBUTTONUP)
      restore();
    else if (l == WM_RBUTTONUP)
      menuTray();
    return 0;
  case WM_PAINT:
    paint();
    return 0;
  case WM_TIMER:
    if (w == 1)
      tick();
    else {
      if (!inTray) {
        syncIcon();
        if (!inTray && !IsWindowVisible(h))
          restore();
      }
      if (!audio && armed && !bindingKey)
        scan();
    }
    return 0;
  case WM_MOUSEMOVE:
    if (dragging)
      volume(x);
    return 0;
  case WM_CAPTURECHANGED:
    dragging = false;
    return 0;
  case WM_LBUTTONUP:
    if (dragging) {
      dragging = false;
      ReleaseCapture();
      return 0;
    }
    if (x >= 182 && x <= 360 && y >= 150 && y <= 188 && !bindingKey &&
        bindClick) {
      bindingKey = true;
      deadline = GetTickCount64() + 10000;
      refresh();
    }
    return 0;
  case WM_LBUTTONDOWN:
    bindClick = !bindingKey && x >= 182 && x <= 360 && y >= 150 && y <= 188;
    if (bindingKey || x < 20 || x > 360)
      return 0;
    if (y >= 97 && y <= 137) {
      HMENU menu = CreatePopupMenu();
      for (int i = 0; i < (int)names.size(); i++)
        AppendMenu(menu, MF_STRING | (i == selected ? MF_CHECKED : 0), i + 1,
                   names[i].c_str());
      AppendMenu(menu, MF_STRING, 10000, L"Обновить список");
      POINT p{20, 137};
      ClientToScreen(h, &p);
      int n = TrackPopupMenu(menu, TPM_RETURNCMD, p.x, p.y, 0, h, nullptr);
      DestroyMenu(menu);
      if (n == 10000)
        scan();
      else if (n)
        selectMic(n - 1);
    }
    if (y >= 232 && y <= 262 && audio) {
      dragging = true;
      SetCapture(h);
      volume(x);
    }
    if (y >= 280 && y <= 319)
      toggleStartup();
    if (y >= 325 && y <= 366) {
      if (fault)
        scan();
      else if (audio) {
        blocked = true;
        live = false;
        if (SUCCEEDED(audio->SetMute(!armed, nullptr)))
          armed = !armed;
        else
          fault = true;
        refresh();
      }
    }
    return 0;
  case WM_DESTROY:
    Shell_NotifyIcon(NIM_DELETE, &tray);
    for (auto i : icons)
      if (i)
        DestroyIcon(i);
    releaseMic();
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProc(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR cmd, int) {
  wchar_t dir[MAX_PATH], path[MAX_PATH];
  if (FAILED(SHGetFolderPath(nullptr, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE,
                             nullptr, 0, dir)))
    return 1;
  S target = S(dir) + L"\\Walkie-Talkie.exe";
  GetModuleFileName(nullptr, path, MAX_PATH);
  if (_wcsicmp(target.c_str(), path)) {
    if (MessageBox(nullptr,
                   L"Установить Walkie-Talkie в меню «Пуск» и "
                   L"запустить?\n\nПри запуске "
                   L"программа заглушит выбранный микрофон. Для передачи "
                   L"удерживайте V или назначенную кнопку.",
                   L"Walkie-Talkie   /   Установка",
                   MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
      return 0;
    if (!CopyFile(path, target.c_str(), FALSE) ||
        (INT_PTR)ShellExecute(nullptr, L"open", target.c_str(), nullptr,
                              nullptr, SW_SHOW) <= 32)
      MessageBox(nullptr, L"Закройте Walkie-Talkie и повторите установку.",
                 L"Walkie-Talkie", MB_ICONERROR);
    return 0;
  }
  HANDLE lock = CreateMutex(nullptr, FALSE, L"Local\\Walkie-TalkiePTT");
  if (!lock || GetLastError() == ERROR_ALREADY_EXISTS) {
    if (!wcscmp(cmd, L"")) {
      auto other = FindWindow(L"Walkie-TalkiePTT", nullptr);
      if (other)
        PostMessage(other, restoreEvent, 0, 0);
    }
    return 0;
  }
  exe = target;
  if (SUCCEEDED(SHGetFolderPath(nullptr, CSIDL_STARTUP, nullptr, 0, dir))) {
    linkPath = S(dir) + L"\\Walkie-Talkie.lnk";
    startup = GetFileAttributes(linkPath.c_str()) != INVALID_FILE_ATTRIBUTES;
  }
  SHGetFolderPath(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, dir);
  ini = S(dir) + L"\\Walkie-Talkie.ini";
  key = GetPrivateProfileInt(L"Walkie-Talkie", L"key", 'V', ini.c_str());
  if (key < 1 || key > 254)
    key = 'V';
  CoInitialize(nullptr);
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(&devices))))
    return 1;
  WNDCLASS wc = {};
  wc.lpfnWndProc = proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"Walkie-TalkiePTT";
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  icons[0] = badge(0xff7855ee);
  icons[1] = badge(0xff16845e);
  icons[2] = badge(0xffc64a42);
  wc.hIcon = icons[0];
  RegisterClass(&wc);
  DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT rect{0, 0, 380, 392};
  AdjustWindowRect(&rect, style, FALSE);
  win =
      CreateWindow(wc.lpszClassName, L"Walkie-Talkie", style, CW_USEDEFAULT,
                   CW_USEDEFAULT, rect.right - rect.left,
                   rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
  if (!win)
    return 1;
  if (auto lib = LoadLibraryExW(L"dwmapi.dll", nullptr,
                                LOAD_LIBRARY_SEARCH_SYSTEM32)) {
    auto attr = (HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD))GetProcAddress(
        lib, "DwmSetWindowAttribute");
    BOOL yes = TRUE;
    if (attr)
      attr(win, 20, &yes, sizeof(yes));
    FreeLibrary(lib);
  }
  explorerReady = RegisterWindowMessage(L"TaskbarCreated");
  tray.cbSize = sizeof(tray);
  tray.hWnd = win;
  tray.uID = 1;
  tray.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
  tray.uCallbackMessage = trayEvent;
  scan();
  if (wcscmp(cmd, L"--tray") || !inTray)
    ShowWindow(win, SW_SHOW);
  SetTimer(win, 1, 12, nullptr);
  SetTimer(win, 2, 3000, nullptr);
  MSG msg;
  while (GetMessage(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }
  devices->Release();
  CoUninitialize();
  return 0;
}
