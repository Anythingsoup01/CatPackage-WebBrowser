#include "WebBrowserWindow.h"

#include "WebBrowserNative.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

namespace Native = WebBrowserNative;

glm::vec3 V(const Vector3 &v) { return {v.X, v.Y, v.Z}; }
Vector3 V(const glm::vec3 &v) { return {v.x, v.y, v.z}; }
glm::quat Q(const Vector4 &q) { return glm::quat(q.A, q.X, q.Y, q.Z); }

// An object's world rotation (its Euler angles, radians, as the engine applies them).
glm::quat WorldRotation(const Object &o) { return glm::quat(V(Object(o).transform().rotation().get())); }

// A window a page opened, waiting for the prefab instance about to start (see SpawnWindow).
int s_AdoptBrowser = 0;
std::string s_AdoptUrl;

// The keyboard's layouts: a row a line, keys split by spaces. Words in braces act:
// {shift} {sym} {back} {enter} {space} {hide} {.com}; anything else types itself.
const char *kLetters[] = {
    "1 2 3 4 5 6 7 8 9 0 {back}",
    "q w e r t y u i o p",
    "a s d f g h j k l {enter}",
    "{shift} z x c v b n m , . /",
    "{sym} @ {space} - {.com} {hide}",
};
const char *kSymbols[] = {
    "! @ # $ % ^ & * ( ) {back}",
    "~ ` _ = + [ ] { } |",
    "; : ' \" < > ? \\ / {enter}",
    "{shift} 1 2 3 4 5 6 7 8 9 0",
    "{abc} , {space} . {.com} {hide}",
};

float KeyWidth(const std::string &action) {
  if (action == "{space}")
    return 4.6f;
  if (action == "{back}" || action == "{enter}" || action == "{shift}" || action == "{sym}" || action == "{abc}")
    return 1.6f;
  if (action == "{.com}" || action == "{hide}")
    return 1.3f;
  return 1.0f;
}

std::string KeyLabel(const std::string &action, bool shift) {
  if (action == "{back}") return "Del";
  if (action == "{enter}") return "Enter";
  if (action == "{shift}") return shift ? "SHIFT" : "Shift";
  if (action == "{sym}") return "?123";
  if (action == "{abc}") return "ABC";
  if (action == "{space}") return "";
  if (action == "{hide}") return "Hide";
  if (action == "{.com}") return ".com";
  if (shift && action.size() == 1 && action[0] >= 'a' && action[0] <= 'z')
    return std::string(1, (char)(action[0] - 32));
  return action;
}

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
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
      query += (char)c;
    else if (c == ' ')
      query += '+';
    else {
      char hex[4];
      std::snprintf(hex, sizeof hex, "%%%02X", c);
      query += hex;
    }
  }
  return "https://www.google.com/search?q=" + query;
}

constexpr glm::vec4 kButtonColor{0.22f, 0.25f, 0.31f, 1.0f};
constexpr glm::vec4 kHoverColor{0.30f, 0.34f, 0.42f, 1.0f};
constexpr glm::vec4 kPressColor{0.38f, 0.55f, 0.85f, 1.0f};
constexpr float kPokeContact = 0.004f; // a fingertip this close in front of the surface presses (m)
constexpr float kPokeRelease = 0.012f; // and lets go this far out
constexpr float kPokeHover = 0.06f;    // and points from this close

} // namespace

// ---- start / stop ----------------------------------------------------------------------------

void WebBrowserWindow::OnStart() {
  Collect();
  m_Grabbed = false;
  if (s_AdoptBrowser || !s_AdoptUrl.empty()) { // (a window spawned for a page's popup, or "+")
    m_Id = s_AdoptBrowser;
    if (!s_AdoptUrl.empty())
      Url = s_AdoptUrl;
    s_AdoptBrowser = 0;
    s_AdoptUrl.clear();
  }
  StartBrowser();
  LayoutKeyboard();
  ShowKeyboard(false, false);
}

void WebBrowserWindow::OnDestroy() {
  Native::Api &api = Native::Get();
  if (api.Loaded && m_Id) {
    api.Close(m_Id);
    for (int i = 0; i < 4; ++i) // (lets the close go through, in case nothing pumps again soon)
      api.Pump();
  }
  m_Id = 0;
  m_Texture.Release();
}

