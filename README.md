# Fix LinuxQQ X11 Leak Issue

This repository is a local workaround for the LinuxQQ X11 leak issue discussed here:

[https://aur.archlinux.org/packages/linuxqq#comment-1061273](https://aur.archlinux.org/packages/linuxqq#comment-1061273)

Based on trace analysis, a plausible explanation is that some LinuxQQ builds contain an internal bug that periodically calls `XOpenDisplay` from `wrapper.node` without closing the corresponding X11 connection, eventually exhausting the available connections on the X server side.

This repository provides a narrow local workaround:

1. Build a tiny tracer and block hook.
2. Trace `XOpenDisplay` calls and watch for a repeated `wrapper.node` offset.
3. Block that exact `wrapper.node + module_offset` call path with `LD_PRELOAD`.

The block is intentionally narrow. It only returns `NULL` when the caller matches both:

- module suffix: `/wrapper.node`
- module-relative offset: the target offset you observed from trace

## Fix Guide

### 1. Build

```bash
make build
```

### 2. Trace

```bash
make trace
```

What this does:

- Launch QQ and redirect its stdout/stderr to `./tmp/qq-trace.log`
- Record all `XOpenDisplay` calls with caller module and offset to `./tmp/qq-x11trace.jsonl`
- Prints a concise live trace view in the terminal

Example output:

```text
LD_PRELOAD=/.../fix-qq-xleak-pub/tmp/libx11trace.so
X11TRACE_LOG=/.../fix-qq-xleak-pub/tmp/qq-x11trace.jsonl
TRACE_QQ_LOG=/.../fix-qq-xleak-pub/tmp/qq-trace.log
TRACE_MONITOR=1

time     event          module             module_offset
20:25:08 XOpenDisplay   libgdk-3.so.0      0x8060d
20:25:08 XOpenDisplay   qq                 0x819ffee
20:25:08 XOpenDisplay   libGLX_nvidia.so.0 0x9e455
20:25:08 XOpenDisplay   libGLESv2.so       0x4d2d1e
20:25:22 XOpenDisplay   wrapper.node       0x5cb0c6b
20:37:31 XOpenDisplay   wrapper.node       0x5cb0c6b
20:37:32 XOpenDisplay   wrapper.node       0x5cb0c6b
20:55:35 XOpenDisplay   wrapper.node       0x5cb0c6b
20:55:35 XOpenDisplay   wrapper.node       0x5cb0c6b
21:05:35 XOpenDisplay   wrapper.node       0x5cb0c6b
21:10:37 XOpenDisplay   wrapper.node       0x5cb0c6b
21:16:06 XOpenDisplay   wrapper.node       0x5cb0c6b
21:16:06 XOpenDisplay   wrapper.node       0x5cb0c6b
```

What to look for:

- Ignore non-`wrapper.node` lines
- Pick the `wrapper.node` offset that repeats (You might need to wait for a while to see it)

In the example above, the target offset is:

```text
0x5cb0c6b
```

### 3. Block

With the observed offset, you can now launch QQ with that call path blocked:

```bash
make block QQ_X11_TARGET_OFFSET=0x5cb0c6b
```

This should stop the X11 client leak. You can verify by watching the live trace view or checking the X server's client count. 😮‍💨

If you need optional block log:

```bash
make block \
  QQ_X11_TARGET_OFFSET=0x5cb0c6b \
  QQ_X11_BLOCK_LOG=1 \
  QQ_X11_BLOCK_LOG_PATH=./tmp/qq-x11-block.log
```

## Notes

- This is a local workaround, not an upstream fix.
- Offsets are stable for the same `wrapper.node` binary, but may change after QQ updates.
- After each QQ update, rerun the same flow: `build -> trace -> block`.


For `.desktop` integration, we can modify the `Exec` line to enable the block:

```ini
Exec=env QQ_X11_BLOCK=1 QQ_X11_TARGET_OFFSET=0x5cb0c6b QQ_X11_TARGET_MODULE_SUFFIX=/wrapper.node LD_PRELOAD=/path/to/libx11block.so linuxqq %U
```
