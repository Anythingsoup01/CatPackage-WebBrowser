// The WebBrowser package's bridge to the Chromium Embedded Framework (CEF), as a small C API the
// package's scripts call (WebBrowserNative.h). Built by the package on first use and loaded once:
// CEF can be started only once a process, so this stays loaded while scripts reload around it.
//
// Browsers render off screen (into pixels the scripts upload to a texture); scripts send them
// the mouse and keys. Everything runs on the thread that calls cwb_pump (the game's).

#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_command_line_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/cef_api_hash.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

#define CWB_API extern "C" __attribute__((visibility("default")))

namespace {

// ---- strings ----

struct CefStr {
  cef_string_t s{};
  explicit CefStr(const std::string &utf8) { cef_string_utf8_to_utf16(utf8.c_str(), utf8.size(), &s); }
  ~CefStr() { cef_string_utf16_clear(&s); }
  const cef_string_t *operator&() const { return &s; }
};

std::string Utf8(const cef_string_t *s) {
  if (!s || !s->str)
    return {};
  cef_string_utf8_t out{};
  cef_string_utf16_to_utf8(s->str, s->length, &out);
  std::string r(out.str ? out.str : "", out.length);
  cef_string_utf8_clear(&out);
  return r;
}

void Set(cef_string_t &dst, const std::string &utf8) { cef_string_utf8_to_utf16(utf8.c_str(), utf8.size(), &dst); }

template <typename T> void Release(T *object) {
  if (object)
    object->base.release(&object->base);
}

// ---- reference counting for the structs we hand CEF ----

// T (a CEF handler struct) first, so CEF's pointer to it is a pointer to this.
template <typename T> struct Counted {
  T s{};
  std::atomic<int> Refs{1};
  int Id = 0; // the browser it belongs to

  Counted() {
    s.base.size = sizeof(T);
    s.base.add_ref = [](cef_base_ref_counted_t *b) { ((Counted *)b)->Refs++; };
    s.base.release = [](cef_base_ref_counted_t *b) {
      if (--((Counted *)b)->Refs == 0) {
        delete (Counted *)b;
        return 1;
      }
      return 0;
    };
    s.base.has_one_ref = [](cef_base_ref_counted_t *b) { return ((Counted *)b)->Refs == 1 ? 1 : 0; };
    s.base.has_at_least_one_ref = [](cef_base_ref_counted_t *b) { return ((Counted *)b)->Refs >= 1 ? 1 : 0; };
  }
  T *Get() { return &s; }
  T *Ref() { // (a new reference, for handing out)
    Refs++;
    return &s;
  }
};
template <typename T> int IdOf(T *self) { return ((Counted<T> *)self)->Id; }

// ---- browsers ----

struct Browser {
  int Id = 0;
  cef_browser_t *Handle = nullptr; // (our reference, from OnAfterCreated)
  int Width = 1280, Height = 720;
  float Scale = 1.0f;          // page zoom: CSS pixels are Scale of the view's pixels
  std::vector<uint8_t> View;  // BGRA, from OnPaint
  int ViewWidth = 0, ViewHeight = 0; // (what was painted: Width x Height, unless just resized)
  std::vector<uint8_t> Popup; // a <select>'s list, drawn over the view
  cef_rect_t PopupRect{}; // (view coordinates; its pixels' size once painted)
  bool PopupShown = false;
  struct { int Width = 0, Height = 0; } PopupPixels;
  bool Dirty = false;
  std::string Url, Title;
  bool Loading = false, CanGoBack = false, CanGoForward = false;
  int Cursor = 0;            // cef_cursor_type_t
  int KeyboardRequested = 0; // the page wants text typed (an input is focused): 1, else 0
  bool Closing = false, Closed = false;

