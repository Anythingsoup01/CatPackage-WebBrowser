#include "WebView.h"

#include "WebBrowser.h"
#include "WebBrowserNative.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Native = WebBrowserNative;

// The engine's mouse buttons (0 left, 1 right, 2 middle) as CEF's (0 left, 1 middle, 2 right).
static int32_t CefButton(int32_t button) { return button == 1 ? 2 : button == 2 ? 1 : 0; }

void WebView::OnStart() {
  Native::Api &api = Native::Get();
  if (!api.Loaded) {
    Console::Error("WebBrowser: no browser: {}", api.Error);
    m_Failed = true;
    return;
  }
  if (!HasComponent<Panel>()) {
    Console::Error("WebBrowser: WebView '{}' needs a Panel to draw on.", GetName());
    m_Failed = true;
    return;
  }
  PageWidth = std::clamp(PageWidth, 320, 3840);
  PageHeight = std::clamp(PageHeight, 240, 2160);
  if (s_AdoptId || !s_AdoptUrl.empty()) { // (a window a page opened, or one opened at an address)
    m_Id = s_AdoptId;
    if (!s_AdoptUrl.empty())
      Url = s_AdoptUrl;
    s_AdoptId = 0;
    s_AdoptUrl.clear();
  }
  if (m_Id) {
    api.Resize(m_Id, PageWidth, PageHeight, Zoom);
  } else {
    // Its own Url, else its browser's default, else the home page (its own stays empty: it
    // follows the browser's).
    std::string url = Url;
    if (url.empty()) {
      WebBrowser *browser = GetScriptInParent<WebBrowser>();
      url = browser ? browser->GetDefaultUrl()
                    : Application::GetPackageSetting("WebBrowser", "HomePage", "https://www.google.com");
    }
    m_Id = api.Create(PageWidth, PageHeight, Zoom, url.c_str());
    if (!m_Id) {
      Console::Error("WebBrowser: couldn't open a page: {}", api.LastError());
      m_Failed = true;
      return;
    }
  }
  api.SetMuted(m_Id, Muted ? 1 : 0);
  m_Texture = DynamicTexture::Create((uint32_t)PageWidth, (uint32_t)PageHeight);
  m_Pixels.assign((size_t)PageWidth * PageHeight * 4, 255);
  m_Texture.SetPixels(m_Pixels.data(), m_Pixels.size());
  GetComponent<Panel>().texture() = (Texture)m_Texture;
}

void WebView::OnDestroy() {
  Native::Api &api = Native::Get();
  if (api.Loaded && m_Id) {
    api.Close(m_Id);
    for (int i = 0; i < 4; ++i) // (lets the close go through, in case nothing pumps again soon)
      api.Pump();
  }
  if (s_Focused == (uint64_t)*this)
    s_Focused = 0;
  m_Id = 0;
  m_Texture.Release();
}

void WebView::OnUpdate(float ts) {
  if (m_Failed || !m_Id)
    return;
  m_Time += ts;
  Native::PumpOncePerFrame();
  Native::Api &api = Native::Get();
  if (!api.IsOpen(m_Id)) { // (the page closed itself)
    m_Id = 0;
    m_Closed = true;
    return;
  }
  // The page.
  if (api.Frame(m_Id, m_Pixels.data(), PageWidth, PageHeight)) {
    // (panels draw a texture's rows bottom first: the page's top row goes last)
    const size_t row = (size_t)PageWidth * 4;
    m_Flipped.resize(m_Pixels.size());
    for (int32_t y = 0; y < PageHeight; ++y)
      std::memcpy(m_Flipped.data() + (size_t)(PageHeight - 1 - y) * row, m_Pixels.data() + (size_t)y * row, row);
    m_Texture.SetPixels(m_Flipped.data(), m_Flipped.size());
  }
  if (!Interactable) {
    LetGo();
    return;
  }
  // The pointer: moving over it, or dragging (held, wherever it goes).
  int32_t x, y;
  if ((m_Hovered || m_Buttons) && PointerPixel(x, y) && (x != m_LastX || y != m_LastY)) {
    api.MouseMove(m_Id, x, y, m_Buttons & 1, 0);
    m_LastX = x, m_LastY = y;
  }
  // Clicking somewhere else with the mouse takes the keyboard away.
  if (s_Focused == (uint64_t)*this && !m_Hovered && !m_Buttons && Input::MouseButtonPressed(MouseButton::Left))
    s_Focused = 0;
  if (s_Focused == (uint64_t)*this && UseComputerKeyboard) {
    Input::CaptureKeyboard(); // (the editor's shortcuts leave its keys alone)
    TypeFromComputer();
  }
  // The cursor, as a browser shows it.
  if (ShowCursor && m_Hovered) {
    const Cursor cursor = GetCursor();
    if (cursor != Cursor::Arrow)
      Input::SetCursorShape(cursor == Cursor::Hand ? CursorShape::Hand : CursorShape::Text);
  }
}

