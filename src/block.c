#define _GNU_SOURCE

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct _XDisplay Display;

static pthread_once_t init_once = PTHREAD_ONCE_INIT;
static __thread int in_hook = 0;

static Display *(*real_XOpenDisplay)(const char *name) = NULL;
static int block_enabled = 0;
static int log_enabled = 0;
static uintptr_t target_offset = 0;
static const char *target_suffix = "/wrapper.node";

static void init_hook(void) {
  real_XOpenDisplay = dlsym(RTLD_NEXT, "XOpenDisplay");
  block_enabled = getenv("QQ_X11_BLOCK") && strcmp(getenv("QQ_X11_BLOCK"), "1") == 0;
  log_enabled = getenv("QQ_X11_BLOCK_LOG") && strcmp(getenv("QQ_X11_BLOCK_LOG"), "1") == 0;

  const char *offset_env = getenv("QQ_X11_TARGET_OFFSET");
  if (offset_env && *offset_env) {
    target_offset = (uintptr_t)strtoull(offset_env, NULL, 0);
  }

  const char *suffix_env = getenv("QQ_X11_TARGET_MODULE_SUFFIX");
  if (suffix_env && *suffix_env) {
    target_suffix = suffix_env;
  }
}

static int path_matches(const char *path) {
  if (!path) return 0;

  size_t path_len = strlen(path);
  size_t want_len = strlen(target_suffix);
  return path_len >= want_len && strcmp(path + path_len - want_len, target_suffix) == 0;
}

static int is_target_caller(void *retaddr, const char **module_out, uintptr_t *offset_out) {
  Dl_info info = {0};
  if (!retaddr || !dladdr(retaddr, &info) || !info.dli_fname || !info.dli_fbase) {
    return 0;
  }

  uintptr_t module_offset = (uintptr_t)retaddr - (uintptr_t)info.dli_fbase;
  if (module_out) *module_out = info.dli_fname;
  if (offset_out) *offset_out = module_offset;

  return target_offset != 0 && path_matches(info.dli_fname) && module_offset == target_offset;
}

static void maybe_log(const char *mode, const char *module, uintptr_t module_offset) {
  if (!log_enabled) return;

  const char *path = getenv("QQ_X11_BLOCK_LOG_PATH");
  FILE *fp = fopen(path && *path ? path : "./tmp/qq-x11-block.log", "a");
  if (!fp) return;

  fprintf(fp, "%s module=%s module_offset=0x%lx\n",
          mode,
          module ? module : "(unknown)",
          (unsigned long)module_offset);
  fclose(fp);
}

Display *XOpenDisplay(const char *name) {
  pthread_once(&init_once, init_hook);
  if (!real_XOpenDisplay) return NULL;
  if (in_hook) return real_XOpenDisplay(name);

  in_hook = 1;

  void *retaddr = __builtin_return_address(0);
  const char *module = NULL;
  uintptr_t module_offset = 0;
  int matched = is_target_caller(retaddr, &module, &module_offset);

  if (matched && block_enabled) {
    maybe_log("block", module, module_offset);
    in_hook = 0;
    return NULL;
  }

  if (matched) {
    maybe_log("pass", module, module_offset);
  }

  Display *display = real_XOpenDisplay(name);
  in_hook = 0;
  return display;
}
