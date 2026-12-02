#pragma once

// The XR Browser's window (the "XR Browser" prefab's root): the Web Browser element on a world
// canvas, used with your hands through the OpenXR package's XRUIPointer (touch to click, keep
// touching to drag; point and pull the trigger from afar). This adds what a window in a room
// needs: it turns to face you when it opens, a thumbstick scrolls the page you point at, and the
// bar under it moves it (grab it, or point at it and squeeze).

#include <CatScriptCore/ScriptInclude.h>

#include "../../OpenXR/Scripts/XR.h"

using namespace CatEngine;

class WebView;

class XRBrowser : public Object {
public:
  float ScrollSpeed = 1400.0f; // page pixels a second, the stick pushed all the way
  float GrabReach = 0.08f;     // a hand this close to the bar grabs it (metres)

  void OnStart();
  void OnUpdate(float ts);

private:
  uint64_t m_Handle = 0, m_Page = 0;
  bool m_Placed = false;
  int m_Grabbing = -1; // the hand moving it
  glm::vec3 m_GrabOffset{0.0f};
  float m_ScrollRest = 0.0f;

  void FaceHead();
  glm::vec3 HandleWorld() const;
};