int32_t WebView::CreateBrowser(const std::string &url) {
  Native::Api &api = Native::Get();
  if (!api.Loaded)
    return 0;
  const int32_t id = api.Create(PageWidth, PageHeight, Zoom, url.c_str());
  if (!id)
    Console::Error("WebBrowser: couldn't open a page: {}", api.LastError());
  else
    api.SetMuted(id, Muted ? 1 : 0);
  return id;
}

void WebView::ShowBrowser(int32_t browserId) {
  Native::Api &api = Native::Get();
  if (!api.Loaded || browserId == m_Id || !browserId)
    return;
  if (m_Id) {
    LetGo();
    if (s_Focused == (uint64_t)*this)
      s_Focused = 0;
    if (!m_Flipped.empty())
      m_Frames[m_Id] = std::move(m_Flipped); // (shown again from this until it paints anew)
    m_Flipped.clear();
  }
  m_Id = browserId;
  m_Closed = false;
  m_Failed = false;
  api.Resize(m_Id, PageWidth, PageHeight, Zoom); // (and it paints: it may have been a different size)
  api.SetMuted(m_Id, Muted ? 1 : 0);
  // Its last picture, else white until it paints.
  auto it = m_Frames.find(m_Id);
  if (it != m_Frames.end() && it->second.size() == (size_t)PageWidth * PageHeight * 4) {
    m_Flipped = std::move(it->second);
    m_Texture.SetPixels(m_Flipped.data(), m_Flipped.size());
  } else {
    std::fill(m_Pixels.begin(), m_Pixels.end(), (uint8_t)255);
    m_Texture.SetPixels(m_Pixels.data(), m_Pixels.size());
  }
  if (it != m_Frames.end())
    m_Frames.erase(it);
}

void WebView::SetPageSize(int32_t width, int32_t height) {
  width = std::clamp(width, 320, 3840);
  height = std::clamp(height, 240, 2160);
  if (width == PageWidth && height == PageHeight)
    return;
  PageWidth = width;
  PageHeight = height;
  if (!m_Texture || !HasComponent<Panel>())
    return; // (not started: OnStart uses the new size)
  m_Texture.Release();
  m_Texture = DynamicTexture::Create((uint32_t)PageWidth, (uint32_t)PageHeight);
  m_Pixels.assign((size_t)PageWidth * PageHeight * 4, 255);
  m_Flipped.clear();
  m_Frames.clear(); // (pictures of the old size)
  m_Texture.SetPixels(m_Pixels.data(), m_Pixels.size());
  GetComponent<Panel>().texture() = (Texture)m_Texture;
  if (m_Id && Native::Get().Loaded)
    Native::Get().Resize(m_Id, PageWidth, PageHeight, Zoom);
}

void WebView::LetGo() {
  Native::Api &api = Native::Get();
  for (int32_t cef = 0; cef < 3; ++cef)
    if (m_Buttons & (1 << cef))
      api.MouseButton(m_Id, m_LastX, m_LastY, cef, 1, m_Clicks);
  if (m_Buttons || m_LastX >= 0)
    api.MouseMove(m_Id, m_LastX, m_LastY, 0, 1); // (the page sees the pointer leave: no hover left lit)
  m_Buttons = 0;
  m_LastX = m_LastY = -1;
  Unfocus();
}

WebView::Cursor WebView::GetCursor() const {
  if (!Interactable || !m_Hovered || !m_Id || !Native::Get().Loaded)
    return Cursor::Arrow;
  const int32_t state = Native::Get().State(m_Id);
  return state & Native::OverLink ? Cursor::Hand : state & Native::OverText ? Cursor::Text : Cursor::Arrow;
}

bool WebView::PointerPixel(int32_t &x, int32_t &y) const {
  Vector2 pixels, normalized;
  if (!UIPointer::GetPosition((uint64_t)*this, pixels, normalized))
    return false;
  x = std::clamp((int32_t)(normalized.X * (float)PageWidth), 0, PageWidth - 1);
  y = std::clamp((int32_t)(normalized.Y * (float)PageHeight), 0, PageHeight - 1);
  return true;
}

void WebView::OnPointerEnter() { m_Hovered = true; }

void WebView::OnPointerExit() {
  m_Hovered = false;
  Native::Api &api = Native::Get();
  if (api.Loaded && m_Id && !m_Buttons && Interactable)
    api.MouseMove(m_Id, m_LastX, m_LastY, 0, 1);
}

void WebView::OnPointerDown(int32_t button) {
  Native::Api &api = Native::Get();
  int32_t x, y;
  if (!api.Loaded || !m_Id || !Interactable || !PointerPixel(x, y))
    return;
  const int32_t cef = CefButton(button);
  m_Buttons |= 1 << cef;
  // (a second press soon, close by: a double click selects a word, a third a line)
  const bool again = m_Time - m_LastDownTime < 0.45f && std::abs(x - m_DownX) < 12 && std::abs(y - m_DownY) < 12;
  m_Clicks = again ? std::min(m_Clicks + 1, 3) : 1;
  m_LastDownTime = m_Time, m_DownX = x, m_DownY = y;
  api.MouseMove(m_Id, x, y, 0, 0);
  api.MouseButton(m_Id, x, y, cef, 0, m_Clicks);
  m_LastX = x, m_LastY = y;
  Focus();
}

