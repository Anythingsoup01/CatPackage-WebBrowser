#pragma once

// A web browser window in the world (the "Web Browser" prefab's root). Chromium draws the page;
// you use it with your hands or controllers:
//   - touch the page with a fingertip (or a controller's tip) to click; keep touching and move
//     to drag (select text, drag sliders and scrollbars, pan maps);
//   - or point at it and pull the trigger (pinch, with tracked hands): the same, from afar;
//   - push a thumbstick up or down while pointing at the page to scroll;
//   - grab the bar under the window (grip, or a pinch on it) to move the window.
// The toolbar: back, forward, reload, the address (touch it to type one), the keyboard, a new
// window, close. The keyboard comes up by itself when a page wants typing. Links that open a
// new window (and sign-in popups) get windows of their own, beside this one.
//
// Settings > WebBrowser: where CEF is, the home page, and whether sign-ins (a Google account...)
// are kept between runs.

#include <CatScriptCore/ScriptInclude.h>

#include "../../OpenXR/Scripts/XR.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <string>
#include <vector>

using namespace CatEngine;

class WebBrowserWindow : public Object {
public:
  std::string Url;            // the page it opens ("": Settings > WebBrowser > Home Page)
  int32_t PageWidth = 1280;   // the page's pixels (the texture's size)
  int32_t PageHeight = 720;
  float Zoom = 1.25f;         // page zoom: 1280 pixels at 1.25 lay out as 1024 CSS pixels
  bool Muted = false;

  void OnStart();
  void OnUpdate(float ts);
  void OnDestroy();

  // For other scripts.
  void Load(const std::string &url);
  int GetBrowserId() const { return m_Id; }
  std::string GetUrl() const;
  std::string GetTitle() const;

  // (one window per prefab instance; the prefab's asset handle, from Tools/make_prefab.py)
  static constexpr uint64_t kWindowPrefab = 7340591236548021001ull;

private:
  struct Element {
    Object Obj;
    std::string Name;
    glm::vec2 Center{0.0f}, Half{0.0f}; // canvas pixels
    float Flash = 0.0f;                 // the press highlight (seconds left)
    glm::vec4 Color{1.0f};
  };
  enum class Target { None, Page, Button, Address, Key, Handle };
  struct Hit {
    Target What = Target::None;
    int Index = -1;          // the button or key
    glm::ivec2 Pixel{0};     // on the page
    glm::vec3 Point{0.0f};   // world
    float Distance = 1e9f;   // along the ray
    float Depth = 0.0f;      // a fingertip's distance in front of the surface (meters)
  };
  struct HandState {
    bool Poking = false;     // a fingertip is pressing something
    bool RayDown = false;    // the trigger is pressing something
    Target Pressed = Target::None;
    int PressedIndex = -1;
    bool Grabbing = false;   // moving the window by its bar
    glm::vec3 GrabOffset{0.0f};
    float ScrollRest = 0.0f;
    glm::ivec2 LastPixel{-1};
  };

  int m_Id = 0;
  DynamicTexture m_Texture;
  std::vector<uint8_t> m_Pixels, m_Flipped;
  bool m_Failed = false;

  Object m_Window, m_Keyboard, m_AddressText;
  Element m_Page, m_Address, m_Handle;
  std::vector<Element> m_Buttons;
  std::vector<Element> m_Keys;
  std::vector<std::string> m_KeyActions; // (what each laid-out key does)
  HandState m_Hands[2];

  bool m_KeyboardShown = false, m_KeyboardAuto = false;
  bool m_Shift = false, m_Symbols = false;
  bool m_EditingAddress = false;
  std::string m_AddressEdit;
  int m_LastState = 0;
  float m_TextWait = 0.0f;
  bool m_Grabbed = false; // (a new window waits to be placed until it's shown once)

  void Collect();
  void StartBrowser();
  void UpdatePage();
  void UpdateHand(XRHand hand, float ts);
  void UpdateLooks(float ts);
  void LayoutKeyboard();
  void ShowKeyboard(bool show, bool automatic);
  void PressButton(const std::string &name);
  void PressKey(int index);
  void Type(const std::string &text);
  void TypeKey(int keyCode);
  void SpawnWindow(int browserId, const std::string &url);
  void FaceHead();

  Hit RayHit(const glm::vec3 &origin, const glm::vec3 &dir) const;
  Hit PointHit(const glm::vec3 &tip) const;
  bool CanvasLocal(const Object &canvas, const glm::vec3 &world, glm::vec2 &pixel, float &depth) const;
  Hit ElementsAt(const Object &canvas, const glm::vec2 &pixel) const;
};
