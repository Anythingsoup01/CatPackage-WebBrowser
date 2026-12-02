#include "WebKeyboard.h"

#include "WebBrowser.h"
#include "WebBrowserControl.h"

#include <algorithm>

namespace {

// A row a line, keys split by spaces. Words in braces act; anything else types itself.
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

float KeyWidth(const std::string &a) {
  if (a == "{space}")
    return 4.6f;
  if (a == "{back}" || a == "{enter}" || a == "{shift}" || a == "{sym}" || a == "{abc}")
    return 1.6f;
  if (a == "{.com}" || a == "{hide}")
    return 1.3f;
  return 1.0f;
}

std::string KeyLabel(const std::string &a, bool shift) {
  if (a == "{back}") return "Del";
  if (a == "{enter}") return "Enter";
  if (a == "{shift}") return shift ? "SHIFT" : "Shift";
  if (a == "{sym}") return "?123";
  if (a == "{abc}") return "ABC";
  if (a == "{space}") return "";
  if (a == "{hide}") return "Hide";
  if (a == "{.com}") return ".com";
  if (shift && a.size() == 1 && a[0] >= 'a' && a[0] <= 'z')
    return std::string(1, (char)(a[0] - 32));
  return a;
}

} // namespace

void WebKeyboard::OnStart() {
  m_Keys.clear();
  for (size_t i = 0; i < GetChildCount(); ++i)
    if (Object c = GetChild(i); c.GetScript<WebBrowserControl>() && c.GetScript<WebBrowserControl>()->Action == "key")
      m_Keys.push_back({(uint64_t)c, {}});
  Layout();
}

void WebKeyboard::Layout() {
  const char **rows = m_Symbols ? kSymbols : kLetters;
  constexpr float unit = 84.0f, gap = 8.0f, rowPitch = 74.0f, keyHeight = 64.0f;
  size_t k = 0;
  for (int r = 0; r < 5; ++r) {
    std::vector<std::string> actions;
    std::string row = rows[r], word;
    for (size_t i = 0; i <= row.size(); ++i)
      if (i == row.size() || row[i] == ' ') {
        if (!word.empty())
          actions.push_back(word);
        word.clear();
      } else {
        word += row[i];
      }
    float width = 0.0f;
    for (const auto &a : actions)
      width += KeyWidth(a) * unit + gap;
    float x = -width * 0.5f;
    const float y = (2.0f - (float)r) * rowPitch;
    for (const auto &a : actions) {
      if (k >= m_Keys.size())
        break;
      Object key(m_Keys[k].Id);
      const float w = KeyWidth(a) * unit;
      RectTransform rt = key.GetComponent<RectTransform>();
      rt.position() = Vector2(x + w * 0.5f + gap * 0.5f, y);
      rt.size() = Vector2(w, keyHeight);
      key.GetScript<WebBrowserControl>()->SetLabel(KeyLabel(a, m_Shift));
      key.SetActive(true);
      m_Keys[k++].Action = a;
      x += w + gap;
    }
  }
  for (; k < m_Keys.size(); ++k) {
    Object(m_Keys[k].Id).SetActive(false);
    m_Keys[k].Action.clear();
  }
}

WebBrowser *WebKeyboard::Target() const { return m_Target ? Object(m_Target).GetScript<WebBrowser>() : nullptr; }

void WebKeyboard::Press(const WebBrowserControl &control) {
  const uint64_t id = (uint64_t)control;
  auto it = std::find_if(m_Keys.begin(), m_Keys.end(), [&](const Key &k) { return k.Id == id; });
  if (it == m_Keys.end())
    return;
  const std::string a = it->Action;
  WebBrowser *target = Target();
  if (a == "{shift}") {
    m_Shift = !m_Shift;
    Layout();
  } else if (a == "{sym}" || a == "{abc}") {
    m_Symbols = a == "{sym}";
    Layout();
  } else if (a == "{hide}") {
    if (target)
      target->ShowKeyboard(false);
    else
      SetActive(false);
  } else if (!target) {
    return;
  } else if (a == "{back}") {
    target->TypeKey(8);
  } else if (a == "{enter}") {
    target->TypeKey(13);
  } else if (a == "{space}") {
    target->TypeText(" ");
  } else if (a == "{.com}") {
    target->TypeText(".com");
  } else {
    target->TypeText(KeyLabel(a, m_Shift));
    if (m_Shift) { // (one capital, as on a phone)
      m_Shift = false;
      Layout();
    }
  }
}
