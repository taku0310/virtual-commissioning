// MacのOIPの子アプリに、Chromiumの保護（サンドボックス）をかける。
//
// Chromiumの子アプリは、main() より前か直後に自分で保護をかけることになっている。かかっていないと、
// 起動の確認（content_main_runner_impl.cc の CHECK(Seatbelt::IsSandboxed())）で止まり、
// exit_code=5 で落ち続ける。OIPのMac版はこの処理を呼ばない。
// parts/oip は改造しないので、これを実行ファイルにリンクし、main() の前に呼ぶ。
// 本体は --seatbelt-client を持たないので、何もしない。
#include <dlfcn.h>
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 子アプリの Contents/MacOS から見た場所。CEFの cef_scoped_sandbox_context_mac.mm と同じ。
#define SANDBOX_LIBRARY "/../../../Chromium Embedded Framework.framework/Libraries/libcef_sandbox.dylib"

static void fail(const char *what) {
  // 保護なしで動かし続けない。
  fprintf(stderr, "oip-mac: cannot start the sandbox: %s\n", what ? what : "unknown error");
  _Exit(1);
}

__attribute__((constructor)) static void sandbox_init(int argc, char **argv) {
  int child = 0;
  for (int i = 1; i < argc; i++)
    if (strncmp(argv[i], "--seatbelt-client=", 18) == 0) child = 1;
  if (!child) return;

  char executable[PATH_MAX], folder[PATH_MAX], library[PATH_MAX + sizeof SANDBOX_LIBRARY];
  uint32_t size = sizeof executable;
  if (_NSGetExecutablePath(executable, &size) != 0 || !dirname_r(executable, folder)) fail("path too long");
  snprintf(library, sizeof library, "%s%s", folder, SANDBOX_LIBRARY);

  void *handle = dlopen(library, RTLD_LAZY | RTLD_LOCAL | RTLD_FIRST);
  if (!handle) fail(dlerror());
  void *(*initialize)(int, char **) = (void *(*)(int, char **))dlsym(handle, "cef_sandbox_initialize");
  if (!initialize) fail(dlerror());
  // 戻り値はプロセスが終わるまで持ち続ける。片づけはOSに任せる。
  if (!initialize(argc, argv)) fail("cef_sandbox_initialize returned NULL");
}