void WebBrowserWindow::Collect() {
  m_Window = FindChildByName("Window");
  m_Keyboard = FindChildByName("Keyboard");
  auto element = [](Object o) {
    Element e;
    e.Obj = o;
    e.Name = o ? o.GetName() : std::string();
    if (o && o.HasComponent<RectTransform>()) {
      RectTransform r = o.GetComponent<RectTransform>();
      const Vector2 p = r.position(), s = r.size();
      e.Center = {p.X, p.Y};
      e.Half = {s.X * 0.5f, s.Y * 0.5f};
    }
    if (o && o.HasComponent<Panel>()) {
      const Vector4 c = o.GetComponent<Panel>().color();
      e.Color = {c.X, c.Y, c.Z, c.A};
    }
    return e;
  };
  m_Buttons.clear();
  m_Keys.clear();
  if (m_Window) {
    m_Page = element(m_Window.FindChildByName("Page", false));
    m_Address = element(m_Window.FindChildByName("Address", false));
    m_Handle = element(m_Window.FindChildByName("Handle", false));
    if (m_Address.Obj)
      m_AddressText = m_Address.Obj.FindChildWithComponent<Text>();
    for (size_t i = 0; i < m_Window.GetChildCount(); ++i) {
      Object c = m_Window.GetChild(i);
      if (c.GetName().rfind("Button: ", 0) == 0)
        m_Buttons.push_back(element(c));
    }
  }
  if (m_Keyboard)
    for (size_t i = 0; i < m_Keyboard.GetChildCount(); ++i) {
      Object c = m_Keyboard.GetChild(i);
      if (c.GetName().rfind("Key ", 0) == 0)
        m_Keys.push_back(element(c));
    }
  if (!m_Window || !m_Page.Obj)
    Console::Error("WebBrowser: '{}' isn't a Web Browser prefab (no Window / Page).", GetName());
}

void WebBrowserWindow::StartBrowser() {
  Native::Api &api = Native::Get();
  if (!api.Loaded) {
    if (!m_Failed)
      Console::Error("WebBrowser: no browser: {}", api.Error);
    m_Failed = true;
    return;
  }
  PageWidth = std::clamp(PageWidth, 320, 3840);
  PageHeight = std::clamp(PageHeight, 240, 2160);
  if (m_Id) { // (adopted: a page opened it; it has its own size)
    int w = 0, h = 0;
    api.Size(m_Id, &w, &h);
    if (w > 0 && h > 0 && (w != PageWidth || h != PageHeight))
      api.Resize(m_Id, PageWidth, PageHeight, Zoom);
  } else {
    if (Url.empty())
      Url = Application::GetPackageSetting("WebBrowser", "HomePage", "https://www.google.com");
    m_Id = api.Create(PageWidth, PageHeight, Zoom, Url.c_str());
    if (!m_Id) {
      Console::Error("WebBrowser: couldn't open a browser: {}", api.LastError());
      m_Failed = true;
      return;
    }
  }
  api.SetMuted(m_Id, Muted ? 1 : 0);
  m_Texture = DynamicTexture::Create((uint32_t)PageWidth, (uint32_t)PageHeight);
  m_Pixels.assign((size_t)PageWidth * PageHeight * 4, 255);
  m_Texture.SetPixels(m_Pixels.data(), m_Pixels.size());
  if (m_Page.Obj)
    m_Page.Obj.GetComponent<Panel>().texture() = (Texture)m_Texture;
}

// ---- every frame ------------------------------------------------------------------------------

void WebBrowserWindow::OnUpdate(float ts) {
  if (m_Failed || !m_Id)
    return;
  Native::PumpOncePerFrame();
  Native::Api &api = Native::Get();
  if (!api.IsOpen(m_Id)) { // (the page closed itself: window.close(), a finished sign-in popup)
    m_Id = 0;
    Scene::Destroy(*this);
    return;
  }
  // Windows the pages opened: one each, beside this one.
  if (const int opened = api.TakeNewWindow())
    SpawnWindow(opened, {});

  if (!m_Grabbed) { // (placed in front of whoever's looking, the first frame)
    m_Grabbed = true;
    if (XR::IsActive())
      FaceHead();
  }
  UpdatePage();
  if (XR::IsActive()) {
    UpdateHand(XRHand::Left, ts);
    UpdateHand(XRHand::Right, ts);
  }

  const int state = api.State(m_Id);
  if ((state & Native::WantsTyping) && !(m_LastState & Native::WantsTyping) && !m_KeyboardShown)
    ShowKeyboard(true, true);
  else if (!(state & Native::WantsTyping) && (m_LastState & Native::WantsTyping) && m_KeyboardAuto && !m_EditingAddress)
    ShowKeyboard(false, false);
  m_LastState = state;
  UpdateLooks(ts);
}

