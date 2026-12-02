# XR Browser (an addon to the OpenXR and Web Browser packages)

The Web Browser package's browser in a window of its own, for XR. It joins the two without
either knowing of the other. The Package Manager lists it under both; installing it installs
whichever of them the project doesn't have yet.

**Create > XR > Web Browser** places one; the scene needs the OpenXR package's XR Rig (its
XRUIPointer does the touching and pointing) and an Event System.

- Touch the page with a fingertip (or a controller's tip) to click; keep touching and move to
  drag. Or point and pull the trigger (pinch, with tracked hands).
- A thumbstick scrolls the page you point at.
- Grab the bar under the window (a fist, a pinch or the grip near it; or point at it and
  squeeze) to move it. It turns to face you.
- The keyboard comes up when a page wants typing; **Keys** brings it up any time.
- Links that open a new window, and sign-in popups, open in windows beside it.

Its prefab is generated with the Web Browser element's (`Tools/make_prefabs.py` in the
WebBrowser repository, where this addon lives in `Addons/XRBrowser`).