  // (a device scale factor would be the obvious way, but windowless views paint at their size
  // whatever it is: the scale is a zoom level instead, Chromium's 1.2 to a step)
  double ZoomLevel() const { return std::log((double)Scale) / std::log(1.2); }
  int Opener = 0; // a popup: the browser that opened it
};

struct Host {
  bool Started = false;
  int NextId = 1;
  std::map<int, Browser> Browsers;
  std::deque<int> NewWindows; // popups the pages opened, for the game to give windows to
  std::string LastError;
};
Host g;

Browser *Find(int id) {
  auto it = g.Browsers.find(id);
  return it != g.Browsers.end() && !it->second.Closed ? &it->second : nullptr;
}

cef_browser_host_t *HostOf(Browser *b) { return b && b->Handle ? b->Handle->get_host(b->Handle) : nullptr; }

// ---- handlers ----

cef_client_t *MakeClient(int id);

cef_render_handler_t *MakeRenderHandler(int id) {
  auto *h = new Counted<cef_render_handler_t>();
  h->Id = id;
  cef_render_handler_t &r = h->s;
  r.get_view_rect = [](cef_render_handler_t *self, cef_browser_t *browser, cef_rect_t *rect) {
    Browser *b = Find(IdOf(self));
    *rect = {0, 0, b ? b->Width : 1280, b ? b->Height : 720};
    Release(browser);
  };
  r.get_screen_info = [](cef_render_handler_t *self, cef_browser_t *browser, cef_screen_info_t *info) {
    Browser *b = Find(IdOf(self));
    Release(browser);
    if (!b)
      return 0;
    info->device_scale_factor = 1.0f;
    info->depth = 24;
    info->depth_per_component = 8;
    info->rect = info->available_rect = {0, 0, b->Width, b->Height};
    return 1;
  };
  r.on_popup_show = [](cef_render_handler_t *self, cef_browser_t *browser, int show) {
    if (Browser *b = Find(IdOf(self))) {
      b->PopupShown = show != 0;
      if (!show)
        b->Popup.clear();
      b->Dirty = true;
    }
    Release(browser);
  };
  r.on_popup_size = [](cef_render_handler_t *self, cef_browser_t *browser, const cef_rect_t *rect) {
    if (Browser *b = Find(IdOf(self)))
      b->PopupRect = *rect;
    Release(browser);
  };
  r.on_paint = [](cef_render_handler_t *self, cef_browser_t *browser, cef_paint_element_type_t type, size_t, const cef_rect_t *,
                  const void *buffer, int width, int height) {
    if (Browser *b = Find(IdOf(self))) {
      std::vector<uint8_t> &dst = type == PET_POPUP ? b->Popup : b->View;
      dst.assign((const uint8_t *)buffer, (const uint8_t *)buffer + (size_t)width * height * 4);
      if (type == PET_POPUP)
        b->PopupPixels = {width, height};
      else
        b->ViewWidth = width, b->ViewHeight = height;
      b->Dirty = true;
    }
    Release(browser);
  };
  r.on_virtual_keyboard_requested = [](cef_render_handler_t *self, cef_browser_t *browser, cef_text_input_mode_t mode) {
    if (Browser *b = Find(IdOf(self)))
      b->KeyboardRequested = mode != CEF_TEXT_INPUT_MODE_NONE ? 1 : 0;
    Release(browser);
  };
  return h->Get();
}

cef_life_span_handler_t *MakeLifeSpanHandler(int id) {
  auto *h = new Counted<cef_life_span_handler_t>();
  h->Id = id;
  cef_life_span_handler_t &l = h->s;
  // A page opening a window (target=_blank, window.open): a browser of its own, which the game
  // gives a window (cwb_take_new_window). It stays the opener's popup (sign-in flows need that).
  l.on_before_popup = [](cef_life_span_handler_t *self, cef_browser_t *browser, cef_frame_t *frame, int, const cef_string_t *url,
                         const cef_string_t *, cef_window_open_disposition_t, int, const cef_popup_features_t *features,
                         cef_window_info_t *windowInfo, cef_client_t **client, cef_browser_settings_t *settings,
                         cef_dictionary_value_t **, int *) {
    Release(frame);
    Release(browser);
    Browser *opener = Find(IdOf(self));
    Browser nb;
    nb.Id = g.NextId++;
    nb.Opener = opener ? opener->Id : 0;
    nb.Scale = opener ? opener->Scale : 1.0f;
    nb.Width = features && features->widthSet && features->width > 200 ? features->width : (opener ? opener->Width : 1280);
    nb.Height = features && features->heightSet && features->height > 200 ? features->height : (opener ? opener->Height : 720);
    nb.Url = Utf8(url);
    g.Browsers[nb.Id] = nb;
    windowInfo->windowless_rendering_enabled = 1;
    windowInfo->parent_window = 0;
    windowInfo->runtime_style = CEF_RUNTIME_STYLE_ALLOY;
    settings->windowless_frame_rate = 60;
    settings->background_color = 0xFFFFFFFF;
    if (*client)
      Release(*client);
    *client = MakeClient(nb.Id);
    g.NewWindows.push_back(nb.Id);
    return 0; // (allowed)
  };
  l.on_after_created = [](cef_life_span_handler_t *self, cef_browser_t *browser) {
    if (Browser *b = Find(IdOf(self))) {
      if (b->Handle)
        Release(b->Handle);
      b->Handle = browser; // (keeps the reference it came with)
      return;
    }
    Release(browser);
  };
  l.on_before_close = [](cef_life_span_handler_t *self, cef_browser_t *browser) {
    auto it = g.Browsers.find(IdOf(self));
    if (it != g.Browsers.end()) {
      Release(it->second.Handle);
      it->second.Handle = nullptr;
      it->second.Closed = true;
    }
    Release(browser);
  };
  return h->Get();
}

cef_display_handler_t *MakeDisplayHandler(int id) {
  auto *h = new Counted<cef_display_handler_t>();
  h->Id = id;
  cef_display_handler_t &d = h->s;
  d.on_address_change = [](cef_display_handler_t *self, cef_browser_t *browser, cef_frame_t *frame, const cef_string_t *url) {
    if (Browser *b = Find(IdOf(self)); b && frame && frame->is_main(frame))
      b->Url = Utf8(url);
    Release(frame);
    Release(browser);
  };
  d.on_title_change = [](cef_display_handler_t *self, cef_browser_t *browser, const cef_string_t *title) {
    if (Browser *b = Find(IdOf(self)))
      b->Title = Utf8(title);
    Release(browser);
  };
  d.on_cursor_change = [](cef_display_handler_t *self, cef_browser_t *browser, cef_cursor_handle_t, cef_cursor_type_t type,
                          const cef_cursor_info_t *) {
    if (Browser *b = Find(IdOf(self)))
      b->Cursor = (int)type;
    Release(browser);
    return 1;
  };
  return h->Get();
}

cef_load_handler_t *MakeLoadHandler(int id) {
  auto *h = new Counted<cef_load_handler_t>();
  h->Id = id;
  h->s.on_loading_state_change = [](cef_load_handler_t *self, cef_browser_t *browser, int loading, int back, int forward) {
    if (Browser *b = Find(IdOf(self))) {
      b->Loading = loading != 0;
      b->CanGoBack = back != 0;
      b->CanGoForward = forward != 0;
      // (zoom is kept per site: each page gets the window's)
      if (cef_browser_host_t *host = browser->get_host(browser)) {
        if (std::fabs(host->get_zoom_level(host) - b->ZoomLevel()) > 1e-3)
          host->set_zoom_level(host, b->ZoomLevel());
        Release(host);
      }
    }
    Release(browser);
  };
  return h->Get();
}

// One client per browser, holding its handlers.
struct ClientHandlers {
  cef_render_handler_t *Render;
  cef_life_span_handler_t *LifeSpan;
  cef_display_handler_t *Display;
  cef_load_handler_t *Load;
};

struct Client : Counted<cef_client_t> {
  ClientHandlers H{};
  ~Client() {
    Release(H.Render);
    Release(H.LifeSpan);
    Release(H.Display);
    Release(H.Load);
  }
};

cef_client_t *MakeClient(int id) {
  auto *c = new Client();
  c->Id = id;
  c->H = {MakeRenderHandler(id), MakeLifeSpanHandler(id), MakeDisplayHandler(id), MakeLoadHandler(id)};
  // (Counted's release deletes through Counted<cef_client_t>*: use our own, so ~Client runs)
  c->s.base.release = [](cef_base_ref_counted_t *b) {
    auto *self = (Client *)b;
    if (--self->Refs == 0) {
      delete self;
      return 1;
    }
    return 0;
  };
  c->s.get_render_handler = [](cef_client_t *self) {
    auto *h = ((Client *)self)->H.Render;
    h->base.add_ref(&h->base);
    return h;
  };
  c->s.get_life_span_handler = [](cef_client_t *self) {
    auto *h = ((Client *)self)->H.LifeSpan;
    h->base.add_ref(&h->base);
    return h;
  };
  c->s.get_display_handler = [](cef_client_t *self) {
    auto *h = ((Client *)self)->H.Display;
    h->base.add_ref(&h->base);
    return h;
  };
  c->s.get_load_handler = [](cef_client_t *self) {
    auto *h = ((Client *)self)->H.Load;
    h->base.add_ref(&h->base);
    return h;
  };
  return c->Get();
}

// The app: command-line switches for every process.
cef_app_t *MakeApp() {
  auto *a = new Counted<cef_app_t>();
  a->s.on_before_command_line_processing = [](cef_app_t *, const cef_string_t *, cef_command_line_t *cmd) {
    auto sw = [&](const char *name, const char *value = nullptr) {
      CefStr n(name);
      if (value) {
        CefStr v(value);
        cmd->append_switch_with_value(cmd, &n, &v);
      } else {
        cmd->append_switch(cmd, &n);
      }
    };
    sw("password-store", "basic"); // (no desktop keyring prompts)
    sw("autoplay-policy", "no-user-gesture-required");
    Release(cmd);
  };
  return a->Get();
}

void ShutdownAtExit() {
  if (!g.Started)
    return;
  for (auto &[id, b] : g.Browsers)
    if (cef_browser_host_t *host = HostOf(&b)) {
      host->close_browser(host, 1);
      Release(host);
    }
  for (int i = 0; i < 50; ++i)
    cef_do_message_loop_work();
  cef_shutdown();
  g.Started = false;
}

} // namespace

