#pragma once

// A button of the Web Browser element (a toolbar button, the address bar, a key of the
// keyboard): lights up under the pointer and tells the browser or keyboard above it when it's
// pressed. Action: back, forward, reload, address, keyboard, new, close; "tab" for a tab (and
// "close tab" for its x); "key" for keyboard keys.

#include <CatScriptCore/ScriptInclude.h>

#include <string>

using namespace CatEngine;

class WebBrowserControl : public Object {
public:
  std::string Action;
  bool Enabled = true;

  void OnStart();
  void OnUpdate(float ts);
  void OnPointerEnter() { m_Hovered = true; }
  void OnPointerExit() { m_Hovered = false; }
  bool IsHovered() const { return m_Hovered && Enabled; }
  void OnPointerDown(int32_t button);

  void Flash() { m_Flash = 0.15f; }
  void SetHighlighted(bool on) { m_Highlighted = on; } // (shown as hovered: the address being typed in)
  void SetLabel(const std::string &text);
  std::string GetLabel() const;

private:
  bool m_Hovered = false, m_Highlighted = false;
  float m_Flash = 0.0f;
  Vector4 m_Color{0.22f, 0.25f, 0.31f, 1.0f};
};
