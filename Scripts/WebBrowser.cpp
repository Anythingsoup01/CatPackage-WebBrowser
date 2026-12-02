#include "WebBrowser.h"

#include "WebBrowserControl.h"
#include "WebBrowserNative.h"
#include "WebKeyboard.h"
#include "WebView.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <vector>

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

// A button (or the address) under the pointer, anywhere under `root`; the page isn't one.
bool AnyControlHovered(const Object &root) {
  Object o(root);
  if (WebBrowserControl *c = o.GetScript<WebBrowserControl>(); c && c->IsHovered())
    return true;
  if (o.HasComponent<Selectable>() && !o.GetScript<WebView>() && o.GetComponent<Selectable>().IsHovered())
    return true;
  for (size_t i = 0; i < root.GetChildCount(); ++i)
    if (AnyControlHovered(root.GetChild(i)))
      return true;
  return false;
}


// Layout sizes (the canvas's pixels).
constexpr float kToolbarH = 64.0f, kButton = 56.0f, kButtonH = 48.0f, kKeysW = 88.0f, kGap = 8.0f;
constexpr float kStripH = 52.0f, kStripW = 240.0f, kTabH = 40.0f, kSideTabH = 44.0f, kPlus = 44.0f, kTabGap = 6.0f;
constexpr float kMinTabW = 96.0f, kMaxTabW = 240.0f;

void Show(Object o, bool on) {
  if (o && o.IsActiveSelf() != on)
    o.SetActive(on);
}

// Puts a UI element's middle at (x, y) of its parent's middle, this size (only what changed).
void Place(Object o, float x, float y, float w, float h) {
  if (!o || !o.HasComponent<RectTransform>())
    return;
  RectTransform rt = o.GetComponent<RectTransform>();
  const Vector2 p = rt.position(), s = rt.size();
  auto near = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
  if (!near(p.X, x) || !near(p.Y, y))
    rt.position() = Vector2(x, y);
  if (!near(s.X, w) || !near(s.Y, h))
    rt.size() = Vector2(w, h);
}

std::string PageText(int32_t id, int which) { // (0 its address, 1 its title)
  WebBrowserNative::Api &api = WebBrowserNative::Get();
  if (!api.Loaded || !id)
    return {};
  char buffer[512];
  api.TextOf(id, which, buffer, (int)sizeof buffer);
  return buffer;
}

// At most `characters` characters (UTF-8 whole), "..." when cut.
std::string Shorten(const std::string &text, size_t characters) {
  size_t count = 0, i = 0;
  for (; i < text.size(); ++i)
    if (((unsigned char)text[i] & 0xC0) != 0x80 && ++count > characters)
      break;
  if (i >= text.size())
    return text;
  size_t cut = i;
  for (int k = 0; k < 3 && cut > 0; ++k) { // (room for the dots)
    --cut;
    while (cut > 0 && ((unsigned char)text[cut] & 0xC0) == 0x80)
      --cut;
  }
  return text.substr(0, cut) + "...";
}

// A tab at this size: its x at its right edge (the tabs narrow as they're added: left where the
// prefab put it, it ended up over the next tab, which took its clicks).
void PlaceTab(Object tab, float x, float y, float w, float h) {
  Place(tab, x, y, w, h);
  if (Object close = tab ? tab.FindChildByName("Close Tab", false) : Object())
    Place(close, w / 2 - 20.0f, 0.0f, 30.0f, 30.0f);
}

void SetText(Object o, const std::string &text) {
  if (Object label = o ? o.FindChildWithComponent<Text>(false) : Object())
    if (std::string(label.GetComponent<Text>().text()) != text)
      label.GetComponent<Text>().text() = text;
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
  if (Object address = FindChildWithComponent<InputText>())
    m_Address = (uint64_t)address;
  if (keyboard)
    keyboard.SetActive(false);
  m_WasInteractable = Interactable;
  Layout();
}

void WebBrowser::OnEditorUpdate(float) {
  if (LayoutKey() != m_LayoutKey)
    Layout();
}