// ---- the C API ----

// Starts CEF (once a process; later calls just say whether it's running). `cacheDir` keeps
// cookies and logins between runs; "" keeps nothing (a private session).
CWB_API int cwb_start(const char *helperPath, const char *cefDir, const char *cacheDir) {
  if (g.Started)
    return 1;
  cef_api_hash(CEF_API_VERSION, 0);
  static char arg0[] = "CatEngineWebBrowser";
  static char *argv[] = {arg0, nullptr};
  cef_main_args_t args{1, argv};

  cef_settings_t settings{};
  settings.size = sizeof(settings);
  settings.no_sandbox = 1;
  settings.windowless_rendering_enabled = 1;
  settings.multi_threaded_message_loop = 0;
  settings.external_message_pump = 0;
  settings.command_line_args_disabled = 1;
  settings.disable_signal_handlers = 1; // (the game and debuggers keep theirs)
  settings.log_severity = LOGSEVERITY_WARNING;
  settings.background_color = 0xFFFFFFFF; // (pages without a background are white, not see-through)
  Set(settings.browser_subprocess_path, helperPath ? helperPath : "");
  const std::string cef = cefDir && *cefDir ? cefDir : "/usr/lib/cef";
  Set(settings.resources_dir_path, cef);
  Set(settings.locales_dir_path, cef + "/locales");
  std::string root;
  if (cacheDir && *cacheDir) {
    root = cacheDir;
    Set(settings.root_cache_path, root);
    Set(settings.cache_path, root + "/Default");
    settings.persist_session_cookies = 1;
  } else { // (a fresh root of its own: CEF locks the one it uses)
    char tmpl[] = "/tmp/catweb-XXXXXX";
    root = mkdtemp(tmpl) ? tmpl : "/tmp/catweb";
    Set(settings.root_cache_path, root);
  }
  const int ok = cef_initialize(&args, &settings, MakeApp(), nullptr);
  cef_string_utf16_clear(&settings.browser_subprocess_path);
  cef_string_utf16_clear(&settings.resources_dir_path);
  cef_string_utf16_clear(&settings.locales_dir_path);
  cef_string_utf16_clear(&settings.root_cache_path);
  cef_string_utf16_clear(&settings.cache_path);
  if (!ok) {
    g.LastError = "CEF didn't start (another program using the same cache folder?)";
    return 0;
  }
  g.Started = true;
  std::atexit(ShutdownAtExit);
  return 1;
}

