# Build and test entry points. Run inside WSL Ubuntu.
#   make host-test   build and run the host unit tests (gcc)
#   make target      build the QNX 8.0 x86_64 programs (needs qnxsdp-env.sh sourced)
#   make dataset     generate the AI training data on the host

COMMON_SRC := $(wildcard common/*.c)
COMMON_HDR := $(wildcard common/*.h)

HOST_CC     ?= gcc
HOST_CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -D_DEFAULT_SOURCE -Icommon -Itests/host
HOST_TESTS  := $(patsubst tests/host/%.c,build/host/%,$(wildcard tests/host/test_*.c))

QCC           ?= qcc
TARGET_CFLAGS := -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Icommon
PROGRAMS      := $(notdir $(wildcard src/*))
TARGET_BINS   := $(addprefix build/x86_64/,$(PROGRAMS))

.PHONY: host-test target dataset clean
.SECONDEXPANSION:

host-test: $(HOST_TESTS)
	@fail=0; for t in $(HOST_TESTS); do ./$$t || fail=1; done; exit $$fail

build/host/test_%: tests/host/test_%.c $(COMMON_SRC) $(COMMON_HDR) $(wildcard tests/host/*.h)
	@mkdir -p build/host
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $< $(COMMON_SRC) -lm

target: $(TARGET_BINS)

build/x86_64/%: $$(wildcard src/%/*.c) $(COMMON_SRC) $(COMMON_HDR)
	@mkdir -p build/x86_64
	$(QCC) $(TARGET_CFLAGS) -o $@ $(wildcard src/$*/*.c) $(COMMON_SRC) -lm -lsocket

build/host/gen_dataset: tools/gen_dataset.c $(COMMON_SRC) $(COMMON_HDR)
	@mkdir -p build/host
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $< $(COMMON_SRC) -lm

dataset: build/host/gen_dataset
	./build/host/gen_dataset > build/dataset.csv

clean:
	rm -rf build