void WebBrowserWindow::UpdatePage() {
  Native::Api &api = Native::Get();
  if (!api.Frame(m_Id, m_Pixels.data(), PageWidth, PageHeight))
    return;
  // (panels draw a texture's rows bottom first: the page's top row goes last)
  const size_t row = (size_t)PageWidth * 4;
  m_Flipped.resize(m_Pixels.size());
  for (int y = 0; y < PageHeight; ++y)
    std::memcpy(m_Flipped.data() + (size_t)(PageHeight - 1 - y) * row, m_Pixels.data() + (size_t)y * row, row);
  m_Texture.SetPixels(m_Flipped.data(), m_Flipped.size());
}

// ---- where hands point and touch ---------------------------------------------------------------

bool WebBrowserWindow::CanvasLocal(const Object &canvas, const glm::vec3 &world, glm::vec2 &pixel, float &depth) const {
  if (!canvas || !Object(canvas).HasComponent<Canvas>())
    return false;
  const float ppu = Object(canvas).GetComponent<Canvas>().pixelsPerUnit();
  const glm::vec3 local = glm::inverse(WorldRotation(canvas)) * (world - V(Object(canvas).transform().position().get()));
  pixel = glm::vec2(local.x, local.y) * ppu;
  depth = local.z;
  return true;
}

WebBrowserWindow::Hit WebBrowserWindow::ElementsAt(const Object &canvas, const glm::vec2 &px) const {
  Hit hit;
  auto inside = [&](const Element &e) {
    return e.Obj && e.Obj.IsActive() && std::fabs(px.x - e.Center.x) <= e.Half.x && std::fabs(px.y - e.Center.y) <= e.Half.y;
  };
  if ((uint64_t)canvas == (uint64_t)m_Window) {
    for (size_t i = 0; i < m_Buttons.size(); ++i)
      if (inside(m_Buttons[i])) {
        hit.What = Target::Button;
        hit.Index = (int)i;
        return hit;
      }
    if (inside(m_Address)) {
      hit.What = Target::Address;
      return hit;
    }
    // (the bar is small: grabbable a little around it)
    Element handle = m_Handle;
    handle.Half += glm::vec2(30.0f, 14.0f);
    if (inside(handle)) {
      hit.What = Target::Handle;
      return hit;
    }
    if (inside(m_Page)) {
      hit.What = Target::Page;
      const glm::vec2 topLeft = m_Page.Center + glm::vec2(-m_Page.Half.x, m_Page.Half.y);
      hit.Pixel = {(int)((px.x - topLeft.x) / (m_Page.Half.x * 2.0f) * (float)PageWidth),
                   (int)((topLeft.y - px.y) / (m_Page.Half.y * 2.0f) * (float)PageHeight)};
      hit.Pixel = glm::clamp(hit.Pixel, glm::ivec2(0), glm::ivec2(PageWidth - 1, PageHeight - 1));
      return hit;
    }
  } else if ((uint64_t)canvas == (uint64_t)m_Keyboard) {
    for (size_t i = 0; i < m_Keys.size(); ++i)
      if (inside(m_Keys[i])) {
        hit.What = Target::Key;
        hit.Index = (int)i;
        return hit;
      }
  }
  return hit;
}

WebBrowserWindow::Hit WebBrowserWindow::RayHit(const glm::vec3 &origin, const glm::vec3 &dir) const {
  Hit best;
  for (const Object &canvas : {m_Window, m_Keyboard}) {
    if (!canvas || !canvas.IsActive())
      continue;
    const glm::quat rot = WorldRotation(canvas);
    const glm::vec3 normal = rot * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 center = V(Object(canvas).transform().position().get());
    const float facing = glm::dot(dir, normal);
    if (facing > -1e-4f) // (from behind, or along it)
      continue;
    const float t = glm::dot(center - origin, normal) / facing;
    if (t < 0.0f || t > best.Distance)
      continue;
    glm::vec2 px;
    float depth;
    const glm::vec3 point = origin + dir * t;
    CanvasLocal(canvas, point, px, depth);
    Hit hit = ElementsAt(canvas, px);
    if (hit.What == Target::None)
      continue;
    hit.Point = point;
    hit.Distance = t;
    best = hit;
  }
  return best;
}

