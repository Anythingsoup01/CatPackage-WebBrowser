#include "WebBrowser.h"

#include "WebBrowserControl.h"
#include "WebBrowserNative.h"
#include "WebKeyboard.h"
#include "WebView.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cctype>
#include <cstdio>

namespace {

// What typing into the address bar becomes: a web address, or a search.
std::string AddressToUrl(std::string text) {
  while (!text.empty() && text.back() == ' ')
    text.pop_back();
  while (!text.empty() && text.front() == ' ')
    text.erase(text.begin());
  if (text.empty())
    return {};
  if (text.find("://") != std::string::npos || text.rfind("about:", 0) == 0 || text.rfind("data:", 0) == 0)
    return text;
  if (text.find(' ') == std::string::npos && text.find('.') != std::string::npos)
    return "https://" + text;
  std::string query;
  for (unsigned char c : text) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      query += (char)c;
    } else if (c == ' ') {
      query += '+';
    } else {
      char hex[4];
      std::snprintf(hex, sizeof hex, "%%%02X", c);
      query += hex;
    }
  }
  return "https://www.google.com/search?q=" + query;
}

Object TopOf(Object o) {
  for (Object p = o.GetParent(); p; p = p.GetParent())
    o = p;
  return o;
}

// Every descendant with script T, the first one.
template <typename T> Object FindWithScript(const Object &root) {
  if (Object(root).GetScript<T>())
    return root;
  for (size_t i = 0; i < root.GetChildCount(); ++i)
    if (Object found = FindWithScript<T>(root.GetChild(i)))
      return found;
  return {};
}

} // namespace

void WebBrowser::OnStart() {
  if (Object view = FindWithScript<WebView>(*this))
    m_View = (uint64_t)view;
  else
    Console::Error("WebBrowser: '{}' has no page (a WebView) under it.", GetName());
  // Its keyboard: its own, else one elsewhere in the same window (a world window's own canvas).
  Object keyboard = FindWithScript<WebKeyboard>(*this);
  if (!keyboard)
    keyboard = FindWithScript<WebKeyboard>(TopOf(*this));
  m_Keyboard = (uint64_t)keyboard;
  for (size_t i = 0; i < GetChildCount(); ++i) // (the address bar's text)
    if (WebBrowserControl *c = Object(GetChild(i)).GetScript<WebBrowserControl>(); c && c->Action == "address")
      if (Object text = Object(GetChild(i)).FindChildWithComponent<Text>())
        m_AddressText = (uint64_t)text;
  if (keyboard)
    keyboard.SetActive(false);
}

void WebBrowser::OnDestroy() {
  if (m_EditingAddress)
    m_EditingAddress = false;
}

WebView *WebBrowser::GetView() const { return m_View ? Object(m_View).GetScript<WebView>() : nullptr; }

Object WebBrowser::GetWindow() const {
  Object top = TopOf(*this);
  return top.HasComponent<Canvas>() ? Object(*this) : top;
}

void WebBrowser::OnUpdate(float ts) {
  WebView *view = GetView();
  if (!view)
    return;
  if (view->IsClosed()) { // (the page closed itself: a finished sign-in popup)
    Scene::Destroy(GetWindow());
    return;
  }
  // Windows the pages opened: a window each, beside the one that opened it.
  if (WebBrowserNative::Get().Loaded && view->IsReady()) {
    WebBrowserNative::Api &api = WebBrowserNative::Get();
    if (const int opened = api.TakeNewWindow())
      Spawn(opened, {});
  }
  // The keyboard follows the page's text fields, when it's asked to.
  const bool typing = view->WantsTyping();
  if (KeyboardWhenTyping && typing && !m_WasTyping && !m_KeyboardShown) {
    ShowKeyboard(true);
    m_KeyboardAuto = true;
  } else if (!typing && m_WasTyping && m_KeyboardAuto && !m_EditingAddress) {
    ShowKeyboard(false);
  }
  m_WasTyping = typing;

  // Clicking into the page ends typing an address.
  if (m_EditingAddress && view->HasFocus())
    EditAddress(false);
  // Typing an address with the computer's keyboard.
  if (m_EditingAddress) {
    Input::CaptureKeyboard();
    m_AddressEdit += Input::GetTypedText();
    if (Input::WasKeyTyped(KeyCode::Backspace))
      TypeKey(8);
    if (Input::WasKeyTyped(KeyCode::Enter) || Input::WasKeyTyped(KeyCode::KPEnter))
      TypeKey(13);
    if (Input::WasKeyTyped(KeyCode::Escape))
      EditAddress(false);
  }
  if ((m_TextWait -= ts) <= 0.0f || m_EditingAddress) {
    m_TextWait = 0.2f;
    UpdateToolbar();
  }
}

