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
           white = RGB(244, 247, 252), dark = RGB(16, 19, 25),
           panel = RGB(32, 37, 48);
void refresh() { InvalidateRect(win, nullptr, FALSE); }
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
  GetPrivateProfileString(L"Walkie-Talkie", L"input", L"", saved, 1024, ini.c_str());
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
  auto bmp = CreateCompatibleBitmap(dc, 460, 540);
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
  box(0, 0, 460, 540, dark, 0);
  label(L"Walkie-Talkie", 28, 16, 29, white, 270, 700);
  label(L"PUSH  TO  TALK", 313, 29, 14, mint);
  auto accent = fault ? RGB(255, 144, 122) : live ? mint : gray;
  box(26, 76, 408, 125, live ? RGB(58, 42, 94) : panel, 30);
  label(fault    ? L"Нет контроля"
        : !armed ? L"Открыт"
        : live   ? L"В эфире"
                 : L"Тишина",
        46, 94, 30, accent, 250, 700);
  label(fault    ? L"Проверьте вход"
        : !armed ? L"Рация отключена"
        : live   ? L"Отпустите кнопку"
                 : L"Удерживайте кнопку",
        47, 145, 16, white, 225);
  for (int i = 0; i < 17; i++) {
    int h = live ? 10 + int(58 * abs(sin(i * 2.7 + GetTickCount64() / 150.0) *
                                     sin(i * .19)))
                 : 4 + int(12 * abs(sin(i * .82)));
    box(278 + i * 8, 138 - h / 2, 4, h, accent, 4);
  }
  label(L"Источник ввода", 28, 222, 16, gray);
  box(26, 251, 408, 48, panel);
  label(selected < 0 ? L"Выбрать микрофон" : names[selected], 42, 263, 17,
        white, 338);
  label(L"⌄", 398, 258, 20, mint);
  label(L"Кнопка передачи", 28, 329, 18, white);
  box(218, 316, 216, 50, panel);
  label(bindingKey ? L"Нажмите кнопку…" : keyName(), 238, 329, 17, mint, 185,
        600);
  float db = 0;
  if (audio && SUCCEEDED(audio->GetMasterVolumeLevel(&db))) {
    wchar_t info[36];
    swprintf(info, 36, L"%+.1f дБ", db);
    label(info, 244, 389, 17, gray, 115);
  }
  label(L"Усиление входа", 28, 389, 18, white);
  label(audio ? to_wstring(level) + L" %" : L"—", 372, 389, 17, mint);
  box(30, 434, 400, 6, panel);
  box(30, 434, level * 4, 6, mint);
  box(22 + level * 4, 429, 16, 16, white);
  box(26, 470, 408, 48, mint);
  label(fault   ? L"Обновить устройства"
        : armed ? L"Отключить рацию и открыть микрофон"
                : L"Включить рацию",
        45, 482, 17, dark, 380, 650);
  BitBlt(dc, 0, 0, 460, 540, g, 0, 0, SRCCOPY);
  SelectObject(g, old);
  DeleteObject(bmp);
  DeleteDC(g);
  EndPaint(win, &ps);
}
void volume(int x) {
  if (!audio)
    return;
  int v = x < 30 ? 0 : x > 430 ? 100 : (x - 30) / 4;
  if (SUCCEEDED(audio->SetMasterVolumeLevelScalar(v * .01f, nullptr)))
    level = v;
  refresh();
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  int x = short(LOWORD(l)), y = short(HIWORD(l));
  switch (m) {
  case WM_PAINT:
    paint();
    return 0;
  case WM_TIMER:
    tick();
    if (live && w == 2 && !IsIconic(h))
      refresh();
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
    if (x >= 218 && x <= 434 && y >= 316 && y <= 366 && !bindingKey &&
        bindClick) {
      bindingKey = true;
      deadline = GetTickCount64() + 10000;
      refresh();
    }
    return 0;
  case WM_LBUTTONDOWN:
    bindClick = !bindingKey && x >= 218 && x <= 434 && y >= 316 && y <= 366;
    if (bindingKey || x < 22 || x > 438)
      return 0;
    if (y >= 251 && y <= 299) {
      HMENU menu = CreatePopupMenu();
      for (int i = 0; i < (int)names.size(); i++)
        AppendMenu(menu, MF_STRING | (i == selected ? MF_CHECKED : 0), i + 1,
                   names[i].c_str());
      AppendMenu(menu, MF_STRING, 10000, L"Обновить список");
      POINT p{26, 299};
      ClientToScreen(h, &p);
      int n = TrackPopupMenu(menu, TPM_RETURNCMD, p.x, p.y, 0, h, nullptr);
      DestroyMenu(menu);
      if (n == 10000)
        scan();
      else if (n)
        selectMic(n - 1);
    }
    if (y >= 419 && y <= 455 && audio) {
      dragging = true;
      SetCapture(h);
      volume(x);
    }
    if (y >= 470 && y <= 518) {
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
    releaseMic();
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProc(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
  wchar_t dir[MAX_PATH], path[MAX_PATH];
  if (FAILED(SHGetFolderPath(nullptr, CSIDL_PROGRAMS | CSIDL_FLAG_CREATE,
                             nullptr, 0, dir)))
    return 1;
  S target = S(dir) + L"\\Walkie-Talkie.exe";
  GetModuleFileName(nullptr, path, MAX_PATH);
  if (_wcsicmp(target.c_str(), path)) {
    if (MessageBox(nullptr,
                   L"Установить Walkie-Talkie в меню «Пуск» и запустить?\n\nПри запуске "
                   L"программа заглушит выбранный микрофон. Для передачи "
                   L"удерживайте V или назначенную кнопку.",
                   L"Walkie-Talkie   /   Установка",
                   MB_OKCANCEL | MB_ICONINFORMATION) != IDOK)
      return 0;
    if (!CopyFile(path, target.c_str(), FALSE) ||
        (INT_PTR)ShellExecute(nullptr, L"open", target.c_str(), nullptr,
                              nullptr, SW_SHOW) <= 32)
      MessageBox(nullptr, L"Закройте Walkie-Talkie и повторите установку.", L"Walkie-Talkie",
                 MB_ICONERROR);
    return 0;
  }
  HANDLE lock = CreateMutex(nullptr, FALSE, L"Local\\Walkie-TalkiePTT");
  if (!lock || GetLastError() == ERROR_ALREADY_EXISTS)
    return 0;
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
  RegisterClass(&wc);
  DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT rect{0, 0, 460, 540};
  AdjustWindowRect(&rect, style, FALSE);
  win =
      CreateWindow(wc.lpszClassName, L"Walkie-Talkie", style, CW_USEDEFAULT,
                   CW_USEDEFAULT, rect.right - rect.left,
                   rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
  if (!win)
    return 1;
  scan();
  ShowWindow(win, SW_SHOW);
  SetTimer(win, 1, 12, nullptr);
  SetTimer(win, 2, 60, nullptr);
  MSG msg;
  while (GetMessage(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }
  devices->Release();
  CoUninitialize();
  return 0;
}
