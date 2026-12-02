#pragma once

// A web page as a UI element: put it on a Panel (the "Page" of the Web Browser element, or a
// panel of your own). Chromium draws the page into the panel's texture at full resolution; the
// UI's pointer uses it like a mouse: the mouse in a screen canvas, a laser or a fingertip on a
// world canvas (the OpenXR package's XRUIPointer). Click, drag (select text, sliders, maps),
// scroll with the wheel; once clicked, the computer's keyboard types into it.
//
// Plain helpers for scripts: Load, Back / Forward / Reload, GetUrl / GetTitle, Type / PressKey
// (an on-screen keyboard), Scroll.

#include <CatScriptCore/ScriptInclude.h>

#include <string>
#include <vector>

using namespace CatEngine;

class WebView : public Object {
public:
  std::string Url;          // the page it opens ("": Settings > WebBrowser > Home Page)
  int32_t PageWidth = 1280; // the page's pixels (its texture's size)
  int32_t PageHeight = 720;
  float Zoom = 1.25f;       // page zoom: 1280 pixels at 1.25 lay out as 1024 CSS pixels
  bool Muted = false;
  bool UseComputerKeyboard = true; // typing goes to it once it's clicked

  void OnStart();
  void OnUpdate(float ts);
  void OnDestroy();
  void OnPointerEnter();
  void OnPointerExit();
  void OnPointerDown(int32_t button);
  void OnPointerUp(int32_t button);
  void OnScroll(float dx, float dy);

  // ---- For other scripts ----
  bool IsReady() const { return m_Id != 0; }
  bool IsClosed() const { return m_Closed; } // the page closed itself (window.close(), a finished sign-in)
  void Load(const std::string &url);
  void Back();
  void Forward();
  void Reload(); // (stops it while it's loading)
  std::string GetUrl() const;
  std::string GetTitle() const;
  bool IsLoading() const;
  bool CanGoBack() const;
  bool CanGoForward() const;
  bool WantsTyping() const; // a text field on the page has the focus
  void Type(const std::string &utf8);
  void PressKey(int32_t windowsKeyCode, int32_t modifiers = 0); // 1 Shift, 2 Ctrl, 4 Alt
  void Scroll(float dx, float dy); // pixels, where the pointer is (else the middle)
  void Focus();
  void Unfocus(); // (the computer's keyboard goes elsewhere: the address bar)
  bool HasFocus() const;
  int32_t GetBrowserId() const { return m_Id; }

  // The view the computer's keyboard types into (0: none).
  static uint64_t GetFocused() { return s_Focused; }
  // The next WebView to start takes this browser (a page's new window) instead of opening one.
  static void AdoptNext(int32_t browserId, const std::string &url) {
    s_AdoptId = browserId;
    s_AdoptUrl = url;
  }

private:
  int32_t m_Id = 0;
  DynamicTexture m_Texture;
  std::vector<uint8_t> m_Pixels, m_Flipped;
  bool m_Failed = false, m_Closed = false;
  bool m_Hovered = false;
  int32_t m_Buttons = 0;  // held: 1 left, 2 middle, 4 right (CEF's order)
  int32_t m_LastX = -1, m_LastY = -1;
  float m_Time = 0.0f, m_LastDownTime = -10.0f;
  int32_t m_DownX = 0, m_DownY = 0, m_Clicks = 1;

  bool PointerPixel(int32_t &x, int32_t &y) const;
  void TypeFromComputer();

  static inline uint64_t s_Focused = 0;
  static inline int32_t s_AdoptId = 0;
  static inline std::string s_AdoptUrl;
};
