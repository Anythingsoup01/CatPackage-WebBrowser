#pragma once

// An on-screen keyboard for the Web Browser element: for when there's no keyboard to hand (a
// headset). Its keys (children with a WebBrowserControl, Action "key") are laid out from the
// layouts below; it types into the browser that showed it. Shift gives one capital; ?123 the
// symbols.

#include <CatScriptCore/ScriptInclude.h>

#include <string>
#include <vector>

using namespace CatEngine;

class WebBrowser;
class WebBrowserControl;

class WebKeyboard : public Object {
public:
  void OnStart();

  void Press(const WebBrowserControl &key);
  void SetTarget(uint64_t browser) { m_Target = browser; } // (the WebBrowser it types into)

private:
  struct Key {
    uint64_t Id = 0;
    std::string Action; // what it types, or {shift} {sym} {abc} {back} {enter} {space} {hide} {.com}
  };
  std::vector<Key> m_Keys;
  uint64_t m_Target = 0;
  bool m_Shift = false, m_Symbols = false;

  void Layout();
  WebBrowser *Target() const;
};