CWB_API const char *cwb_last_error() { return g.LastError.c_str(); }

// Runs CEF's work: call it every frame.
CWB_API void cwb_pump() {
  if (g.Started)
    cef_do_message_loop_work();
}

// A browser `width` x `height` pixels at `scale` (pages lay out at width / scale CSS pixels).
// Its id, or 0.
CWB_API int cwb_create(int width, int height, float scale, const char *url) {
  if (!g.Started)
    return 0;
  Browser b;
  b.Id = g.NextId++;
  b.Width = width > 0 ? width : 1280;
  b.Height = height > 0 ? height : 720;
  b.Scale = scale > 0.1f ? scale : 1.0f;
  b.Url = url ? url : "";
  g.Browsers[b.Id] = b;

  cef_window_info_t info{};
  info.size = sizeof(info);
  info.windowless_rendering_enabled = 1;
  info.runtime_style = CEF_RUNTIME_STYLE_ALLOY;
  cef_browser_settings_t settings{};
  settings.size = sizeof(settings);
  settings.windowless_frame_rate = 60;
  settings.background_color = 0xFFFFFFFF;
  CefStr u(b.Url);
  cef_browser_t *browser = cef_browser_host_create_browser_sync(&info, MakeClient(b.Id), &u, &settings, nullptr, nullptr);
  if (!browser) {
    g.Browsers.erase(b.Id);
    g.LastError = "couldn't create a browser";
    return 0;
  }
  Browser *made = Find(b.Id);
  if (made && !made->Handle)
    made->Handle = browser; // (OnAfterCreated normally has it already)
  else
    Release(browser);
  if (cef_browser_host_t *host = HostOf(made)) {
    host->set_focus(host, 1);
    Release(host);
  }
  return b.Id;
}

