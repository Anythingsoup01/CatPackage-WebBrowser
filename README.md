# Web Browser (CatEngine package)

Web pages as a UI element: Chromium, through the Chromium Embedded Framework (CEF), drawn at
full resolution into a panel, with a toolbar, an address bar and an on-screen keyboard.

**Create > UI > Web Browser** puts one in a canvas. It's an ordinary UI element: it takes the
UI's pointer, so it works wherever the UI does. The scene needs an Event System.

- **On screen**: the mouse clicks, drags (select text, sliders, maps) and scrolls; once the page
  is clicked the computer's keyboard types into it (Ctrl+A / C / X / V / Z too).
- **In XR**: the optional **XR Browser** addon (a package of its own, offered on this package's
  page and OpenXR's in the Package Manager; it requires both) puts it in a window of its own,
  used with fingertips and lasers. This package knows nothing of XR and needs nothing else.

The toolbar: back, forward, reload (stop while loading), the address (click it and type: no dot
or a space and it's a Google search), **Keys** (the on-screen keyboard), **+** (a new window),
**X**. Links that open a new window, and sign-in popups, get windows of their own beside the one
that opened them; a page that closes itself closes its window.

## Pieces (scripts)

- `WebView`, on a Panel: the page. Usable alone (a page inside a game's own UI): `Load`, `Back`,
  `Forward`, `Reload`, `GetUrl`, `GetTitle`, `Type`, `PressKey`, `Scroll`; fields `Url`,
  `PageWidth` / `PageHeight` (the texture's pixels), `Zoom` (1.25: 1280 pixels lay out as 1024
  CSS pixels), `Muted`, `UseComputerKeyboard`.
- `WebBrowser`, the element's root: the toolbar, new windows (`WindowPrefab`: what a new window
  is; this element's prefab unless set), the keyboard (`KeyboardWhenTyping`: brings it up when a
  page wants typing).
- `WebKeyboard`: the on-screen keyboard; `WebBrowserControl`: a button or key.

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
starts its other processes from (`cat_web_helper.cc`). The first time a page opens they're built
with g++ into `~/.cache/CatEngine/WebBrowser/<hash>/` (again when they or the settings change)
and loaded once: CEF can only be started once a process. Pages render off-screen into a
`DynamicTexture`. `Tools/make_prefab.py` generates this package's prefab; the XR Browser's generator builds from it.

## Not yet

- Built games: the bridge is built from the package's sources, which games don't ship yet.
- Audio plays through Chromium directly (not the engine's mixer).