void WebView::OnPointerUp(int32_t button) {
  Native::Api &api = Native::Get();
  const int32_t cef = CefButton(button);
  if (!api.Loaded || !m_Id || !(m_Buttons & (1 << cef)))
    return;
  m_Buttons &= ~(1 << cef);
  int32_t x = m_LastX, y = m_LastY;
  PointerPixel(x, y);
  api.MouseButton(m_Id, x, y, cef, 1, m_Clicks);
}

void WebView::OnScroll(float dx, float dy) {
  if (Interactable && Scrollable)
    Scroll(dx * 100.0f, dy * 100.0f);
}

void WebView::Scroll(float dx, float dy) {
  Native::Api &api = Native::Get();
  if (!api.Loaded || !m_Id)
    return;
  int32_t x = PageWidth / 2, y = PageHeight / 2;
  PointerPixel(x, y);
  api.Scroll(m_Id, x, y, (int)dx, (int)dy);
}

// The computer's keyboard: what's typed, and the keys that edit and move.
void WebView::TypeFromComputer() {
  Native::Api &api = Native::Get();
  const std::string typed = Input::GetTypedText();
  if (!typed.empty())
    api.Text(m_Id, typed.c_str());
  const bool ctrl = Input::KeyPressed(KeyCode::LeftControl) || Input::KeyPressed(KeyCode::RightControl);
  const bool shift = Input::KeyPressed(KeyCode::LeftShift) || Input::KeyPressed(KeyCode::RightShift);
  const int32_t mods = (shift ? 1 : 0) | (ctrl ? 2 : 0);
  static constexpr struct {
    KeyCode Key;
    int32_t Vk;
  } kKeys[] = {
      {KeyCode::Backspace, 8}, {KeyCode::Tab, 9},     {KeyCode::Enter, 13},   {KeyCode::KPEnter, 13},  {KeyCode::Escape, 27},
      {KeyCode::PageUp, 33},   {KeyCode::PageDown, 34}, {KeyCode::End, 35},   {KeyCode::Home, 36},     {KeyCode::Left, 37},
      {KeyCode::Up, 38},       {KeyCode::Right, 39},  {KeyCode::Down, 40},    {KeyCode::Delete, 46},
  };
  for (const auto &k : kKeys)
    if (Input::WasKeyTyped(k.Key))
      api.Key(m_Id, k.Vk, mods);
  if (ctrl) // (select all, copy, cut, paste, undo, redo)
    for (KeyCode k : {KeyCode::A, KeyCode::C, KeyCode::X, KeyCode::V, KeyCode::Z, KeyCode::Y})
      if (Input::WasKeyTyped(k))
        api.Key(m_Id, (int32_t)k, mods);
}

void WebView::Focus() { s_Focused = (uint64_t)*this; }
void WebView::Unfocus() {
  if (s_Focused == (uint64_t)*this)
    s_Focused = 0;
}
bool WebView::HasFocus() const { return s_Focused == (uint64_t)*this; }

void WebView::Load(const std::string &url) {
  Native::Api &api = Native::Get();
  if (api.Loaded && m_Id)
    api.Load(m_Id, url.c_str());
}
void WebView::Back() {
  if (Native::Get().Loaded && m_Id)
    Native::Get().Navigate(m_Id, 0);
}
void WebView::Forward() {
  if (Native::Get().Loaded && m_Id)
    Native::Get().Navigate(m_Id, 1);
}
void WebView::Reload() {
  if (Native::Get().Loaded && m_Id)
    Native::Get().Navigate(m_Id, IsLoading() ? 3 : 2);
}

static int32_t StateOf(int32_t id) { return Native::Get().Loaded && id ? Native::Get().State(id) : 0; }
bool WebView::IsLoading() const { return StateOf(m_Id) & Native::Loading; }
bool WebView::CanGoBack() const { return StateOf(m_Id) & Native::CanGoBack; }
bool WebView::CanGoForward() const { return StateOf(m_Id) & Native::CanGoForward; }
bool WebView::WantsTyping() const { return StateOf(m_Id) & Native::WantsTyping; }

std::string WebView::GetUrl() const {
  char buffer[2048];
  Native::Api &api = Native::Get();
  return api.Loaded && m_Id && api.TextOf(m_Id, 0, buffer, sizeof buffer) >= 0 ? std::string(buffer) : std::string();
}
std::string WebView::GetTitle() const {
  char buffer[1024];
  Native::Api &api = Native::Get();
  return api.Loaded && m_Id && api.TextOf(m_Id, 1, buffer, sizeof buffer) >= 0 ? std::string(buffer) : std::string();
}

void WebView::Type(const std::string &utf8) {
  if (Native::Get().Loaded && m_Id)
    Native::Get().Text(m_Id, utf8.c_str());
}
void WebView::PressKey(int32_t vk, int32_t modifiers) {
  if (Native::Get().Loaded && m_Id)
    Native::Get().Key(m_Id, vk, modifiers);
}