WebBrowserWindow::Hit WebBrowserWindow::PointHit(const glm::vec3 &tip) const {
  Hit best;
  float bestDepth = 1e9f;
  for (const Object &canvas : {m_Window, m_Keyboard}) {
    if (!canvas || !canvas.IsActive())
      continue;
    glm::vec2 px;
    float depth;
    if (!CanvasLocal(canvas, tip, px, depth) || depth < -0.03f || depth > kPokeHover || std::fabs(depth) >= bestDepth)
      continue;
    Hit hit = ElementsAt(canvas, px);
    if (hit.What == Target::None)
      continue;
    hit.Point = tip;
    hit.Depth = depth;
    bestDepth = std::fabs(depth);
    best = hit;
  }
  return best;
}

void WebBrowserWindow::UpdateHand(XRHand hand, float ts) {
  Native::Api &api = Native::Get();
  HandState &h = m_Hands[(size_t)hand];
  const XRPose aim = XR::ToWorld(XR::GetAimPose(hand));
  const bool tracked = XR::IsHandTracked(hand);

  // The fingertip (or a controller's tip, a little ahead of it).
  bool hasTip = false;
  glm::vec3 tip(0.0f);
  if (tracked) {
    const XRPose index = XR::ToWorld(XR::GetJoint(hand, XRHandJoint::IndexTip));
    if (index.Valid)
      hasTip = true, tip = V(index.Position);
  } else if (aim.Valid) {
    hasTip = true;
    tip = V(aim.Position) + Q(aim.Rotation) * glm::vec3(0.0f, 0.0f, -0.04f);
  }

  // Moving the window by its bar.
  const bool grip = tracked ? XR::GetPinch(hand) > 0.8f || XR::GetFist(hand) > 0.8f : XR::GetGrip(hand) > 0.6f;
  if (h.Grabbing) {
    if (!grip || !aim.Valid) {
      h.Grabbing = false;
    } else {
      const glm::vec3 hold = V(aim.Position) + Q(aim.Rotation) * h.GrabOffset;
      transform().position() = V(hold);
      FaceHead();
      return;
    }
  }

  // Touch: a fingertip on the surface presses; moving it drags; lifting it lets go.
  const Hit touch = hasTip ? PointHit(tip) : Hit{};
  if (h.Poking) {
    const bool lifted = touch.What == Target::None || touch.Depth > kPokeRelease;
    if (h.Pressed == Target::Page) {
      const glm::ivec2 px = touch.What == Target::Page ? touch.Pixel : h.LastPixel;
      if (lifted) {
        api.MouseButton(m_Id, px.x, px.y, 0, 1, 1);
        XR::Vibrate(hand, 0.2f, 0.02f);
      } else if (px != h.LastPixel) {
        api.MouseMove(m_Id, px.x, px.y, 1, 0);
      }
      h.LastPixel = px;
    }
    if (lifted) {
      h.Poking = false;
      h.Pressed = Target::None;
    }
    return; // (the ray waits while a finger is pressing)
  }
  if (touch.What != Target::None && touch.Depth <= kPokeContact && !h.RayDown) {
    h.Poking = true;
    h.Pressed = touch.What;
    h.PressedIndex = touch.Index;
    XR::Vibrate(hand, 0.35f, 0.03f);
    switch (touch.What) {
    case Target::Page:
      h.LastPixel = touch.Pixel;
      api.MouseMove(m_Id, touch.Pixel.x, touch.Pixel.y, 0, 0);
      api.MouseButton(m_Id, touch.Pixel.x, touch.Pixel.y, 0, 0, 1);
      break;
    case Target::Button: PressButton(m_Buttons[touch.Index].Name); break;
    case Target::Key: PressKey(touch.Index); break;
    case Target::Address: PressButton("Address"); break;
    default: break;
    }
    return;
  }
  if (touch.What == Target::Page && !h.RayDown) { // (a fingertip hovering: the pointer follows it)
    if (touch.Pixel != h.LastPixel)
      api.MouseMove(m_Id, touch.Pixel.x, touch.Pixel.y, 0, 0);
    h.LastPixel = touch.Pixel;
    return;
  }

  // Pointing: the trigger (a pinch, for tracked hands) presses where the ray meets.
  if (!aim.Valid)
    return;
  const glm::vec3 origin = V(aim.Position);
  const glm::vec3 dir = glm::normalize(Q(aim.Rotation) * glm::vec3(0.0f, 0.0f, -1.0f));
  const Hit ray = RayHit(origin, dir);
  const bool down = XR::IsButtonDown(hand, XRButton::Trigger);
  const bool pressed = XR::WasPressed(hand, XRButton::Trigger);
  if (h.RayDown) {
    if (h.Pressed == Target::Page) {
      // (dragging off the page keeps dragging from its edge)
      glm::ivec2 px = h.LastPixel;
      if (ray.What == Target::Page)
        px = ray.Pixel;
      if (!down)
        api.MouseButton(m_Id, px.x, px.y, 0, 1, 1);
      else if (px != h.LastPixel)
        api.MouseMove(m_Id, px.x, px.y, 1, 0);
      h.LastPixel = px;
    }
    if (!down) {
      h.RayDown = false;
      h.Pressed = Target::None;
    }
    return;
  }
  if (ray.What == Target::Handle && (XR::WasPressed(hand, XRButton::Grip) || (grip && pressed) || (tracked && pressed))) {
    h.Grabbing = true; // (held where it was grabbed, relative to the hand)
    h.GrabOffset = glm::inverse(Q(aim.Rotation)) * (V(transform().position().get()) - origin);
    XR::Vibrate(hand, 0.3f, 0.03f);
    return;
  }
  if (ray.What == Target::Page) {
    if (ray.Pixel != h.LastPixel)
      api.MouseMove(m_Id, ray.Pixel.x, ray.Pixel.y, 0, 0);
    h.LastPixel = ray.Pixel;
    // Scrolling: the thumbstick while pointing at the page.
    const float stick = XR::GetThumbstick(hand).Y;
    if (std::fabs(stick) > 0.15f) {
      h.ScrollRest += stick * 1400.0f * ts;
      const int dy = (int)h.ScrollRest;
      if (dy != 0) {
        api.Scroll(m_Id, ray.Pixel.x, ray.Pixel.y, 0, dy);
        h.ScrollRest -= (float)dy;
      }
    }
  }
  if (!pressed || ray.What == Target::None)
    return;
  h.RayDown = true;
  h.Pressed = ray.What;
  h.PressedIndex = ray.Index;
  XR::Vibrate(hand, 0.25f, 0.02f);
  switch (ray.What) {
  case Target::Page:
    h.LastPixel = ray.Pixel;
    api.MouseButton(m_Id, ray.Pixel.x, ray.Pixel.y, 0, 0, 1);
    break;
  case Target::Button: PressButton(m_Buttons[ray.Index].Name); break;
  case Target::Key: PressKey(ray.Index); break;
  case Target::Address: PressButton("Address"); break;
  default: break;
  }
}

