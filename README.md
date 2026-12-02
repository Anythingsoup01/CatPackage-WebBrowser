# Web Browser (CatEngine package)

Web pages as a UI element: Chromium, through the Chromium Embedded Framework (CEF), drawn at
full resolution into a panel, with a toolbar and an address bar.

**Create > UI > Web Browser** makes one standing in the world: a world-space canvas of its own
(0.91 m wide) holding the browser element ("Browser"). The element is an ordinary UI element: it
takes the UI's pointer, so it works wherever the UI does, and can be moved into any canvas. The
scene needs an Event System.

- **On screen**: the mouse clicks, drags (select text, sliders, maps) and scrolls; once the page
  is clicked the computer's keyboard types into it (Ctrl+A / C / X / V / Z too).
- **In XR**: the optional **XR Browser** addon (a package of its own, offered on this package's
  page and OpenXR's in the Package Manager; it requires both) puts it in a window of its own,
  used with fingertips and lasers. This package knows nothing of XR and needs nothing else.

Tabs: a strip of them, each a page of its own (its title, and an **x** that closes it), with a
**+** after them that opens a new one at the home page. Closing the last tab closes the window.
The toolbar: back, forward, reload (stop while loading), the address and **X** (closes the
window; alone on its canvas, the canvas goes too). It's ordinary UI, bound in the inspector:
each button is a Button whose OnClick calls the browser's `Back`, `Forward`, `Reload`, `NewTab`
or `Close`, and the address is an **Input Text** (Update On: On Return) whose OnSubmit passes
its text to `Navigate`: click it, type, Return (no dot, or a space, and it's a Google search).
Rebind or restyle them like any other UI. Links that open a new window, and sign-in popups, open
as tabs (as windows of their own beside this one when tabs are off); a page that closes itself
closes its tab.

The browser lays its parts out from its own size, in the editor too:

- **Tab Position**: None, Above (over the toolbar), Below (along the bottom), Left or Right (down
  a side, beside the page). None: one page, and no +.
- **Max Tabs**: how many tabs the + makes room for (fewer if the strip is full; the + turns off).
- **Show Back / Forward / Reload / Address / New Tab / Close / Keyboard Button**: each part of
  the toolbar, on or off. The address takes whatever room the others leave; with all of them off
  there's no toolbar, and the page takes its room.
- **Url**: its default page: where it opens, and where new tabs open (empty: the home page). The
  page (its WebView, "Page") can have a **Url** of its own, which it opens instead.
- **Interactable** off: for show. Its page (every tab's: it overrides the page's own
  Interactable), toolbar, tabs and keyboard leave the pointer and keys alone, and it stays on its
  start page (turned off while running, it goes back there).

## Pieces (scripts)

- `WebView`, on a Panel: the page. Usable alone (a page inside a game's own UI): `Load`, `Back`,
  `Forward`, `Reload`, `GetUrl`, `GetTitle`, `Type`, `PressKey`, `Scroll`; fields `Url`,
  `PageWidth` / `PageHeight` (the texture's pixels), `Zoom` (1.25: 1280 pixels lay out as 1024
  CSS pixels), `Muted`, `UseComputerKeyboard`, `Interactable` (off: for show; the page still
  runs, scripts can still drive it), `Scrollable` (the wheel), `ShowCursor` (a hand over links,
  a text cursor over text).
  Whether the user is using it: `IsHovered`, `IsPressed`, `IsInteracting` (over it, pressed on
  it, or typing into it). What's under the pointer: `GetCursor` (`Arrow`, `Hand`, `Text`),
  `IsOverLink`, `IsOverText`.
- `WebBrowser`, the element's root: the tabs (`NewTab`, `SelectTab`, `CloseTab`, `GetTabCount`,
  `GetActiveTab`; `Layout` lays it out again), the toolbar, new windows (`WindowPrefab`: what a new window
  is; this element's prefab unless set), the keyboard (`KeyboardWhenTyping`: brings it up when a
  page wants typing). `Interactable` and `Scrollable` here cover its page, toolbar and keyboard;
  `IsInteracting` covers them too (and typing an address).
- `WebKeyboard`: an on-screen keyboard (the XR Browser has one); `WebBrowserControl`: one of its
  keys, or a button that calls the browser by name (`Action`: back, forward, reload, new, close,
  keyboard, address).

## Settings (Settings > WebBrowser)

- **Home Page**: what a new tab or window opens when its browser has no Url.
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
`DynamicTexture`.

## Not yet

- Built games: the bridge is built from the package's sources, which games don't ship yet.
- Audio plays through Chromium directly (not the engine's mixer).