void WebBrowser::OnDestroy() {
  // Its tabs' pages (the view closes the one it shows).
  WebBrowserNative::Api &api = WebBrowserNative::Get();
  if (!api.Loaded)
    return;
  for (size_t i = 0; i < m_TabBrowsers.size(); ++i)
    if (i != m_Active)
      api.Close(m_TabBrowsers[i]);
  m_TabBrowsers.clear();
  m_TabButtons.clear();
}

bool WebBrowser::EditingAddress() const {
  return m_Address && Object(m_Address).GetComponent<InputText>().IsEditing();
}

Object WebBrowser::ToolbarButton(const char *name) const { return FindChildByName(name, false); }

Object WebBrowser::Strip() const { return FindChildByName("Tabs", false); }

WebView *WebBrowser::GetView() const { return m_View ? Object(m_View).GetScript<WebView>() : nullptr; }

std::string WebBrowser::GetDefaultUrl() const {
  if (!Url.empty())
    return Url;
  return Application::GetPackageSetting("WebBrowser", "HomePage", "https://www.google.com");
}

std::string WebBrowser::GetStartUrl() const {
  if (WebView *view = GetView(); view && !view->Url.empty())
    return view->Url;
  return GetDefaultUrl();
}

Object WebBrowser::GetWindow() const {
  // Alone on a world-space canvas of its own (Create > UI > Web Browser): the canvas.
  Object parent = GetParent();
  if (parent && parent.GetChildCount() == 1 && parent.HasComponent<Canvas>() &&
      parent.GetComponent<Canvas>().renderMode() == CanvasRenderMode::WorldSpace)
    return parent;
  Object top = TopOf(*this);
  return top.HasComponent<Canvas>() ? Object(*this) : top;
}

bool WebBrowser::IsInteracting() const {
  if (!Interactable)
    return false;
  if (EditingAddress())
    return true;
  if (WebView *view = GetView(); view && view->IsInteracting())
    return true;
  // Its toolbar and tabs, and its keyboard (its own, or the window's).
  return AnyControlHovered(*this) || (m_Keyboard && AnyControlHovered(Object(m_Keyboard)));
}

void WebBrowser::OnUpdate(float ts) {
  WebView *view = GetView();
  if (!view)
    return;
  // (its page follows its own switches)
  view->Interactable = Interactable;
  view->Scrollable = Scrollable;
  if (!Interactable && EditingAddress())
    Object(m_Address).GetComponent<InputText>().EndEdit();
  // Its first tab: the page the view opened.
  if (m_TabBrowsers.empty() && view->IsReady()) {
    m_TabBrowsers.push_back(view->GetBrowserId());
    Object strip = Strip();
    Object first = strip ? strip.FindChildByName("Tab", false) : Object();
    if (!first && strip) {
      first = Scene::Instantiate(Prefab(kTabPrefab));
      if (first)
        first.SetParent(strip);
    }
    m_TabButtons.push_back((uint64_t)first);
    m_Active = 0;
    m_TextWait = 0.0f;
  }
  if (LayoutKey() != m_LayoutKey)
    Layout();
  // Turned off: back to its page, to stay there.
  if (m_WasInteractable && !Interactable && view->IsReady())
    Load(GetStartUrl());
  m_WasInteractable = Interactable;

  if (view->IsClosed()) { // (the page closed itself: a finished sign-in popup)
    if (m_TabBrowsers.size() > 1)
      CloseTab(m_Active);
    else
      Scene::Destroy(GetWindow());
    return;
  }
  // Windows the pages opened: a tab each (a window beside this one when tabs are off).
  if (WebBrowserNative::Get().Loaded && view->IsReady()) {
    WebBrowserNative::Api &api = WebBrowserNative::Get();
    if (const int opened = api.TakeNewWindow()) {
      if (TabPosition != 0 && CanAddTab())
        SelectTab(AddTab(opened));
      else
        Spawn(opened, {});
    }
  }
  // The keyboard follows the page's text fields, when it's asked to.
  const bool typing = view->WantsTyping();
  const bool editingAddress = EditingAddress();
  if (KeyboardWhenTyping && typing && !m_WasTyping && !m_KeyboardShown) {
    ShowKeyboard(true);
    m_KeyboardAuto = true;
  } else if (!typing && m_WasTyping && m_KeyboardAuto && !editingAddress) {
    ShowKeyboard(false);
  }
  m_WasTyping = typing;

  // Typing an address: the page lets go of the keys, and the on-screen keyboard comes up unless
  // the mouse clicked it (the computer's keyboard is at hand then).
  if (editingAddress && !m_WasEditingAddress) {
    view->Unfocus();
    if (m_Keyboard && !m_KeyboardShown && !Input::MouseButtonPressed(MouseButton::Left)) {
      ShowKeyboard(true);
      m_KeyboardAuto = true;
    }
  } else if (!editingAddress && m_WasEditingAddress && m_KeyboardShown && m_KeyboardAuto && !typing) {
    ShowKeyboard(false);
  }
  m_WasEditingAddress = editingAddress;

  if ((m_TextWait -= ts) <= 0.0f) {
    m_TextWait = 0.2f;
    UpdateTabs();
    UpdateToolbar();
  }
}

