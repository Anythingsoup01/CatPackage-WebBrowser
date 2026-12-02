#include "XRBrowser.h"

#include "../../WebBrowser/Scripts/WebView.h"

#include <cmath>

using namespace XRDetail;

namespace {

glm::quat EulerOf(const Object &o) { return glm::quat(V(Object(o).transform().rotation().get())); }

bool IsUnder(uint64_t entity, uint64_t root) {
  for (Object o(entity); o; o = o.GetParent())
    if ((uint64_t)o == root)
      return true;
  return false;
}

} // namespace

void XRBrowser::OnStart() {
  if (Object handle = FindChildByName("Handle"))
    m_Handle = (uint64_t)handle;
  if (Object page = FindChildByName("Page"))
    m_Page = (uint64_t)page;
}

void XRBrowser::FaceHead() {
  const XRPose head = XR::ToWorld(XR::GetHeadPose());
  if (!head.Valid)
    return;
  const glm::vec3 to = V(head.Position) - V(transform().position().get());
  if (glm::length(glm::vec2(to.x, to.z)) < 0.05f)
    return;
  transform().rotation() = Vector3(0.0f, std::atan2(to.x, to.z), 0.0f);
}

// The bar's middle in the world (from its canvas: pixels over pixels-per-unit).
glm::vec3 XRBrowser::HandleWorld() const {
  Object handle(m_Handle);
  Object canvas = handle.GetParent();
  if (!canvas || !canvas.HasComponent<Canvas>())
    return V(Object(*this).transform().position().get());
  const Vector2 p = handle.GetComponent<RectTransform>().position();
  const float ppu = canvas.GetComponent<Canvas>().pixelsPerUnit();
  return V(canvas.transform().position().get()) + EulerOf(canvas) * glm::vec3(p.X / ppu, p.Y / ppu, 0.0f);
}

void XRBrowser::OnUpdate(float ts) {
  if (!XR::IsActive())
    return;
  if (!m_Placed) { // (turned toward whoever's looking, when it opens)
    m_Placed = true;
    FaceHead();
  }
  const UIRayHit pointed = UIPointer::GetHit();

  // Moving it by the bar: a hand closing on it, or squeezing while pointing at it.
  if (m_Grabbing >= 0) {
    const XRHand hand = (XRHand)m_Grabbing;
    const XRPose grip = XR::ToWorld(XR::GetHandPose(hand));
    const bool held = XR::IsHandTracked(hand) ? XR::GetPinch(hand) > 0.6f || XR::GetFist(hand) > 0.6f : XR::GetGrip(hand) > 0.4f;
    if (!held || !grip.Valid) {
      m_Grabbing = -1;
    } else {
      transform().position() = V(V(grip.Position) + Q(grip.Rotation) * m_GrabOffset);
      FaceHead();
      return;
    }
  }
  if (m_Handle) {
    const glm::vec3 bar = HandleWorld();
    for (int h = 0; h < 2 && m_Grabbing < 0; ++h) {
      const XRHand hand = (XRHand)h;
      const XRPose grip = XR::ToWorld(XR::GetHandPose(hand));
      if (!grip.Valid || Get().Hands[h].Holding)
        continue;
      const bool tracked = XR::IsHandTracked(hand);
      const bool closing = tracked ? XR::PinchStarted(hand, XRFinger::Index) || XR::GestureStarted(hand, XRGesture::Fist)
                                   : XR::WasPressed(hand, XRButton::Grip);
      const bool near = glm::length(V(grip.Position) - bar) < GrabReach;
      const bool pointing = pointed.Hit && pointed.Entity == m_Handle;
      if (closing && (near || pointing)) {
        m_Grabbing = h;
        m_GrabOffset = glm::inverse(Q(grip.Rotation)) * (V(transform().position().get()) - V(grip.Position));
        XR::Vibrate(hand, 0.3f, 0.03f);
      }
    }
  }

  // Scrolling: a thumbstick while pointing at the page.
  if (m_Page && pointed.Hit && IsUnder(pointed.Entity, m_Page)) {
    const float stick = XR::GetThumbstick(XRHand::Left).Y + XR::GetThumbstick(XRHand::Right).Y;
    if (std::fabs(stick) > 0.15f) {
      m_ScrollRest += stick * ScrollSpeed * ts;
      if (const int dy = (int)m_ScrollRest; dy != 0) {
        if (WebView *view = Object(m_Page).GetScript<WebView>())
          view->Scroll(0.0f, (float)dy);
        m_ScrollRest -= (float)dy;
      }
    }
  }
}
