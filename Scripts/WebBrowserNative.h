#pragma once

// The browser engine (Chromium, through the Chromium Embedded Framework) behind the package's
// windows. Plain helpers, not a script.
//
// The package's Native folder holds a small bridge to CEF and the helper program Chromium starts
// its other processes from. They're built (g++) the first time a browser is needed, into
// ~/.cache/CatEngine/WebBrowser/<a hash of the sources>/, and loaded once: CEF can be started
// only once a process, so the bridge stays loaded while scripts reload around it.
//
// Needs CEF installed: its headers (Settings > WebBrowser > CEF Include Directory, by default
// /usr/include/cef) and libcef.so with its resources (CEF Directory, /usr/lib/cef). On Arch, the
// "cef" package (AUR); elsewhere, a "minimal" build from cef-builds.spotifycdn.com unpacked
// with those two settings pointing into it.

#include <CatScriptCore/ScriptInclude.h>

#include <dlfcn.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace WebBrowserNative {

struct Api {
  bool Loaded = false;
  std::string Error;

  int (*Start)(const char *helper, const char *cefDir, const char *cacheDir) = nullptr;
  const char *(*LastError)() = nullptr;
  void (*Pump)() = nullptr;
  int (*Create)(int width, int height, float scale, const char *url) = nullptr;
  int (*TakeNewWindow)() = nullptr;
  void (*Close)(int id) = nullptr;
  int (*IsOpen)(int id) = nullptr;
  void (*Size)(int id, int *width, int *height) = nullptr;
  void (*Resize)(int id, int width, int height, float scale) = nullptr;
  int (*Frame)(int id, uint8_t *rgba, int width, int height) = nullptr;
  void (*MouseMove)(int id, int x, int y, int buttonsDown, int leave) = nullptr;
  void (*MouseButton)(int id, int x, int y, int button, int up, int clicks) = nullptr;
  void (*Scroll)(int id, int x, int y, int dx, int dy) = nullptr;
  void (*Text)(int id, const char *utf8) = nullptr;
  void (*Key)(int id, int keyCode, int modifiers) = nullptr;
  void (*Load)(int id, const char *url) = nullptr;
  void (*Navigate)(int id, int what) = nullptr;
  int (*TextOf)(int id, int which, char *out, int size) = nullptr;
  int (*State)(int id) = nullptr;
  int (*Opener)(int id) = nullptr;
  void (*SetMuted)(int id, int muted) = nullptr;
};

// cwb_state's flags.
enum StateFlag : int { Loading = 1, CanGoBack = 2, CanGoForward = 4, WantsTyping = 8, OverLink = 16, OverText = 32 };

// Windows virtual-key codes, for Api::Key.
enum KeyCode : int { Backspace = 8, Tab = 9, Enter = 13, Escape = 27, Left = 37, Up = 38, Right = 39, Down = 40, Delete = 46 };

namespace Detail {

inline std::string ReadFile(const std::filesystem::path &path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

inline uint64_t Hash(const std::string &text, uint64_t h = 1469598103934665603ull) {
  for (unsigned char c : text)
    h = (h ^ c) * 1099511628211ull;
  return h;
}

inline std::string Quote(const std::filesystem::path &p) {
  std::string s = p.string(), out = "'";
  for (char c : s)
    out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
}

// Builds the bridge and the helper if they aren't built for these sources yet. "" or an error.
inline std::string Build(const std::filesystem::path &native, const std::filesystem::path &out, const std::string &cefDir,
                         const std::string &cefInclude) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path host = out / "libcat_web_host.so", helper = out / "cat_web_helper";
  if (fs::exists(host, ec) && fs::exists(helper, ec))
    return {};
  if (!fs::exists(fs::path(cefInclude) / "include/capi/cef_app_capi.h", ec))
    return "CEF's headers aren't in " + cefInclude + " (Settings > WebBrowser > CEF Include Directory)";
  if (!fs::exists(fs::path(cefDir) / "libcef.so", ec))
    return "libcef.so isn't in " + cefDir + " (Settings > WebBrowser > CEF Directory)";
  fs::create_directories(out, ec);
  const fs::path log = out / "build.log";
  const std::string common = " -std=c++20 -O2 -DCEF_API_VERSION=15600 -I" + Quote(cefInclude) + " -L" + Quote(cefDir) +
                             " -lcef -Wl,-rpath," + Quote(cefDir);
  // (into temporary names first: a half-built file is never taken for a built one)
  const std::string buildHost = "g++ -shared -fPIC -fvisibility=hidden " + Quote(native / "cat_web_host.cc") + " -o " +
                                Quote(out / "host.tmp") + common;
  const std::string buildHelper = "g++ -fno-stack-protector " + Quote(native / "cat_web_helper.cc") + " -o " +
                                  Quote(out / "helper.tmp") + common;
  CatEngine::Console::Log("WebBrowser: building the browser bridge (once)...");
  if (std::system((buildHost + " > " + Quote(log) + " 2>&1").c_str()) != 0 ||
      std::system((buildHelper + " >> " + Quote(log) + " 2>&1").c_str()) != 0)
    return "building the browser bridge failed: see " + log.string();
  fs::rename(out / "helper.tmp", helper, ec);
  fs::rename(out / "host.tmp", host, ec);
  return ec ? "couldn't move the built bridge into place: " + ec.message() : std::string();
}

template <typename T> void Bind(void *lib, T &fn, const char *name, bool &ok) {
  fn = (T)dlsym(lib, name);
  ok = ok && fn != nullptr;
}

} // namespace Detail

