/*
 * cmdline.h - What Palmweaver was started with (portable).
 *
 * CE gives WinMain the arguments only, not the program's name. Explorer
 * (CE 2.11 and later) or a shell opens a file by passing its path, quoted
 * or not: an association may use a bare %1, so a path with spaces can
 * arrive unquoted. The rules:
 *   - "quoted" is one path, as written (a missing closing quote ends it
 *     at the end of the line);
 *   - unquoted, a path runs to the end of the line, or to a space before
 *     a '/' ('/' can't be in a CE file name); trailing spaces are cut;
 *   - a word starting with '/' or '-' is a switch (Cmd_HasSwitch), and
 *     no part of a path: /quicknote starts a Quick Note window (0.3);
 *   - the first path is the one; anything after it is ignored;
 *   - CE has no current folder: a path not starting with '\' is taken
 *     from the root.
 */
#ifndef CMDLINE_H
#define CMDLINE_H

#include "pwport.h"

/* The file to open, into out (cap chars, NUL included): "" if none.
 * PW_OK; PW_ETOOBIG if the path doesn't fit (out is ""); PW_EINVAL if
 * out is NULL or cap < 2. cmd may be NULL. */
int Cmd_FilePath(const wchar_t *cmd, wchar_t *out, int cap);

/* 1 if the switch "/name" or "-name" (ASCII case ignored) is given, as a
 * word of its own. Words inside a path are not switches: in a bare path
 * only "/" starts one (see above), so "\a.txt -name" has none. */
int Cmd_HasSwitch(const wchar_t *cmd, const wchar_t *name);

#endif /* CMDLINE_H */
