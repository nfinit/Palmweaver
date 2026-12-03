# Palmweaver host test harness
#
#   make test         build and run (ASan+UBSan on by default)
#   make test SAN=    build and run without sanitizers
#   make wincheck     compile core against real Win32 headers via mingw-w64
#                     (AlmaLinux 9: dnf install epel-release mingw64-gcc;
#                      skips gracefully if not installed)
#   make appcheck     compile-check the FULL app sources (../src/palmweaver/*.c)
#                     against mingw-w64 Win32 headers, C89 + -Werror
#   make clean
#
# All objects/binaries go under build/ and bin/ -- NEVER inside src/ --
# because the NT4 VM workflow updates by overwriting src/ wholesale from
# the share, and build artifacts must not ride along.
#
# Notes:
#   -fshort-wchar    REQUIRED: 16-bit wchar_t to match CE UTF-16. A wrong
#                    build fails compile via the guard in hostshim.h.
#   -std=c90 -pedantic -Werror
#                    enforces the CE language floor on every change, so
#                    C99-isms are caught here in seconds instead of in the
#                    eVC build minutes later.
#   If your linker emits 2-byte/4-byte wchar_t notes (mainly ARM targets),
#   append "LDFLAGS += -Wl,--no-wchar-size-warning"; safe to silence since
#   the host build never calls glibc wide functions.

CC     ?= cc
WINCC  ?= x86_64-w64-mingw32-gcc
SAN    ?= -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS ?= -O1 -g
CFLAGS += -std=c90 -pedantic -Wall -Wextra -Werror \
          -fshort-wchar $(SAN) \
          -Isrc/core -Ihost -Itest
LDFLAGS += $(SAN)

CORE_SRC = src/core/undo.c
HOST_SRC = host/hostshim.c host/fakeedit.c host/memfile.c
TEST_SRC = test/main.c test/test_harness.c test/test_undo.c

OBJDIR = build
OBJ = $(patsubst %.c,$(OBJDIR)/%.o,$(CORE_SRC) $(HOST_SRC) $(TEST_SRC))
BIN = bin/pwtest

.PHONY: all test wincheck appcheck clean

all: $(BIN)

$(BIN): $(OBJ)
	@mkdir -p bin
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(OBJDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

test: $(BIN)
	./$(BIN)

# Compile-check the portable core against real Win32 headers (mingw-w64).
# pwport.h takes the windows.h branch under _WIN32, so this verifies the
# core's declarations/usage against genuine Win32 signatures without any
# Microsoft tooling. The eVC build in the NT4 VM remains authoritative.
wincheck:
	@if command -v $(WINCC) >/dev/null 2>&1; then \
		mkdir -p $(OBJDIR)/wincheck; \
		for f in $(CORE_SRC); do \
			echo "wincheck: $$f"; \
			$(WINCC) -std=c90 -pedantic -Wall -Wextra -Werror \
				-Isrc/core -c $$f \
				-o $(OBJDIR)/wincheck/$$(basename $$f .c).o || exit 1; \
		done; \
		echo "wincheck: core compiles against real Win32 headers"; \
	else \
		echo "wincheck: $(WINCC) not found" \
		     "(AlmaLinux 9: dnf install epel-release mingw64-gcc) -- skipped"; \
	fi

# Compile-check the real application sources in place (no copies), as C89,
# against desktop Win32 headers. wincheck/cecompat.h is force-included to
# declare CE-only APIs (CommandBar_*) and rename the CE WinMain signature.
# Syntax/type check only -- nothing is linked. VC6 remains authoritative.
APP_SRC  = $(wildcard ../src/palmweaver/*.c)
APPCC   ?= i686-w64-mingw32-gcc
appcheck:
	@if [ -z "$(APP_SRC)" ]; then \
		echo "appcheck: no sources in ../src/palmweaver/ -- skipped"; \
	elif command -v $(APPCC) >/dev/null 2>&1; then \
		for f in $(APP_SRC); do \
			echo "appcheck: $$f"; \
			$(APPCC) -std=c89 -pedantic -Wall -Wextra -Werror \
				-DUNICODE -D_UNICODE -include wincheck/cecompat.h \
				-fsyntax-only $$f || exit 1; \
		done; \
		echo "appcheck: app sources compile clean (C89, -Werror)"; \
	else \
		echo "appcheck: $(APPCC) not found (dnf --enablerepo=crb install mingw32-gcc) -- skipped"; \
	fi

clean:
	rm -rf $(OBJDIR) bin