// The bridge, built and loaded on first use. Check Loaded (Error says why not).
inline Api &Get() {
  static Api s_Api;
  static bool s_Tried = false;
  if (s_Tried)
    return s_Api;
  s_Tried = true;
  namespace fs = std::filesystem;
  using CatEngine::Application;
  const fs::path native = fs::path(Application::GetAssetsPath()) / "Packages/WebBrowser/Native";
  const std::string cefDir = Application::GetPackageSetting("WebBrowser", "CEFDirectory", "/usr/lib/cef");
  const std::string cefInclude = Application::GetPackageSetting("WebBrowser", "CEFIncludeDirectory", "/usr/include/cef");
  std::error_code ec;
  if (!fs::exists(native / "cat_web_host.cc", ec)) {
    s_Api.Error = "the package's Native folder isn't at " + native.string();
    return s_Api;
  }
  const uint64_t key = Detail::Hash(Detail::ReadFile(native / "cat_web_host.cc"),
                                    Detail::Hash(Detail::ReadFile(native / "cat_web_helper.cc"), Detail::Hash(cefDir + "|" + cefInclude)));
  const char *home = std::getenv("HOME");
  const fs::path out = fs::path(home ? home : "/tmp") / ".cache/CatEngine/WebBrowser" / std::to_string(key);
  if (std::string error = Detail::Build(native, out, cefDir, cefInclude); !error.empty()) {
    s_Api.Error = error;
    return s_Api;
  }
  // (never closed: CEF keeps running in it)
  void *lib = dlopen((out / "libcat_web_host.so").c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
  if (!lib) {
    s_Api.Error = std::string("loading the browser bridge: ") + dlerror();
    return s_Api;
  }
  bool ok = true;
  Detail::Bind(lib, s_Api.Start, "cwb_start", ok);
  Detail::Bind(lib, s_Api.LastError, "cwb_last_error", ok);
  Detail::Bind(lib, s_Api.Pump, "cwb_pump", ok);
  Detail::Bind(lib, s_Api.Create, "cwb_create", ok);
  Detail::Bind(lib, s_Api.TakeNewWindow, "cwb_take_new_window", ok);
  Detail::Bind(lib, s_Api.Close, "cwb_close", ok);
  Detail::Bind(lib, s_Api.IsOpen, "cwb_is_open", ok);
  Detail::Bind(lib, s_Api.Size, "cwb_size", ok);
  Detail::Bind(lib, s_Api.Resize, "cwb_resize", ok);
  Detail::Bind(lib, s_Api.Frame, "cwb_frame", ok);
  Detail::Bind(lib, s_Api.MouseMove, "cwb_mouse_move", ok);
  Detail::Bind(lib, s_Api.MouseButton, "cwb_mouse_button", ok);
  Detail::Bind(lib, s_Api.Scroll, "cwb_scroll", ok);
  Detail::Bind(lib, s_Api.Text, "cwb_text", ok);
  Detail::Bind(lib, s_Api.Key, "cwb_key", ok);
  Detail::Bind(lib, s_Api.Load, "cwb_load", ok);
  Detail::Bind(lib, s_Api.Navigate, "cwb_navigate", ok);
  Detail::Bind(lib, s_Api.TextOf, "cwb_text_of", ok);
  Detail::Bind(lib, s_Api.State, "cwb_state", ok);
  Detail::Bind(lib, s_Api.Opener, "cwb_opener", ok);
  Detail::Bind(lib, s_Api.SetMuted, "cwb_set_muted", ok);
  if (!ok) {
    s_Api.Error = "the browser bridge is missing functions (rebuild: delete " + out.string() + ")";
    return s_Api;
  }
  // Sign-ins kept between runs only when the project allows it (Settings > WebBrowser).
  const std::string keep = Application::GetPackageSetting("WebBrowser", "KeepSignIns", "false");
  std::string cache;
  if (keep == "true" || keep == "1") {
    const char *data = std::getenv("XDG_DATA_HOME");
    const fs::path base = data && *data ? fs::path(data) : fs::path(home ? home : "/tmp") / ".local/share";
    cache = (base / "CatEngine" / Application::GetProductName() / "WebBrowser").string();
    fs::create_directories(cache, ec);
  }
  if (!s_Api.Start((out / "cat_web_helper").c_str(), cefDir.c_str(), cache.c_str())) {
    s_Api.Error = s_Api.LastError();
    return s_Api;
  }
  s_Api.Loaded = true;
  CatEngine::Console::Log("WebBrowser: Chromium started ({}).", cache.empty() ? "a private session: nothing kept" : "sign-ins kept in " + cache);
  return s_Api;
}

// Once a frame, from whichever window updates first.
inline void PumpOncePerFrame() {
  static uint64_t s_Frame = ~0ull;
  const uint64_t frame = CatEngine::Application::GetFrameCount();
  if (frame == s_Frame)
    return;
  s_Frame = frame;
  Api &api = Get();
  if (api.Loaded)
    api.Pump();
}

} // namespace WebBrowserNative
