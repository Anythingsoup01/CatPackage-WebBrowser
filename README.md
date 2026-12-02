# Web Browser (CatEngine package)

Web pages in the world, for XR: Chromium, through the Chromium Embedded Framework (CEF), drawn
at full resolution onto a window you use with your hands or controllers.

Add **Create > XR > Web Browser** to a scene that has the OpenXR package's XR Rig, and play.

## Using it

| | |
|---|---|
| Touch the page with a fingertip (or a controller's tip) | click |
| Keep touching and move | drag: select text, sliders, scrollbars, maps |
| Point and pull the trigger (pinch, with tracked hands) | click / drag from afar |
| Thumbstick up / down while pointing at the page | scroll |
| Grab the bar under the window (grip, or pinch it) | move the window |

The toolbar: back, forward, reload (stop while loading), the address (touch it to type one: no
dot or a space and it's a Google search), **Keys** (the keyboard), **+** (a new window), **X**.

The keyboard comes up by itself when a page wants typing and goes when it doesn't. Shift gives
one capital; **?123** has the symbols.

Links that open a new window, and sign-in popups, get windows of their own beside the one that
opened them. A page that closes itself (`window.close()`, a finished sign-in) closes its window.

## Settings (Settings > WebBrowser)

- **Home Page**: what a new window opens.
- **Keep Sign-Ins**: off, every run is a private session. On, cookies and sign-ins (a Google
  account...) are kept in `~/.local/share/CatEngine/<game>/WebBrowser`. Takes effect the next
  time the editor or game starts. Google may refuse to sign in from browsers it takes for
  embedded ones.
- **CEF Directory** / **CEF Include Directory**: where `libcef.so` (with its resources) and CEF's
  headers are. By default the Arch `cef` package's `/usr/lib/cef` and `/usr/include/cef`.

## How it works

`Native/` holds a small C bridge to CEF (`cat_web_host.cc`) and the helper program Chromium
starts its other processes from (`cat_web_helper.cc`). The first time a window opens they're
built with g++ into `~/.cache/CatEngine/WebBrowser/<hash>/` (rebuilt when they or the settings
change) and loaded once: CEF can only be started once a process.

Pages render off-screen into a `DynamicTexture` (Script API 7) on the window's Page panel. The
window script (`Scripts/WebBrowserWindow`) does its own hit-testing of fingertips and rays
against the window and keyboard canvases. `Tools/make_prefab.py` regenerates the prefab.

For scripts: `WebBrowserWindow::Load(url)`, `GetUrl()`, `GetTitle()`; the fields `Url`,
`PageWidth` / `PageHeight` (the texture's pixels), `Zoom` (1.25: 1280 pixels lay out as 1024 CSS
pixels), `Muted`.

## Not yet

- Built games: the bridge is built from the package's sources, which games don't ship yet.
- Audio plays through Chromium directly (not the engine's mixer).
- Text editing beyond typing, Backspace and Enter (arrows, selection keys) on the keyboard.