// A window a page opened (0: none waiting). Its size: cwb_size.
CWB_API int cwb_take_new_window() {
  while (!g.NewWindows.empty()) {
    const int id = g.NewWindows.front();
    g.NewWindows.pop_front();
    if (Find(id))
      return id;
  }
  return 0;
}

CWB_API void cwb_close(int id) {
  Browser *b = Find(id);
  if (!b || b->Closing)
    return;
  b->Closing = true;
  if (cef_browser_host_t *host = HostOf(b)) {
    host->close_browser(host, 1);
    Release(host);
  } else {
    b->Closed = true;
  }
}

CWB_API int cwb_is_open(int id) { return Find(id) ? 1 : 0; }

CWB_API void cwb_size(int id, int *width, int *height) {
  Browser *b = Find(id);
  *width = b ? b->Width : 0;
  *height = b ? b->Height : 0;
}

CWB_API void cwb_resize(int id, int width, int height, float scale) {
  Browser *b = Find(id);
  if (!b || width <= 0 || height <= 0)
    return;
  const bool scaled = scale > 0.1f && scale != b->Scale;
  b->Width = width;
  b->Height = height;
  if (scale > 0.1f)
    b->Scale = scale;
  if (cef_browser_host_t *host = HostOf(b)) {
    if (scaled)
      host->set_zoom_level(host, b->ZoomLevel());
    host->was_resized(host);
    Release(host);
  }
}