// ---- Layout ----

uint64_t WebBrowser::LayoutKey() const {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
  Object self(*this);
  if (self.HasComponent<RectTransform>()) {
    const Vector2 size = self.GetComponent<RectTransform>().size();
    mix((uint64_t)(int64_t)(size.X * 4.0f));
    mix((uint64_t)(int64_t)(size.Y * 4.0f));
  }
  mix((uint64_t)TabPosition);
  mix((uint64_t)MaxTabs);
  mix((uint64_t)ShowBack | (uint64_t)ShowForward << 1 | (uint64_t)ShowReload << 2 | (uint64_t)ShowAddress << 3 |
      (uint64_t)ShowNewTab << 4 | (uint64_t)ShowClose << 5 | (uint64_t)ShowKeyboardButton << 6);
  mix(m_TabButtons.size());
  return h | 1; // (never 0: "not laid out yet")
}

void WebBrowser::Layout() {
  m_LayoutKey = LayoutKey();
  if (!HasComponent<RectTransform>())
    return;
  const Vector2 size = GetComponent<RectTransform>().size();
  float left = -size.X / 2, right = size.X / 2, top = size.Y / 2, bottom = -size.Y / 2;
  const int32_t where = std::clamp(TabPosition, 0, 4); // (None, Above, Below, Left, Right)
  Object strip = Strip();
  const bool tabs = where != 0 && strip;
  Show(strip, tabs);

  // The strip across the top or bottom.
  if (tabs && where == 1) {
    Place(strip, 0.0f, top - kStripH / 2, size.X, kStripH);
    top -= kStripH;
  } else if (tabs && where == 2) {
    Place(strip, 0.0f, bottom + kStripH / 2, size.X, kStripH);
    bottom += kStripH;
  }

  // The toolbar: its buttons from the left and right, the address in what's left between them.
  Object back = ToolbarButton("Back"), forward = ToolbarButton("Forward"), reload = ToolbarButton("Reload");
  Object address = ToolbarButton("Address"), keys = ToolbarButton("Keyboard"), close = ToolbarButton("Close");
  const bool shown[] = {back && ShowBack, forward && ShowForward, reload && ShowReload, address && ShowAddress,
                        keys && ShowKeyboardButton, close && ShowClose};
  bool toolbar = false;
  for (bool on : shown)
    toolbar |= on;
  Show(back, shown[0]), Show(forward, shown[1]), Show(reload, shown[2]);
  Show(address, shown[3]), Show(keys, shown[4]), Show(close, shown[5]);
  if (toolbar) {
    const float y = top - kToolbarH / 2;
    float x = left + kGap, xr = right - kGap;
    Object fromLeft[] = {back, forward, reload};
    for (int i = 0; i < 3; ++i)
      if (shown[i]) {
        Place(fromLeft[i], x + kButton / 2, y, kButton, kButtonH);
        x += kButton + kGap;
      }
    if (shown[5]) {
      Place(close, xr - kButton / 2, y, kButton, kButtonH);
      xr -= kButton + kGap;
    }
    if (shown[4]) {
      Place(keys, xr - kKeysW / 2, y, kKeysW, kButtonH);
      xr -= kKeysW + kGap;
    }
    if (shown[3])
      Place(address, (x + xr) / 2, y, std::max(xr - x, 40.0f), kButtonH);
    top -= kToolbarH;
  }

  // The strip down a side, beside the page.
  if (tabs && (where == 3 || where == 4)) {
    const float x = where == 3 ? left + kStripW / 2 : right - kStripW / 2;
    Place(strip, x, (top + bottom) / 2, kStripW, top - bottom);
    if (where == 3)
      left += kStripW;
    else
      right -= kStripW;
  }

  // The page: the rest (its pixels follow its size).
  Object page = m_View ? Object(m_View) : FindChildByName("Page", false);
  const float pageW = std::max(right - left, 1.0f), pageH = std::max(top - bottom, 1.0f);
  Place(page, (left + right) / 2, (top + bottom) / 2, pageW, pageH);
  if (WebView *view = GetView())
    view->SetPageSize((int32_t)std::lround(pageW), (int32_t)std::lround(pageH));

  if (!tabs)
    return;
  // The tabs in the strip, the + after them.
  std::vector<Object> buttons;
  if (!m_TabButtons.empty()) {
    for (uint64_t b : m_TabButtons)
      buttons.emplace_back(b);
  } else { // (while editing: the ones the prefab has)
    for (const Object &c : strip.GetChildren())
      if (c.GetName() != "New Tab")
        buttons.push_back(c);
  }
  Object plus = strip.FindChildByName("New Tab", false);
  Show(plus, ShowNewTab);
  const float plusRoom = ShowNewTab && plus ? kPlus + kTabGap : 0.0f;
  const size_t n = std::max<size_t>(buttons.size(), 1);
  const float stripW = where <= 2 ? size.X : kStripW, stripH = where <= 2 ? kStripH : top - bottom;
  if (where <= 2) {
    const float room = stripW - 2 * kTabGap - plusRoom;
    m_Capacity = std::max<size_t>(1, (size_t)((room + kTabGap) / (kMinTabW + kTabGap)));
    const float w = std::clamp(room / (float)n - kTabGap, kMinTabW, kMaxTabW);
    float x = -stripW / 2 + kTabGap;
    for (Object &b : buttons) {
      PlaceTab(b, x + w / 2, 0.0f, w, kTabH);
      x += w + kTabGap;
    }
    Place(plus, x + kPlus / 2, 0.0f, kPlus, kTabH);
  } else {
    const float room = stripH - 2 * kTabGap - plusRoom;
    m_Capacity = std::max<size_t>(1, (size_t)((room + kTabGap) / (kSideTabH + kTabGap)));
    const float w = stripW - 2 * kTabGap;
    float y = stripH / 2 - kTabGap;
    for (Object &b : buttons) {
      PlaceTab(b, 0.0f, y - kSideTabH / 2, w, kSideTabH);
      y -= kSideTabH + kTabGap;
    }
    Place(plus, -stripW / 2 + kTabGap + kPlus / 2, y - kSideTabH / 2, kPlus, kSideTabH);
  }
}

