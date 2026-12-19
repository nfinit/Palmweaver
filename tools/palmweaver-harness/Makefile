# Palmweaver host test harness
#
#   make test         build and run (ASan+UBSan on by default)
#   make test SAN=    build and run without sanitizers
#   make wincheck     compile the portable core against real Win32 headers
#                     via mingw-w64 (skips gracefully if not installed)
#   make appcheck     compile-check EVERY ../../src/*.c against
#                     mingw-w64 Win32 headers, C89 + -Werror (includes UI
#                     files that cannot run on the host)
#   make clean
#
# The core is built IN PLACE from ../../src (no copies). Objects
# and binaries go under build/ and bin/ here -- never inside src/ -- so the
# sources stay clean (the NT4 VM gets the whole repo; VC6 builds into the
# repo root's bin/ and obj/).
#
# Notes:
#   -fshort-wchar    REQUIRED: 16-bit wchar_t to match CE UTF-16. A wrong
#                    build fails compile via the guard in hostshim.h.
#   -std=c90 -pedantic -Werror
#                    enforces the CE language floor on every change.

APPDIR  = ../../src

CC     ?= cc
WINCC  ?= x86_64-w64-mingw32-gcc
APPCC  ?= i686-w64-mingw32-gcc
SAN    ?= -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS ?= -O1 -g
CFLAGS += -std=c90 -pedantic -Wall -Wextra -Werror \
          -fshort-wchar $(SAN) \
          -I$(APPDIR) -Ihost -Itest
LDFLAGS += $(SAN)

# Portable core modules (host-testable). UI/app-layer files are NOT listed:
# they are only compile-checked by `make appcheck`.
CORE_NAMES = pwutil doc history textio search layout slice settings editops recent cmdline quicknote qnmerge bench/benchcore
CORE_SRC   = $(addprefix $(APPDIR)/,$(addsuffix .c,$(CORE_NAMES)))
HOST_SRC   = host/hostshim.c host/memfile.c
TEST_SRC   = test/main.c test/testutil.c test/test_harness.c test/test_util.c test/test_doc.c \
             test/test_history.c test/test_textio.c \
             test/test_search.c test/test_layout.c \
             test/test_slice.c test/test_settings.c test/test_editops.c \
             test/test_recent.c test/test_cmdline.c test/test_quicknote.c \
             test/test_qnmerge.c test/test_bench.c

OBJDIR = build
OBJ = $(addprefix $(OBJDIR)/core/,$(addsuffix .o,$(CORE_NAMES))) \
      $(patsubst %.c,$(OBJDIR)/%.o,$(HOST_SRC) $(TEST_SRC))
BIN = bin/pwtest

.PHONY: all test mergetest wincheck appcheck clean

all: $(BIN)

$(BIN): $(OBJ)
	@mkdir -p bin
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(OBJDIR)/core/%.o: $(APPDIR)/%.c $(wildcard $(APPDIR)/*.h $(APPDIR)/bench/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJDIR)/%.o: %.c $(wildcard host/*.h test/*.h $(APPDIR)/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

test: $(BIN)
	./$(BIN)

# Core against real Win32 headers: pwport.h takes the <windows.h> branch.
wincheck:
	@if command -v $(WINCC) >/dev/null 2>&1; then \
		for f in $(CORE_SRC); do \
			echo "wincheck: $$f"; \
			$(WINCC) -std=c90 -pedantic -Wall -Wextra -Werror \
				-DUNICODE -D_UNICODE -I$(APPDIR) -I$(APPDIR)/bench \
				-include wincheck/cecompat.h \
				-fsyntax-only $$f || exit 1; \
		done; \
		echo "wincheck: core compiles against real Win32 headers"; \
	else \
		echo "wincheck: $(WINCC) not found -- skipped"; \
	fi

# Every app source in place, as C89, against desktop Win32 headers.
# wincheck/cecompat.h declares CE-only APIs and renames CE's WinMain.
# Syntax/type check only -- nothing is linked. VC6 remains authoritative.
APP_SRC = $(wildcard $(APPDIR)/*.c $(APPDIR)/setup/*.c $(APPDIR)/bench/*.c)
APP_RC  = $(wildcard $(APPDIR)/*.rc $(APPDIR)/bench/*.rc)
APPRC  ?= i686-w64-mingw32-windres
appcheck:
	@if [ -z "$(APP_SRC)" ]; then \
		echo "appcheck: no sources in $(APPDIR)/ -- skipped"; \
	elif command -v $(APPCC) >/dev/null 2>&1; then \
		for f in $(APP_SRC); do \
			echo "appcheck: $$f"; \
			for cfg in -DNDEBUG -DDEBUG -D_DEBUG; do \
				$(APPCC) -std=c89 -pedantic -Wall -Wextra -Werror \
					-DUNICODE -D_UNICODE $$cfg -I$(APPDIR) -I$(APPDIR)/bench \
					-include wincheck/cecompat.h \
					-fsyntax-only $$f || exit 1; \
			done; \
		done; \
		echo "appcheck: app sources compile clean (C89, -Werror; release and debug)"; \
		if command -v $(APPRC) >/dev/null 2>&1; then \
			for r in $(APP_RC); do \
				echo "appcheck: $$r"; \
				$(APPRC) -I$(APPDIR) -I$(APPDIR)/bench $$r -o /dev/null || exit 1; \
			done; \
			echo "appcheck: resource scripts compile"; \
		fi; \
	else \
		echo "appcheck: $(APPCC) not found (dnf --enablerepo=crb install mingw32-gcc) -- skipped"; \
	fi

clean:
	rm -rf $(OBJDIR) bin

# Manage Quick Notes' file work (it deletes notes) and safe save, for real,
# against a pretend file system: mergedlg.c up to its dialog, and fileio.c.
MT_CORE = pwutil doc history textio search settings quicknote qnmerge fileio
MT_FLAGS = -O1 -g -std=c90 -Wall -Wextra -Wno-unused-function -fshort-wchar $(SAN) \
           -Imergetest -Ihost -I$(OBJDIR) -I$(APPDIR)
mergetest:
	@mkdir -p $(OBJDIR) bin
	@sed '/^\/\* ---- the dialog ---/,$$d' $(APPDIR)/mergedlg.c > $(OBJDIR)/mergepart.inc
	@$(CC) $(MT_FLAGS) mergetest/mergetest.c $(addprefix $(APPDIR)/,$(addsuffix .c,$(MT_CORE))) \
		$(HOST_SRC) -o bin/mergetest
	@./bin/mergetest
