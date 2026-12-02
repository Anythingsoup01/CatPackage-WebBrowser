// The browser's subprocess (renderer, GPU, network...): Chromium runs each in its own process,
// started from this. Built by the WebBrowser package on first use (WebBrowserNative.h).
#include "include/capi/cef_app_capi.h"
#include "include/cef_api_hash.h"

#include <unistd.h>

// (built with -fno-stack-protector, and leaving through _exit: Chromium gives the processes it
// forks a new stack guard, which main's own frame, set up before the fork, would fail)

int main(int argc, char **argv) {
  cef_api_hash(CEF_API_VERSION, 0); // (picks the API version, before anything else)
  cef_main_args_t args{argc, argv};
  _exit(cef_execute_process(&args, nullptr, nullptr));
}
