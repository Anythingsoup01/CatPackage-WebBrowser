#pragma once

// A web browser as a UI element (Create > UI > Web Browser): tabs, a toolbar and a page (WebView).
// The toolbar is ordinary UI: Buttons whose OnClick calls Back, Forward, Reload and Close here,
// and an Input Text (the address) whose OnSubmit calls Navigate with its text. Tabs sit in a strip
// ("Tabs") with a + (New Tab) after them; each tab is a page of its own, the view showing the
// chosen one. An on-screen keyboard (WebKeyboard) can be added for when there's no keyboard to
// hand (the XR Browser addon has one, and a Keys button: ToggleKeyboard). Put it in any canvas:
// with the mouse in a screen canvas, with a laser or fingertips on a world canvas.
//
// Its parts are laid out from its own size: the tab strip where TabPosition says, the toolbar's
// buttons that are switched on (the address takes what's left of the row), the page in the rest.
// The layout shows while editing too.
//
// Links that open a new window, and sign-in popups, open as tabs (as windows of their own when
// tabs are off: WindowPrefab, this element's prefab unless set, placed beside this one).

#include <CatScriptCore/ScriptInclude.h>

#include <string>
#include <vector>

using namespace CatEngine;

class WebView;

class WebBrowser : public Object {
public:
  // Its default page: where its pages open (new tabs too) unless the page (its WebView) has a Url
  // of its own ("": Settings > WebBrowser > Home Page).
  std::string Url;
  // Off: for show. Its page (every tab's) follows this, overriding the page's own Interactable;
  // the toolbar, tabs and keyboard leave the pointer and keys alone, and it goes back to its start
  // page (when turned off while running) and stays there.
  bool Interactable = true;
  bool Scrollable = true; // the wheel scrolls its page

  // Where the tabs go: none (one page; the address takes the +'s room), above the toolbar, along
  // the bottom, or down the left or right side. (0-4: TabStrip)
  int32_t TabPosition = 1;
  CE_FIELD(TabPosition, Editor::Options("None|Above|Below|Left|Right"), Editor::Header("Layout"));
  int32_t MaxTabs = 12; // (fewer when the strip is full)
  // The toolbar's parts (off: hidden, the address taking their room; all off: no toolbar).
  bool ShowBack = true;
  bool ShowForward = true;
  bool ShowReload = true;
  bool ShowAddress = true;
  bool ShowNewTab = true; // the + after the tabs
  bool ShowClose = true;
  bool ShowKeyboardButton = true; // (when it has one: the XR Browser's Keys)

  bool KeyboardWhenTyping = false; // the on-screen keyboard comes up when a page wants typing
  CE_FIELD(KeyboardWhenTyping, Editor::Header("Windows and keyboard"));
  Prefab WindowPrefab;             // what a new window is (none: the Web Browser element)
  Vector3 WindowOffset{1.0f, 0.0f, 0.12f}; // where a new window goes beside a world window (metres, its own axes)

  void OnStart();
  void OnUpdate(float ts);
  void OnEditorUpdate(float ts);
  void OnDestroy();

  // ---- For other scripts ----
  WebView *GetView() const;
  // The user is using it: the pointer over its page, a tab or a button, a button held, or typing
  // into the page or the address.
  bool IsInteracting() const;
  void Load(const std::string &url);
  std::string GetDefaultUrl() const; // (Url, else the home page: what new tabs open)
  std::string GetStartUrl() const;   // (the page's own Url, else the default)

  // ---- The toolbar (what its buttons and address call) ----
  void Back();
  void Forward();
  void Reload();          // (stops a page that's loading)
  void NewTab();          // a tab at the home page (a window when tabs are off)
  void Close();           // closes its window
  void ToggleKeyboard();  // the on-screen keyboard, when it has one
  void Navigate(const std::string &address); // an address, or words to search for
  // (by name: back, forward, reload, new, close, keyboard, address)
  void Press(const std::string &action);
  // From a tab's button: "tab" (choose it) or "close tab" (its x).
  void PressTab(const std::string &action, uint64_t control);

  // ---- Tabs ----
  size_t GetTabCount() const { return m_TabBrowsers.size(); }
  size_t GetActiveTab() const { return m_Active; }
  void SelectTab(size_t index);
  void CloseTab(size_t index); // (the last one closes the window)
  bool CanAddTab() const;

  void ShowKeyboard(bool show);
  bool IsKeyboardShown() const { return m_KeyboardShown; }
  // From the on-screen keyboard: into the address being typed, else the page.
  void TypeText(const std::string &utf8);
  void TypeKey(int32_t windowsKeyCode);
  // The window it's in: the object to move, and to destroy on close (this element in a screen
  // canvas; its world-space canvas when it's alone on one; the whole window object for a world
  // one made of several canvases, like the XR Browser).
  Object GetWindow() const;
  void OpenWindow(const std::string &url); // a new window beside this one

  // Places the strip, the toolbar's parts and the page from its size and switches (by itself when
  // a switch, its size or the tab count changes; while editing too).
  void Layout();

  // (the Web Browser element's prefab, and a tab's: their handles)
  static constexpr uint64_t kElementPrefab = 7340591236548021001ull;
  static constexpr uint64_t kTabPrefab = 7340591236548021011ull;

private:
  uint64_t m_View = 0, m_Keyboard = 0, m_Address = 0; // (the address: an Input Text)
  std::vector<int32_t> m_TabBrowsers; // each tab's page (WebView::CreateBrowser)
  std::vector<uint64_t> m_TabButtons; // and its button in the strip
  size_t m_Active = 0;
  bool m_KeyboardShown = false, m_KeyboardAuto = false;
  bool m_WasTyping = false, m_WasEditingAddress = false, m_WasInteractable = true;
  float m_TextWait = 0.0f;
  uint64_t m_LayoutKey = 0; // (what it was last laid out for)
  size_t m_Capacity = 1;    // (the tabs the strip has room for)

  void Spawn(int32_t browserId, const std::string &url);
  bool EditingAddress() const;
  void UpdateToolbar();
  void UpdateTabs();
  size_t AddTab(int32_t browserId); // (its index)
  size_t TabCapacity() const;
  Object ToolbarButton(const char *name) const;
  Object Strip() const;
  uint64_t LayoutKey() const;
};