// ---- toolbar, keyboard ------------------------------------------------------------------------

void WebBrowserWindow::PressButton(const std::string &name) {
  Native::Api &api = Native::Get();
  for (Element &b : m_Buttons)
    if (b.Name == name)
      b.Flash = 0.15f;
  if (name == "Button: Back")
    api.Navigate(m_Id, 0);
  else if (name == "Button: Forward")
    api.Navigate(m_Id, 1);
  else if (name == "Button: Reload")
    api.Navigate(m_Id, (api.State(m_Id) & Native::Loading) ? 3 : 2);
  else if (name == "Button: Keyboard")
    ShowKeyboard(!m_KeyboardShown, false);
  else if (name == "Button: New")
    SpawnWindow(0, Application::GetPackageSetting("WebBrowser", "HomePage", "https://www.google.com"));
  else if (name == "Button: Close")
    Scene::Destroy(*this);
  else if (name == "Address") {
    m_EditingAddress = true;
    m_AddressEdit.clear();
    m_Address.Flash = 0.15f;
    ShowKeyboard(true, false);
  }
}

void WebBrowserWindow::LayoutKeyboard() {
  const char **rows = m_Symbols ? kSymbols : kLetters;
  constexpr float unit = 84.0f, gap = 8.0f, rowPitch = 74.0f;
  size_t key = 0;
  m_KeyActions.assign(m_Keys.size(), std::string());
  for (int r = 0; r < 5; ++r) {
    std::vector<std::string> actions;
    std::string row = rows[r], word;
    for (size_t i = 0; i <= row.size(); ++i) {
      if (i == row.size() || row[i] == ' ') {
        if (!word.empty())
          actions.push_back(word);
        word.clear();
      } else {
        word += row[i];
      }
    }
    float width = 0.0f;
    for (const auto &a : actions)
      width += KeyWidth(a) * unit + gap;
    float x = -width * 0.5f;
    const float y = (2.0f - (float)r) * rowPitch;
    for (const auto &a : actions) {
      if (key >= m_Keys.size())
        break;
      Element &k = m_Keys[key];
      const float w = KeyWidth(a) * unit;
      k.Center = {x + w * 0.5f + gap * 0.5f, y};
      k.Half = {w * 0.5f, 32.0f};
      RectTransform rt = k.Obj.GetComponent<RectTransform>();
      rt.position() = Vector2(k.Center.x, k.Center.y);
      rt.size() = Vector2(w, 64.0f);
      if (Object text = k.Obj.FindChildWithComponent<Text>())
        text.GetComponent<Text>().text() = KeyLabel(a, m_Shift);
      k.Obj.SetActive(true);
      m_KeyActions[key] = a;
      x += w + gap;
      ++key;
    }
  }
  for (; key < m_Keys.size(); ++key)
    m_Keys[key].Obj.SetActive(false);
}

