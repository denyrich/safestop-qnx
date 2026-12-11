CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=c11 -Isrc
LDFLAGS ?= -pthread -lm

POSIX_SRC = src/main.c src/channel_posix.c
QNX_SRC   = src/main.c src/channel_qnx.c

.PHONY: all qnx clean test demo

all: safestop

safestop: $(POSIX_SRC) src/*.h
	$(CC) $(CFLAGS) -o $@ $(POSIX_SRC) $(LDFLAGS)

# Real QNX 8.0 build. Requires the QNX SDP 8.0 toolchain on PATH:
#   source ~/qnx800/qnxsdp-env.sh   (or your SDP install path)
#   make qnx
# Produces an x86_64 Neutrino binary; package/run it with mkqnximage
# --type=qemu --arch=x86_64 (see README) or copy it to a QNX target.
qnx:
	@if ! command -v qcc >/dev/null 2>&1; then \
		echo "ERROR: qcc not found. Install QNX SDP 8.0 via a free myQNX"; \
		echo "account (qnx.com/getqnx) — see README 'Blocker' section."; \
		exit 1; fi
	qcc -Vgcc_ntox86_64 -O2 -Wall -Wextra -std=c11 -Isrc \
		-o safestop-qnx $(QNX_SRC) -lsocket

test: safestop
	./scripts/smoke_test.sh

demo: safestop
	./scripts/demo.sh

clean:
	rm -f safestop safestop-qnx log.csv log-*.csv