// ---- Tabs ----

size_t WebBrowser::TabCapacity() const { return std::min<size_t>((size_t)std::max(MaxTabs, 1), m_Capacity); }

bool WebBrowser::CanAddTab() const { return TabPosition != 0 && m_TabBrowsers.size() < TabCapacity(); }

size_t WebBrowser::AddTab(int32_t browserId) {
  Object button = Scene::Instantiate(Prefab(kTabPrefab));
  if (!button)
    Console::Error("WebBrowser: the tab prefab ({}) is missing.", kTabPrefab);
  else if (Object strip = Strip())
    button.SetParent(strip);
  m_TabBrowsers.push_back(browserId);
  m_TabButtons.push_back((uint64_t)button);
  m_TextWait = 0.0f;
  return m_TabBrowsers.size() - 1;
}

void WebBrowser::SelectTab(size_t index) {
  WebView *view = GetView();
  if (!view || index >= m_TabBrowsers.size())
    return;
  if (EditingAddress())
    Object(m_Address).GetComponent<InputText>().EndEdit();
  view->ShowBrowser(m_TabBrowsers[index]);
  m_Active = index;
  m_TextWait = 0.0f; // (the address and tabs show it at once)
}

void WebBrowser::CloseTab(size_t index) {
  if (index >= m_TabBrowsers.size())
    return;
  if (m_TabBrowsers.size() == 1) { // (its last: the window goes)
    Scene::Destroy(GetWindow());
    return;
  }
  const int32_t id = m_TabBrowsers[index];
  if (index == m_Active)
    SelectTab(index + 1 < m_TabBrowsers.size() ? index + 1 : index - 1);
  if (WebBrowserNative::Get().Loaded)
    WebBrowserNative::Get().Close(id);
  if (WebView *view = GetView())
    view->ForgetBrowser(id);
  if (m_TabButtons[index])
    Scene::Destroy(Object(m_TabButtons[index]));
  m_TabBrowsers.erase(m_TabBrowsers.begin() + (std::ptrdiff_t)index);
  m_TabButtons.erase(m_TabButtons.begin() + (std::ptrdiff_t)index);
  if (m_Active > index)
    --m_Active;
  m_TextWait = 0.0f;
}