// The newest frame as RGBA (width * height * 4 bytes, rows top first) when it changed since the
// last call: 1, else 0 (out untouched). A shown <select> list is drawn in.
CWB_API int cwb_frame(int id, uint8_t *rgba, int width, int height) {
  Browser *b = Find(id);
  if (!b || !b->Dirty || width != b->Width || height != b->Height ||
      b->View.size() != (size_t)b->ViewWidth * b->ViewHeight * 4 || b->View.empty())
    return 0;
  b->Dirty = false;
  // (just after a resize, the painted view can be the old size: the rest stays white)
  for (int y = 0; y < height; ++y) {
    uint8_t *d = rgba + (size_t)y * width * 4;
    const uint8_t *s = y < b->ViewHeight ? b->View.data() + (size_t)y * b->ViewWidth * 4 : nullptr;
    for (int x = 0; x < width; ++x, d += 4) {
      if (s && x < b->ViewWidth) {
        d[0] = s[x * 4 + 2], d[1] = s[x * 4 + 1], d[2] = s[x * 4 + 0];
      } else {
        d[0] = d[1] = d[2] = 255;
      }
      d[3] = 255;
    }
  }
  const int pw = b->PopupPixels.Width, ph = b->PopupPixels.Height;
  if (b->PopupShown && !b->Popup.empty() && b->Popup.size() == (size_t)pw * ph * 4) {
    const int px = b->PopupRect.x, py = b->PopupRect.y;
    for (int y = 0; y < ph; ++y) {
      const int dy = py + y;
      if (dy < 0 || dy >= height)
        continue;
      for (int x = 0; x < pw; ++x) {
        const int dx = px + x;
        if (dx < 0 || dx >= width)
          continue;
        const uint8_t *p = &b->Popup[((size_t)y * pw + x) * 4];
        uint8_t *d = &rgba[((size_t)dy * width + dx) * 4];
        d[0] = p[2], d[1] = p[1], d[2] = p[0], d[3] = 255;
      }
    }
  }
  return 1;
}

// ---- input (the page's pixels, as cwb_frame gives them, top left 0, 0) ----

CWB_API void cwb_mouse_move(int id, int x, int y, int buttonsDown, int leave) {
  Browser *b = Find(id);
  if (cef_browser_host_t *host = HostOf(b)) {
    cef_mouse_event_t e{x, y, buttonsDown ? (uint32_t)EVENTFLAG_LEFT_MOUSE_BUTTON : 0u};
    host->send_mouse_move_event(host, &e, leave);
    Release(host);
  }
}

// button: 0 left, 1 middle, 2 right.
CWB_API void cwb_mouse_button(int id, int x, int y, int button, int up, int clicks) {
  Browser *b = Find(id);
  if (cef_browser_host_t *host = HostOf(b)) {
    cef_mouse_event_t e{x, y, up ? 0u : (uint32_t)EVENTFLAG_LEFT_MOUSE_BUTTON};
    host->set_focus(host, 1);
    host->send_mouse_click_event(host, &e, (cef_mouse_button_type_t)button, up, clicks < 1 ? 1 : clicks);
    Release(host);
  }
}

CWB_API void cwb_scroll(int id, int x, int y, int dx, int dy) {
  Browser *b = Find(id);
  if (cef_browser_host_t *host = HostOf(b)) {
    cef_mouse_event_t e{x, y, 0};
    host->send_mouse_wheel_event(host, &e, dx, dy);
    Release(host);
  }
}

// Typed text (UTF-8), as characters.
CWB_API void cwb_text(int id, const char *utf8) {
  cef_browser_host_t *host = HostOf(Find(id));
  if (!host || !utf8)
    return;
  cef_string_t s{};
  cef_string_utf8_to_utf16(utf8, std::strlen(utf8), &s);
  for (size_t i = 0; i < s.length; ++i) {
    cef_key_event_t e{};
    e.size = sizeof(e);
    e.type = KEYEVENT_CHAR;
    e.character = e.unmodified_character = s.str[i];
    e.windows_key_code = s.str[i];
    host->send_key_event(host, &e);
  }
  cef_string_utf16_clear(&s);
  Release(host);
}