void WebBrowserWindow::ShowKeyboard(bool show, bool automatic) {
  m_KeyboardShown = show;
  m_KeyboardAuto = show && automatic;
  if (!show)
    m_EditingAddress = false;
  if (m_Keyboard)
    m_Keyboard.SetActive(show);
}

void WebBrowserWindow::PressKey(int index) {
  if (index < 0 || index >= (int)m_KeyActions.size())
    return;
  m_Keys[index].Flash = 0.15f;
  const std::string &a = m_KeyActions[index];
  if (a == "{shift}") {
    m_Shift = !m_Shift;
    LayoutKeyboard();
  } else if (a == "{sym}" || a == "{abc}") {
    m_Symbols = a == "{sym}";
    LayoutKeyboard();
  } else if (a == "{hide}") {
    ShowKeyboard(false, false);
  } else if (a == "{back}") {
    TypeKey(Native::Backspace);
  } else if (a == "{enter}") {
    TypeKey(Native::Enter);
  } else if (a == "{space}") {
    Type(" ");
  } else if (a == "{.com}") {
    Type(".com");
  } else {
    Type(KeyLabel(a, m_Shift));
    if (m_Shift) { // (one capital, as on a phone)
      m_Shift = false;
      LayoutKeyboard();
    }
  }
}

void WebBrowserWindow::Type(const std::string &text) {
  if (m_EditingAddress) {
    m_AddressEdit += text;
    return;
  }
  Native::Get().Text(m_Id, text.c_str());
}

void WebBrowserWindow::TypeKey(int keyCode) {
  if (m_EditingAddress) {
    if (keyCode == Native::Backspace && !m_AddressEdit.empty()) {
      // (a whole UTF-8 character)
      size_t n = m_AddressEdit.size() - 1;
      while (n > 0 && ((unsigned char)m_AddressEdit[n] & 0xC0) == 0x80)
        --n;
      m_AddressEdit.erase(n);
    } else if (keyCode == Native::Enter) {
      const std::string url = AddressToUrl(m_AddressEdit);
      if (!url.empty())
        Load(url);
      ShowKeyboard(false, false);
    }
    return;
  }
  Native::Get().Key(m_Id, keyCode, 0);
}

// ---- windows ----------------------------------------------------------------------------------

void WebBrowserWindow::SpawnWindow(int browserId, const std::string &url) {
  s_AdoptBrowser = browserId;
  s_AdoptUrl = url;
  Object window = Scene::Instantiate(Prefab(kWindowPrefab));
  if (!window) {
    Console::Error("WebBrowser: couldn't make a window (the Web Browser prefab is missing).");
    if (browserId)
      Native::Get().Close(browserId);
    s_AdoptBrowser = 0;
    s_AdoptUrl.clear();
    return;
  }
  // Beside this one, turned a little toward the middle.
  const float width = m_Window && m_Window.HasComponent<Canvas>()
                          ? m_Window.GetComponent<Canvas>().worldSize().get().X / m_Window.GetComponent<Canvas>().pixelsPerUnit()
                          : 0.9f;
  const glm::quat rot = WorldRotation(*this);
  const glm::vec3 pos = V(transform().position().get()) + rot * glm::vec3(width + 0.06f, 0.0f, 0.12f);
  window.transform().position() = V(pos);
  window.transform().rotation() = transform().rotation().get();
}

