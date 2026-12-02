#include "WebBrowserControl.h"

#include "WebBrowser.h"
#include "WebKeyboard.h"

#include <algorithm>

void WebBrowserControl::OnStart() {
  if (HasComponent<Panel>())
    m_Color = GetComponent<Panel>().color();
}

void WebBrowserControl::OnUpdate(float ts) {
  m_Flash = std::max(0.0f, m_Flash - ts);
  if (!HasComponent<Panel>())
    return;
  Vector4 c = m_Color;
  if (m_Flash > 0.0f)
    c = Vector4(0.38f, 0.55f, 0.85f, 1.0f);
  else if ((m_Hovered && Enabled) || m_Highlighted)
    c = Vector4(std::min(c.X + 0.08f, 1.0f), std::min(c.Y + 0.09f, 1.0f), std::min(c.Z + 0.11f, 1.0f), c.A);
  GetComponent<Panel>().color() = c;
  if (Object label = FindChildWithComponent<Text>()) {
    Vector4 t = label.GetComponent<Text>().color();
    t.A = Enabled ? 1.0f : 0.35f;
    label.GetComponent<Text>().color() = t;
  }
}

void WebBrowserControl::OnPointerDown(int32_t button) {
  if (button != 0 || !Enabled)
    return;
  WebBrowser *browser = GetScriptInParent<WebBrowser>();
  if (browser && !browser->Interactable)
    return; // (for show)
  Flash();
  if (Action == "key") {
    if (WebKeyboard *keyboard = GetScriptInParent<WebKeyboard>())
      keyboard->Press(*this);
  } else if (browser && (Action == "tab" || Action == "close tab")) {
    browser->PressTab(Action, (uint64_t)*this); // (which tab: this one, or the one it's the x of)
  } else if (browser) {
    browser->Press(Action);
  }
}

void WebBrowserControl::SetLabel(const std::string &text) {
  if (Object label = FindChildWithComponent<Text>())
    label.GetComponent<Text>().text() = text;
}

std::string WebBrowserControl::GetLabel() const {
  Object label = FindChildWithComponent<Text>();
  return label ? std::string(label.GetComponent<Text>().text()) : std::string();
}
