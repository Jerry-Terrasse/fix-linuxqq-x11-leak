#define _GNU_SOURCE

#include <dlfcn.h>
#include <execinfo.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

typedef struct _XDisplay Display;

static __thread int in_hook = 0;
static pthread_mutex_t log_mu = PTHREAD_MUTEX_INITIALIZER;
static FILE *logf = NULL;
static char exe_path[PATH_MAX] = {0};
static char self_module_path[PATH_MAX] = {0};

static Display *(*real_XOpenDisplay)(const char *name) = NULL;

static long get_tid(void) {
  return syscall(SYS_gettid);
}

static void cache_process_metadata(void) {
  if (!exe_path[0]) {
    ssize_t n = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (n > 0) {
      exe_path[n] = '\0';
    } else {
      strcpy(exe_path, "(unknown)");
    }
  }

  if (!self_module_path[0]) {
    Dl_info info = {0};
    if (dladdr((void *)&cache_process_metadata, &info) && info.dli_fname) {
      strncpy(self_module_path, info.dli_fname, sizeof(self_module_path) - 1);
      self_module_path[sizeof(self_module_path) - 1] = '\0';
    }
  }
}

static void init_hooks(void) {
  real_XOpenDisplay = dlsym(RTLD_NEXT, "XOpenDisplay");
}

static void open_log(void) {
  if (logf) return;

  const char *path = getenv("X11TRACE_LOG");
  logf = fopen(path && *path ? path : "./tmp/qq-x11trace.jsonl", "a");
  if (!logf) logf = stderr;

  setvbuf(logf, NULL, _IOLBF, 0);
  cache_process_metadata();
}

static void now_str(char *buf, size_t n) {
  struct tm tm;
  time_t now = time(NULL);
  localtime_r(&now, &tm);
  strftime(buf, n, "%H:%M:%S", &tm);
}

static void write_json_string(FILE *out, const char *s) {
  if (!s) {
    fputs("null", out);
    return;
  }

  fputc('"', out);
  for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
    switch (*p) {
      case '\\':
        fputs("\\\\", out);
        break;
      case '"':
        fputs("\\\"", out);
        break;
      case '\b':
        fputs("\\b", out);
        break;
      case '\f':
        fputs("\\f", out);
        break;
      case '\n':
        fputs("\\n", out);
        break;
      case '\r':
        fputs("\\r", out);
        break;
      case '\t':
        fputs("\\t", out);
        break;
      default:
        if (*p < 0x20) {
          fprintf(out, "\\u%04x", *p);
        } else {
          fputc(*p, out);
        }
    }
  }
  fputc('"', out);
}

static void write_hex(FILE *out, uintptr_t value) {
  fprintf(out, "\"0x%lx\"", (unsigned long)value);
}

static void write_thread_name(FILE *out) {
  char name[64] = {0};
  if (pthread_getname_np(pthread_self(), name, sizeof(name)) != 0 || !name[0]) {
    write_json_string(out, "(unknown)");
    return;
  }

  write_json_string(out, name);
}

static void write_frames(FILE *out) {
  void *pcs[48];
  int n = backtrace(pcs, 48);
  int emitted = 0;

  fputs(",\"frames\":[", out);
  for (int i = 0; i < n && emitted < 24; ++i) {
    Dl_info info = {0};
    int have = dladdr(pcs[i], &info) && info.dli_fname;
    if (have && self_module_path[0] && strcmp(info.dli_fname, self_module_path) == 0) {
      continue;
    }

    if (emitted++) fputc(',', out);
    fputs("{\"pc\":", out);
    write_hex(out, (uintptr_t)pcs[i]);

    if (have) {
      fputs(",\"module\":", out);
      write_json_string(out, info.dli_fname);
      if (info.dli_fbase) {
        fputs(",\"module_base\":", out);
        write_hex(out, (uintptr_t)info.dli_fbase);
        fputs(",\"module_offset\":", out);
        write_hex(out, (uintptr_t)pcs[i] - (uintptr_t)info.dli_fbase);
      }
      if (info.dli_sname) {
        fputs(",\"symbol\":", out);
        write_json_string(out, info.dli_sname);
        if (info.dli_saddr) {
          fputs(",\"symbol_offset\":", out);
          write_hex(out, (uintptr_t)pcs[i] - (uintptr_t)info.dli_saddr);
        }
      }
    }

    fputc('}', out);
  }
  fputc(']', out);
}

static void log_event(const char *event, const char *detail) {
  char ts[128];
  now_str(ts, sizeof(ts));

  pthread_mutex_lock(&log_mu);
  open_log();
  fputc('{', logf);
  fputs("\"ts\":", logf);
  write_json_string(logf, ts);
  fprintf(logf, ",\"pid\":%d,\"tid\":%ld", getpid(), get_tid());
  fputs(",\"comm\":", logf);
  write_thread_name(logf);
  fputs(",\"exe\":", logf);
  write_json_string(logf, exe_path);
  fputs(",\"event\":", logf);
  write_json_string(logf, event);
  fputs(",\"detail\":", logf);
  write_json_string(logf, detail ? detail : "");
  write_frames(logf);
  fputs("}\n", logf);
  pthread_mutex_unlock(&log_mu);
}

Display *XOpenDisplay(const char *name) {
  if (!real_XOpenDisplay) init_hooks();
  if (!real_XOpenDisplay) return NULL;
  if (in_hook) return real_XOpenDisplay(name);

  in_hook = 1;
  Display *display = real_XOpenDisplay(name);
  char detail[128];
  snprintf(detail, sizeof(detail), "name=%s ret=%p", name ? name : "(null)", (void *)display);
  log_event("XOpenDisplay", detail);
  in_hook = 0;
  return display;
}