void WebBrowser::PressTab(const std::string &action, uint64_t control) {
  if (!Interactable)
    return;
  for (size_t i = 0; i < m_TabButtons.size(); ++i) {
    if (action == "tab" && m_TabButtons[i] == control) {
      SelectTab(i);
      return;
    }
    if (action == "close tab" && (uint64_t)Object(control).GetParent() == m_TabButtons[i]) {
      CloseTab(i);
      return;
    }
  }
}

void WebBrowser::UpdateTabs() {
  WebBrowserNative::Api &api = WebBrowserNative::Get();
  if (!api.Loaded)
    return;
  // Pages that closed themselves while not shown.
  for (size_t i = m_TabBrowsers.size(); i-- > 0;)
    if (i != m_Active && !api.IsOpen(m_TabBrowsers[i]))
      CloseTab(i);
  for (size_t i = 0; i < m_TabButtons.size(); ++i) {
    Object button(m_TabButtons[i]);
    if (!button)
      continue;
    std::string title = PageText(m_TabBrowsers[i], 1);
    if (title.empty())
      title = PageText(m_TabBrowsers[i], 0);
    if (title.empty())
      title = "New Tab";
    const float w = button.HasComponent<RectTransform>() ? Vector2(button.GetComponent<RectTransform>().size()).X : 200.0f;
    SetText(button, Shorten(title, (size_t)std::max(3.0f, (w - 52.0f) / 11.0f)));
    if (WebBrowserControl *c = button.GetScript<WebBrowserControl>()) {
      c->SetHighlighted(i == m_Active);
      c->Enabled = Interactable;
    }
    if (Object x = button.FindChildByName("Close Tab", false))
      if (WebBrowserControl *c = x.GetScript<WebBrowserControl>())
        c->Enabled = Interactable;
  }
}

