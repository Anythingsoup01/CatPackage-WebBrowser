#pragma once

// A web browser as a UI element (Create > UI > Web Browser): a toolbar (back, forward, reload,
// the address, the keyboard, a new window, close) over a page (WebView), with an on-screen
// keyboard (WebKeyboard) for when there's no keyboard to hand. Put it in any canvas: with the
// mouse in a screen canvas, with a laser or fingertips on a world canvas (the XR Browser addon
// to the OpenXR package is this in a window of its own).
//
// Links that open a new window, and sign-in popups, get windows of their own: WindowPrefab
// (this element's prefab unless set), placed beside this one.

#include <CatScriptCore/ScriptInclude.h>

#include <string>

using namespace CatEngine;

class WebView;

class WebBrowser : public Object {
public:
  bool KeyboardWhenTyping = false; // the on-screen keyboard comes up when a page wants typing
  Prefab WindowPrefab;             // what a new window is (none: the Web Browser element)
  Vector3 WindowOffset{1.0f, 0.0f, 0.12f}; // where a new window goes beside a world window (metres, its own axes)

  void OnStart();
  void OnUpdate(float ts);
  void OnDestroy();

  // ---- For other scripts ----
  WebView *GetView() const;
  void Load(const std::string &url);
  void Press(const std::string &action); // a toolbar action: back, forward, reload, address, keyboard, new, close
  void ShowKeyboard(bool show);
  bool IsKeyboardShown() const { return m_KeyboardShown; }
  // From the on-screen keyboard: into the address being typed, else the page.
  void TypeText(const std::string &utf8);
  void TypeKey(int32_t windowsKeyCode);
  // The window it's in: the object to move, and to destroy on close (this element in a screen
  // canvas; the whole window object for a world one).
  Object GetWindow() const;
  void OpenWindow(const std::string &url); // a new window beside this one

  // (the Web Browser element's prefab: Tools/make_prefabs.py)
  static constexpr uint64_t kElementPrefab = 7340591236548021001ull;

private:
  uint64_t m_View = 0, m_Keyboard = 0, m_AddressText = 0;
  bool m_KeyboardShown = false, m_KeyboardAuto = false;
  bool m_EditingAddress = false;
  std::string m_AddressEdit;
  bool m_WasTyping = false;
  float m_TextWait = 0.0f;

  void Spawn(int32_t browserId, const std::string &url);
  void EditAddress(bool on);
  void UpdateToolbar();
};