void WebBrowser::UpdateToolbar() {
  WebView *view = GetView();
  for (size_t i = 0; i < GetChildCount(); ++i) {
    WebBrowserControl *c = Object(GetChild(i)).GetScript<WebBrowserControl>();
    if (!c)
      continue;
    if (c->Action == "back")
      c->Enabled = view->CanGoBack();
    else if (c->Action == "forward")
      c->Enabled = view->CanGoForward();
    else if (c->Action == "reload")
      c->SetLabel(view->IsLoading() ? "X" : "R");
    else if (c->Action == "address")
      c->SetHighlighted(m_EditingAddress);
  }
  if (m_AddressText) {
    std::string shown = m_EditingAddress ? m_AddressEdit + "|" : view->GetUrl();
    if (shown.size() > 90)
      shown = "..." + shown.substr(shown.size() - 87);
    Object(m_AddressText).GetComponent<Text>().text() = shown;
  }
}

void WebBrowser::Press(const std::string &action) {
  WebView *view = GetView();
  if (!view)
    return;
  if (action == "back")
    view->Back();
  else if (action == "forward")
    view->Forward();
  else if (action == "reload")
    view->Reload();
  else if (action == "keyboard")
    ShowKeyboard(!m_KeyboardShown);
  else if (action == "new")
    OpenWindow(Application::GetPackageSetting("WebBrowser", "HomePage", "https://www.google.com"));
  else if (action == "close")
    Scene::Destroy(GetWindow());
  else if (action == "address")
    EditAddress(true);
}

void WebBrowser::EditAddress(bool on) {
  m_EditingAddress = on;
  m_AddressEdit.clear();
  if (on)
    if (WebView *view = GetView())
      view->Unfocus();
  // The on-screen keyboard, when there is one, unless the mouse clicked (the computer's
  // keyboard is at hand then).
  if (on && m_Keyboard && !Input::MouseButtonPressed(MouseButton::Left))
    ShowKeyboard(true);
  UpdateToolbar();
}

void WebBrowser::ShowKeyboard(bool show) {
  m_KeyboardShown = show && m_Keyboard;
  m_KeyboardAuto = false;
  if (!show && m_EditingAddress)
    EditAddress(false);
  if (!m_Keyboard)
    return;
  Object keyboard(m_Keyboard);
  keyboard.SetActive(show);
  if (WebKeyboard *k = keyboard.GetScript<WebKeyboard>())
    k->SetTarget((uint64_t)*this);
}

void WebBrowser::TypeText(const std::string &utf8) {
  if (m_EditingAddress)
    m_AddressEdit += utf8;
  else if (WebView *view = GetView())
    view->Type(utf8);
}

void WebBrowser::TypeKey(int32_t vk) {
  if (!m_EditingAddress) {
    if (WebView *view = GetView())
      view->PressKey(vk);
    return;
  }
  if (vk == 8 && !m_AddressEdit.empty()) { // (a whole UTF-8 character)
    size_t n = m_AddressEdit.size() - 1;
    while (n > 0 && ((unsigned char)m_AddressEdit[n] & 0xC0) == 0x80)
      --n;
    m_AddressEdit.erase(n);
  } else if (vk == 13) {
    const std::string url = AddressToUrl(m_AddressEdit);
    if (!url.empty())
      Load(url);
    m_EditingAddress = false;
    if (m_KeyboardShown && !m_KeyboardAuto)
      ShowKeyboard(false);
    UpdateToolbar();
  }
}

void WebBrowser::Load(const std::string &url) {
  if (WebView *view = GetView())
    view->Load(url);
}

void WebBrowser::OpenWindow(const std::string &url) { Spawn(0, url); }

void WebBrowser::Spawn(int32_t browserId, const std::string &url) {
  WebView::AdoptNext(browserId, url);
  const uint64_t prefab = WindowPrefab ? WindowPrefab.GetAssetID() : kElementPrefab;
  Object made = Scene::Instantiate(Prefab(prefab));
  if (!made) {
    Console::Error("WebBrowser: couldn't make a window (prefab {} is missing).", prefab);
    WebView::AdoptNext(0, {});
    if (browserId)
      WebBrowserNative::Get().Close(browserId);
    return;
  }
  Object window = GetWindow();
  if (made.HasComponent<RectTransform>() && window.HasComponent<RectTransform>()) {
    // A UI element: in the same canvas, a step down and to the right.
    made.SetParent(window.GetParent());
    RectTransform from = window.GetComponent<RectTransform>(), to = made.GetComponent<RectTransform>();
    const Vector2 p = from.position();
    to.position() = Vector2(p.X + 40.0f, p.Y - 40.0f);
    return;
  }
  // A window in the world: beside this one, turned the same way.
  const Vector3 r = window.transform().rotation();
  const glm::quat rot(glm::vec3(r.X, r.Y, r.Z));
  const Vector3 p = window.transform().position();
  const glm::vec3 at = glm::vec3(p.X, p.Y, p.Z) + rot * glm::vec3(WindowOffset.X, WindowOffset.Y, WindowOffset.Z);
  made.transform().position() = Vector3(at.x, at.y, at.z);
  made.transform().rotation() = r;
}