void WebBrowser::UpdateToolbar() {
  WebView *view = GetView();
  if (!view)
    return;
  auto enable = [&](Object b, bool on) {
    if (b && b.HasComponent<Selectable>())
      if (b.GetComponent<Selectable>().interactable() != on)
        b.GetComponent<Selectable>().interactable() = on;
  };
  enable(ToolbarButton("Back"), Interactable && view->CanGoBack());
  enable(ToolbarButton("Forward"), Interactable && view->CanGoForward());
  for (const char *name : {"Reload", "Close", "Keyboard"})
    enable(ToolbarButton(name), Interactable);
  if (Object strip = Strip())
    enable(strip.FindChildByName("New Tab", false), Interactable && CanAddTab());
  if (Object reload = ToolbarButton("Reload"))
    SetText(reload, view->IsLoading() ? "X" : "R");
  if (m_Address) {
    // The page's address, unless it's being typed over.
    Object address(m_Address);
    enable(address, Interactable);
    InputText field = address.GetComponent<InputText>();
    const std::string url = view->GetUrl();
    if (!field.IsEditing() && std::string(field.text()) != url)
      field.text() = url;
  }
}

void WebBrowser::Back() {
  if (WebView *view = GetView(); view && Interactable)
    view->Back();
}

void WebBrowser::Forward() {
  if (WebView *view = GetView(); view && Interactable)
    view->Forward();
}

void WebBrowser::Reload() {
  if (WebView *view = GetView(); view && Interactable)
    view->Reload();
}

void WebBrowser::NewTab() {
  if (!Interactable)
    return;
  const std::string home = GetDefaultUrl();
  if (TabPosition == 0) {
    OpenWindow(home);
    return;
  }
  WebView *view = GetView();
  if (!view || !CanAddTab())
    return;
  if (const int32_t id = view->CreateBrowser(home)) {
    SelectTab(AddTab(id));
    if (m_Address && ShowAddress) // (ready for an address, as a browser's new tab is)
      Object(m_Address).GetComponent<InputText>().BeginEdit(true);
  }
}

void WebBrowser::Close() {
  if (Interactable)
    Scene::Destroy(GetWindow());
}

void WebBrowser::ToggleKeyboard() {
  if (Interactable)
    ShowKeyboard(!m_KeyboardShown);
}

void WebBrowser::Navigate(const std::string &address) {
  const std::string url = AddressToUrl(address);
  if (!url.empty() && Interactable)
    Load(url);
  if (m_KeyboardShown && m_KeyboardAuto)
    ShowKeyboard(false);
  m_TextWait = 0.0f; // (the address shows the page's own at once)
}

void WebBrowser::Press(const std::string &action) {
  if (action == "back") Back();
  else if (action == "forward") Forward();
  else if (action == "reload") Reload();
  else if (action == "new") NewTab();
  else if (action == "close") Close();
  else if (action == "keyboard") ToggleKeyboard();
  else if (action == "address" && m_Address) Object(m_Address).GetComponent<InputText>().BeginEdit(true);
}

void WebBrowser::ShowKeyboard(bool show) {
  m_KeyboardShown = show && m_Keyboard;
  m_KeyboardAuto = false;
  if (!m_Keyboard)
    return;
  Object keyboard(m_Keyboard);
  keyboard.SetActive(show);
  if (WebKeyboard *k = keyboard.GetScript<WebKeyboard>())
    k->SetTarget((uint64_t)*this);
}

// From the on-screen keyboard: into the address while it's being typed, else the page.
void WebBrowser::TypeText(const std::string &utf8) {
  if (EditingAddress()) {
    InputText field = Object(m_Address).GetComponent<InputText>();
    field.text() = std::string(field.text()) + utf8;
  } else if (WebView *view = GetView()) {
    view->Type(utf8);
  }
}

void WebBrowser::TypeKey(int32_t vk) {
  if (!EditingAddress()) {
    if (WebView *view = GetView())
      view->PressKey(vk);
    return;
  }
  InputText field = Object(m_Address).GetComponent<InputText>();
  std::string text = field.text();
  if (vk == 8 && !text.empty()) { // (a whole UTF-8 character)
    size_t n = text.size() - 1;
    while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)
      --n;
    text.erase(n);
    field.text() = text;
  } else if (vk == 13) {
    field.EndEdit(true); // (its OnSubmit: Navigate)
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