void WebBrowserWindow::FaceHead() {
  const XRPose head = XR::ToWorld(XR::GetHeadPose());
  if (!head.Valid)
    return;
  const glm::vec3 to = V(head.Position) - V(transform().position().get());
  if (glm::length(glm::vec2(to.x, to.z)) < 0.05f)
    return;
  const float yaw = std::atan2(to.x, to.z);
  transform().rotation() = Vector3(0.0f, yaw, 0.0f);
}

void WebBrowserWindow::Load(const std::string &url) {
  Native::Api &api = Native::Get();
  if (api.Loaded && m_Id)
    api.Load(m_Id, url.c_str());
}

std::string WebBrowserWindow::GetUrl() const {
  char buffer[2048];
  Native::Api &api = Native::Get();
  return api.Loaded && m_Id && api.TextOf(m_Id, 0, buffer, sizeof buffer) >= 0 ? std::string(buffer) : std::string();
}

std::string WebBrowserWindow::GetTitle() const {
  char buffer[1024];
  Native::Api &api = Native::Get();
  return api.Loaded && m_Id && api.TextOf(m_Id, 1, buffer, sizeof buffer) >= 0 ? std::string(buffer) : std::string();
}

// ---- looks ------------------------------------------------------------------------------------

void WebBrowserWindow::UpdateLooks(float ts) {
  auto paint = [&](Element &e, bool hovered) {
    if (!e.Obj)
      return;
    e.Flash = std::max(0.0f, e.Flash - ts);
    const glm::vec4 c = e.Flash > 0.0f ? kPressColor : hovered ? kHoverColor : e.Color;
    e.Obj.GetComponent<Panel>().color() = Vector4(c.r, c.g, c.b, c.a);
  };
  // What the hands point at (for hover colours).
  Hit hovered[2];
  if (XR::IsActive())
    for (int i = 0; i < 2; ++i) {
      const XRPose aim = XR::ToWorld(XR::GetAimPose((XRHand)i));
      if (aim.Valid)
        hovered[i] = RayHit(V(aim.Position), glm::normalize(Q(aim.Rotation) * glm::vec3(0.0f, 0.0f, -1.0f)));
    }
  auto isHovered = [&](Target t, int index) {
    for (const Hit &h : hovered)
      if (h.What == t && h.Index == index)
        return true;
    return false;
  };
  Native::Api &api = Native::Get();
  const int state = api.State(m_Id);
  for (size_t i = 0; i < m_Buttons.size(); ++i) {
    Element &b = m_Buttons[i];
    const bool disabled = (b.Name == "Button: Back" && !(state & Native::CanGoBack)) ||
                          (b.Name == "Button: Forward" && !(state & Native::CanGoForward));
    paint(b, isHovered(Target::Button, (int)i) && !disabled);
    if (b.Name == "Button: Reload")
      if (Object t = b.Obj.FindChildWithComponent<Text>())
        t.GetComponent<Text>().text() = (state & Native::Loading) ? "X" : "R";
    if (Object t = b.Obj.FindChildWithComponent<Text>()) {
      const float a = disabled ? 0.35f : 1.0f;
      t.GetComponent<Text>().color() = Vector4(0.92f, 0.94f, 0.98f, a);
    }
  }
  for (size_t i = 0; i < m_Keys.size(); ++i)
    if (m_Keys[i].Obj.IsActiveSelf())
      paint(m_Keys[i], isHovered(Target::Key, (int)i));
  paint(m_Address, isHovered(Target::Address, -1) || m_EditingAddress);
  paint(m_Handle, isHovered(Target::Handle, -1) || m_Hands[0].Grabbing || m_Hands[1].Grabbing);

  // The address bar: what's being typed, else the page's address.
  if ((m_TextWait -= ts) <= 0.0f || m_EditingAddress) {
    m_TextWait = 0.2f;
    if (m_AddressText) {
      std::string shown = m_EditingAddress ? m_AddressEdit + "|" : GetUrl();
      if (shown.size() > 90)
        shown = "..." + shown.substr(shown.size() - 87);
      m_AddressText.GetComponent<Text>().text() = shown;
    }
  }
}