// A key pressed and let go: a Windows virtual-key code (8 Backspace, 9 Tab, 13 Enter,
// 27 Escape, 33-40 Page Up / Down, End, Home, arrows, 46 Delete, 65-90 letters...), and the
// modifiers held (1 Shift, 2 Ctrl, 4 Alt).
CWB_API void cwb_key(int id, int keyCode, int modifiers) {
  cef_browser_host_t *host = HostOf(Find(id));
  if (!host)
    return;
  uint32_t flags = 0;
  if (modifiers & 1)
    flags |= EVENTFLAG_SHIFT_DOWN;
  if (modifiers & 2)
    flags |= EVENTFLAG_CONTROL_DOWN;
  if (modifiers & 4)
    flags |= EVENTFLAG_ALT_DOWN;
  cef_key_event_t e{};
  e.size = sizeof(e);
  e.modifiers = flags;
  e.windows_key_code = keyCode;
  e.type = KEYEVENT_RAWKEYDOWN;
  host->send_key_event(host, &e);
  if (keyCode == 13 || keyCode == 9 || keyCode == 8) { // (these type a character too)
    e.type = KEYEVENT_CHAR;
    e.character = e.unmodified_character = keyCode == 13 ? u'\r' : keyCode == 9 ? u'\t' : u'\b';
    host->send_key_event(host, &e);
  }
  e.type = KEYEVENT_KEYUP;
  host->send_key_event(host, &e);
  Release(host);
}

// ---- navigation ----

CWB_API void cwb_load(int id, const char *url) {
  Browser *b = Find(id);
  if (!b || !b->Handle || !url)
    return;
  if (cef_frame_t *frame = b->Handle->get_main_frame(b->Handle)) {
    CefStr u(url);
    frame->load_url(frame, &u);
    Release(frame);
  }
}

// 0 back, 1 forward, 2 reload, 3 stop.
CWB_API void cwb_navigate(int id, int what) {
  Browser *b = Find(id);
  if (!b || !b->Handle)
    return;
  cef_browser_t *h = b->Handle;
  switch (what) {
  case 0: h->go_back(h); break;
  case 1: h->go_forward(h); break;
  case 2: h->reload(h); break;
  case 3: h->stop_load(h); break;
  default: break;
  }
}

// What a browser shows: copied into `out` (at most `size` bytes, ended by a 0). which: 0 URL, 1 title.
CWB_API int cwb_text_of(int id, int which, char *out, int size) {
  Browser *b = Find(id);
  const std::string &s = !b ? std::string() : which == 1 ? b->Title : b->Url;
  if (size <= 0)
    return (int)s.size();
  const int n = std::min((int)s.size(), size - 1);
  std::memcpy(out, s.data(), (size_t)n);
  out[n] = 0;
  return n;
}

// Flags: 1 loading, 2 can go back, 4 can go forward, 8 an input wants typing, 16 the pointer
// is a hand (over a link), 32 a text cursor.
CWB_API int cwb_state(int id) {
  Browser *b = Find(id);
  if (!b)
    return 0;
  return (b->Loading ? 1 : 0) | (b->CanGoBack ? 2 : 0) | (b->CanGoForward ? 4 : 0) | (b->KeyboardRequested ? 8 : 0) |
         (b->Cursor == CT_HAND ? 16 : 0) | (b->Cursor == CT_IBEAM ? 32 : 0);
}

// The browser that opened this one (a popup), or 0.
CWB_API int cwb_opener(int id) {
  Browser *b = Find(id);
  return b ? b->Opener : 0;
}

CWB_API void cwb_set_muted(int id, int muted) {
  if (cef_browser_host_t *host = HostOf(Find(id))) {
    host->set_audio_muted(host, muted);
    Release(host);
  }
}
