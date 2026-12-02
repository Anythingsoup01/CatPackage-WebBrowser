#pragma once

// A web page as a UI element: put it on a Panel (the "Page" of the Web Browser element, or a
// panel of your own). Chromium draws the page into the panel's texture at full resolution; the
// UI's pointer uses it like a mouse: the mouse in a screen canvas, a laser or a fingertip on a
// world canvas (the OpenXR package's XRUIPointer). Click, drag (select text, sliders, maps),
// scroll with the wheel; once clicked, the computer's keyboard types into it.
//
// Plain helpers for scripts: Load, Back / Forward / Reload, GetUrl / GetTitle, Type / PressKey
// (an on-screen keyboard), Scroll; IsInteracting (the user is using it: leave the mouse and keys
// to it), GetCursor (a link or text under the pointer).
//
// Interactable off: a page for show. It keeps running and drawing, but the pointer and keyboard
// pass it by (scripts can still Load, Scroll, Type...). Scrollable off: the wheel leaves it alone.

#include <CatScriptCore/ScriptInclude.h>

#include <string>
#include <unordered_map>
#include <vector>

using namespace CatEngine;

class WebView : public Object {
public:
  std::string Url;          // the page it opens ("": its WebBrowser's Url, else Settings > WebBrowser > Home Page)
  int32_t PageWidth = 1280; // the page's pixels (its texture's size)
  int32_t PageHeight = 720;
  float Zoom = 1.25f;       // page zoom: 1280 pixels at 1.25 lay out as 1024 CSS pixels
  bool Muted = false;
  bool UseComputerKeyboard = true; // typing goes to it once it's clicked
  bool Interactable = true; // the pointer and keyboard use it (off: for show)
  bool Scrollable = true;   // the wheel scrolls it (a script's Scroll still does when off)
  bool ShowCursor = true;   // the cursor becomes a hand over links, a text cursor over text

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

  // ---- Several pages on one view (a browser's tabs) ----
  // A new page at `url`, open but not shown (its id: 0 if it couldn't open). Same size as this one.
  int32_t CreateBrowser(const std::string &url);
  // Shows that page instead (the one shown keeps running, its last picture kept for when it's
  // shown again). Closing pages is up to the caller: this one closes only the one it shows when it
  // goes.
  void ShowBrowser(int32_t browserId);
  void ForgetBrowser(int32_t browserId) { m_Frames.erase(browserId); } // (a page closed elsewhere)
  // The page's pixels, changed while running (the panel it's on was resized).
  void SetPageSize(int32_t width, int32_t height);

  // ---- Whether the user is using it (for scripts that share the mouse or keys with it) ----
  bool IsHovered() const { return Interactable && m_Hovered; } // the pointer is over it
  bool IsPressed() const { return Interactable && m_Buttons != 0; } // a button held on it (a drag)
  // Over it, pressed on it, or typing into it (it has the keyboard): what's under the pointer or
  // the keys being typed belong to the page right now.
  bool IsInteracting() const { return IsHovered() || IsPressed() || (Interactable && HasFocus()); }

  // ---- What's under the pointer (what a browser's cursor shows) ----
  enum class Cursor : int32_t { Arrow = 0, Hand = 1, Text = 2 };
  // Hand: a link or something else that can be clicked; Text: text that can be selected or typed
  // into. Arrow when the pointer isn't over it.
  Cursor GetCursor() const;
  bool IsOverLink() const { return GetCursor() == Cursor::Hand; }
  bool IsOverText() const { return GetCursor() == Cursor::Text; }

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
  std::unordered_map<int32_t, std::vector<uint8_t>> m_Frames; // (pages not shown: their last picture)
  bool m_Failed = false, m_Closed = false;
  bool m_Hovered = false;
  int32_t m_Buttons = 0;  // held: 1 left, 2 middle, 4 right (CEF's order)
  int32_t m_LastX = -1, m_LastY = -1;
  float m_Time = 0.0f, m_LastDownTime = -10.0f;
  int32_t m_DownX = 0, m_DownY = 0, m_Clicks = 1;

  bool PointerPixel(int32_t &x, int32_t &y) const;
  void LetGo(); // (Interactable turned off: buttons up, pointer out, keyboard away)
  void TypeFromComputer();

  static inline uint64_t s_Focused = 0;
  static inline int32_t s_AdoptId = 0;
  static inline std::string s_AdoptUrl;
};
