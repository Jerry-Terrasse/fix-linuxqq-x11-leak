SHELL := /usr/bin/env bash
.DEFAULT_GOAL := help

ROOT_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
TMP_DIR := $(ROOT_DIR)/tmp

CC := gcc
CFLAGS := -shared -fPIC -O2 -Wall -Wextra
LDFLAGS := -ldl -pthread

QQ_BIN ?= /opt/QQ/qq
QQ_ARGS ?=
TRACE_MONITOR ?= 1
TRACE_RESET ?= 1
TRACE_JQ_FILTER := . as $$event | ($$event.frames[0] // {}) as $$frame | "\($$event.ts // "-") \((($$event.event // "-") + "              ")[0:14]) \((((($$frame.module // "-") | split("/") | last)) + "                  ")[0:18]) \($$frame.module_offset // "-")"

SRC_DIR := $(ROOT_DIR)/src

TRACE_SRC := $(SRC_DIR)/trace.c
BLOCK_SRC := $(SRC_DIR)/block.c
TRACE_SO ?= $(TMP_DIR)/libx11trace.so
BLOCK_SO ?= $(TMP_DIR)/libx11block.so
TRACE_LOG ?= $(TMP_DIR)/qq-x11trace.jsonl
TRACE_QQ_LOG ?= $(TMP_DIR)/qq-trace.log
BLOCK_LOG_PATH ?= $(TMP_DIR)/qq-x11-block.log

.PHONY: help build build-trace build-block trace block clean

help:
	@printf '%s\n' \
	  'make build              Build trace and block preload libraries' \
	  'make trace              Launch QQ with the trace preload enabled' \
	  'make block              Launch QQ with the block preload enabled' \
	  'make clean              Remove built artifacts under ./tmp' \
	  '' \
	  'Common overrides:' \
	  '  QQ_BIN=/opt/QQ/qq' \
	  '  TRACE_LOG=./tmp/qq-x11trace.jsonl' \
	  '  TRACE_QQ_LOG=./tmp/qq-trace.log' \
	  '  TRACE_QQ_LOG=-' \
	  '  BLOCK_LOG_PATH=./tmp/qq-x11-block.log' \
	  '  QQ_X11_TARGET_OFFSET=0x5cb0c6b' \
	  '  QQ_ARGS=--enable-logging'

build: build-trace build-block

build-trace: $(TRACE_SO)

build-block: $(BLOCK_SO)

$(TMP_DIR):
	@mkdir -p "$@"

$(TRACE_SO): $(TRACE_SRC) | $(TMP_DIR)
	@$(CC) $(CFLAGS) -o "$@" "$<" $(LDFLAGS)
	@printf 'built %s\n' "$@"

$(BLOCK_SO): $(BLOCK_SRC) | $(TMP_DIR)
	@$(CC) $(CFLAGS) -o "$@" "$<" $(LDFLAGS)
	@printf 'built %s\n' "$@"

trace: $(TRACE_SO) | $(TMP_DIR)
	@watch_pid=''; \
	cleanup() { \
	  if [[ -n "$$watch_pid" ]]; then \
	    kill "$$watch_pid" 2>/dev/null || true; \
	    wait "$$watch_pid" 2>/dev/null || true; \
	  fi; \
	}; \
	trap cleanup EXIT INT TERM; \
	export LD_PRELOAD="$(TRACE_SO)$${LD_PRELOAD:+ $$LD_PRELOAD}"; \
	export X11TRACE_LOG="$(TRACE_LOG)"; \
	printf 'LD_PRELOAD=%s\n' "$$LD_PRELOAD"; \
	printf 'X11TRACE_LOG=%s\n' "$$X11TRACE_LOG"; \
	printf 'TRACE_QQ_LOG=%s\n' "$(TRACE_QQ_LOG)"; \
	if [[ "$(TRACE_MONITOR)" == "1" ]]; then printf '%s\n' 'TRACE_MONITOR=1'; fi; \
	printf '\n'; \
	if [[ "$(TRACE_RESET)" == "1" ]]; then : >"$(TRACE_LOG)"; else touch "$(TRACE_LOG)"; fi; \
	if [[ "$(TRACE_MONITOR)" == "1" ]]; then \
	  printf '%s\n' 'time     event          module             module_offset'; \
	  tail -n 0 -F "$(TRACE_LOG)" 2>/dev/null | jq -rR 'fromjson? | select(.) | $(TRACE_JQ_FILTER)' & \
	  watch_pid=$$!; \
	fi; \
	if [[ "$(TRACE_QQ_LOG)" == "-" ]]; then \
	  "$(QQ_BIN)" $(QQ_ARGS); \
	else \
	  "$(QQ_BIN)" $(QQ_ARGS) >>"$(TRACE_QQ_LOG)" 2>&1; \
	fi

block: $(BLOCK_SO) | $(TMP_DIR)
	@: "$${QQ_X11_TARGET_OFFSET:?set QQ_X11_TARGET_OFFSET to something like 0x5cb0c6b}"
	@export QQ_X11_BLOCK="$${QQ_X11_BLOCK:-1}"; \
	export QQ_X11_TARGET_OFFSET="$$QQ_X11_TARGET_OFFSET"; \
	export QQ_X11_TARGET_MODULE_SUFFIX="$${QQ_X11_TARGET_MODULE_SUFFIX:-/wrapper.node}"; \
	if [[ -n "$${QQ_X11_BLOCK_LOG:-}" ]]; then export QQ_X11_BLOCK_LOG; fi; \
	export QQ_X11_BLOCK_LOG_PATH="$${QQ_X11_BLOCK_LOG_PATH:-$(BLOCK_LOG_PATH)}"; \
	export LD_PRELOAD="$(BLOCK_SO)$${LD_PRELOAD:+ $$LD_PRELOAD}"; \
	printf 'LD_PRELOAD=%s\n' "$$LD_PRELOAD"; \
	printf 'QQ_X11_BLOCK=%s\n' "$$QQ_X11_BLOCK"; \
	printf 'QQ_X11_TARGET_MODULE_SUFFIX=%s\n' "$$QQ_X11_TARGET_MODULE_SUFFIX"; \
	printf 'QQ_X11_TARGET_OFFSET=%s\n' "$$QQ_X11_TARGET_OFFSET"; \
	if [[ -n "$${QQ_X11_BLOCK_LOG:-}" ]]; then printf 'QQ_X11_BLOCK_LOG=%s\n' "$$QQ_X11_BLOCK_LOG"; fi; \
	if [[ -n "$${QQ_X11_BLOCK_LOG:-}" ]]; then printf 'QQ_X11_BLOCK_LOG_PATH=%s\n' "$$QQ_X11_BLOCK_LOG_PATH"; fi; \
	exec "$(QQ_BIN)" $(QQ_ARGS)
clean:
	@rm -f -- "$(TRACE_SO)" "$(BLOCK_SO)" "$(TRACE_LOG)" "$(TRACE_QQ_LOG)" "$(BLOCK_LOG_PATH)"
