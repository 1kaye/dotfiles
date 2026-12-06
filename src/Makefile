MUSL_CC := $(shell command -v musl-gcc 2>/dev/null)

ifneq ($(strip $(MUSL_CC)),)
  CC      := $(MUSL_CC)
  LDFLAGS := -static -s -flto -Wl,--gc-sections
else
  CC      := gcc
  LDFLAGS := -s -flto -Wl,--gc-sections -Wl,--as-needed
endif

CFLAGS  := -Os -flto -pipe \
           -ffunction-sections -fdata-sections \
           -fno-asynchronous-unwind-tables -fno-unwind-tables \
           -Wall -Wextra -Wshadow -Wstrict-prototypes
LDLIBS  := -lm

BINDIR  := ../bin/.local/bin
HDRS    := $(wildcard *.h)
SOURCES := $(wildcard *.c)
TARGETS := $(patsubst %.c,%,$(SOURCES))
BINS    := $(addprefix $(BINDIR)/,$(TARGETS))

.PHONY: all clean $(TARGETS)

all: $(BINS)

$(TARGETS): %: $(BINDIR)/%

$(BINDIR):
	@mkdir -p "$@"

$(BINDIR)/%: %.c $(HDRS) | $(BINDIR)
	$(CC) $(CFLAGS) $< $(LDFLAGS) -o "$@.new" $(LDLIBS)
	@chmod 0755 "$@.new"
	@mv -f "$@.new" "$@"

clean:
	rm -f $(BINS)
