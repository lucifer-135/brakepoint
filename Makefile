# Build and test entry points. Run inside WSL Ubuntu.
#   make host-test   build and run the host unit tests (gcc) and the dashboard bridge tests (python3)
#   make target      build the QNX 8.0 x86_64 programs (needs qnxsdp-env.sh sourced)
#   make dataset     generate the AI training data on the host

COMMON_SRC := $(wildcard common/*.c)
COMMON_HDR := $(wildcard common/*.h)

HOST_CC     ?= gcc
HOST_CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -D_DEFAULT_SOURCE -Icommon -Itests/host
HOST_TESTS  := $(patsubst tests/host/%.c,build/host/%,$(wildcard tests/host/test_*.c))

QCC           ?= qcc
TARGET_CFLAGS := -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -Icommon -Iqnx
# QNX-only helpers and message definitions, linked into every target program.
QNX_SRC       := $(wildcard qnx/*.c)
QNX_HDR       := $(wildcard qnx/*.h)
PROGRAMS      := $(notdir $(wildcard src/*))
TARGET_BINS   := $(addprefix build/x86_64/,$(PROGRAMS))

.PHONY: host-test target dataset model clean
.SECONDEXPANSION:

host-test: $(HOST_TESTS)
	@fail=0; for t in $(HOST_TESTS); do ./$$t || fail=1; done; \
	python3 -m unittest discover -s tests/host -p 'test_*.py' || fail=1; exit $$fail

build/host/test_%: tests/host/test_%.c $(COMMON_SRC) $(COMMON_HDR) $(wildcard tests/host/*.h)
	@mkdir -p build/host
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $< $(COMMON_SRC) -lm

target: $(TARGET_BINS)

build/x86_64/%: $$(wildcard src/%/*.c) $(COMMON_SRC) $(COMMON_HDR) $(QNX_SRC) $(QNX_HDR)
	@mkdir -p build/x86_64
	$(QCC) $(TARGET_CFLAGS) -o $@ $(wildcard src/$*/*.c) $(COMMON_SRC) $(QNX_SRC) -lm -lsocket -lsecpol

# The generator needs only the sensor model and the features, so it can be
# built before weights.h exists.
build/host/gen_dataset: tools/gen_dataset.c common/odo_features.c common/sensor.c common/odo_features.h common/sensor.h
	@mkdir -p build/host
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $< common/odo_features.c common/sensor.c -lm

dataset: build/host/gen_dataset
	./build/host/gen_dataset > build/dataset.csv

model: dataset
	python3 tools/train_mlp.py build/dataset.csv

clean:
	rm -rf build
