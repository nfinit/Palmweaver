/*
 * textio.h - Decode files into a PwDoc and encode a PwDoc back to bytes.
 *
 * The app layer owns files (CreateFileW, temp file + rename for safe save)
 * and passes read/write callbacks. Everything here is portable and tested
 * on the host.
 *
 * Load:
 *   - Detects UTF-16 LE (BOM), UTF-8 (BOM), UTF-8 without BOM (strict
 *     validation pass over the whole file), otherwise the ANSI code page.
 *     Pure ASCII without a BOM counts as ANSI, as in 0.3.
 *   - Converts CRLF, LF and lone CR to L'\n' and counts each style, so the
 *     file can be saved back the way it came.
 *   - Invalid UTF-8 bytes become U+DC80-U+DCFF ("surrogate escapes") and
 *     are written back as the same raw bytes when saved as UTF-8, so a
 *     damaged file survives an open/save round trip unchanged.
 *   - Decodes straight into the buffer the document adopts: one output
 *     allocation, no scratch copy kept afterwards (fixes 0.3's A6).
 *   - All or nothing: on any error the document is unchanged.
 *
 * Save writes in any encoding and newline style. Text_CountUnencodable
 * tells the app beforehand whether an encoding would lose characters
 * (decision 2026-11-27: warn and offer UTF-8 for ANSI files).
 */
#ifndef TEXTIO_H
#define TEXTIO_H

#include "doc.h"

#define PW_ENC_UTF16LE 1   /* written with a BOM */
#define PW_ENC_UTF8BOM 2
#define PW_ENC_UTF8    3   /* no BOM */
#define PW_ENC_ACP     4   /* device ANSI code page */

/* A NUL in the file, as the document holds it: an EDIT control's text
 * would end at a real one. Not after a high surrogate (then it is the pair's
 * second half). Saved as NUL in every encoding. */
#define PW_NUL_MARK 0xDC00

#define PW_NL_CRLF 1
#define PW_NL_LF   2
#define PW_NL_CR   3

typedef struct PwTextInfo {
    int encoding;     /* PW_ENC_* detected */
    int newline;      /* PW_NL_* to save with: the most common style, or
                         PW_NL_CRLF when the file had no line breaks */
    int noNewlines;   /* 1 if the file had no line breaks at all */
    int mixed;        /* 1 if more than one newline style was found */
    int crlfCount;
    int lfCount;
    int crCount;
    int badBytes;     /* undecodable bytes (escaped, or replaced by
                         U+FFFD) and NULs (PW_NUL_MARK) */
} PwTextInfo;

/* Read up to `want` bytes into buf; *got = 0 at end of file.
 * Return PW_OK or PW_EIO. Short reads are fine. */
typedef int (*PwReadFn)(void *ctx, void *buf, int want, int *got);
/* Go back to the start of the file. PW_OK or PW_EIO. */
typedef int (*PwRewindFn)(void *ctx);
/* Write all n bytes. PW_OK or PW_EIO. */
typedef int (*PwWriteFn)(void *ctx, const void *buf, int n);

/* Load a file of fileBytes bytes (from GetFileSize) into doc, replacing
 * its content. The app enforces its own maximum size before calling.
 * PW_OK, PW_ENOMEM, PW_EIO (read failed, or the file grew while loading)
 * or PW_EINVAL. info may be NULL. */
int Text_Load(PwDoc *doc, int fileBytes, PwReadFn readFn,
              PwRewindFn rewindFn, void *ctx, PwTextInfo *info);

/* Write the document. PW_OK, PW_EIO, PW_ENOMEM or PW_EINVAL.
 * Characters the encoding cannot hold are written as the code page's
 * default char (ANSI) or U+FFFD (UTF-8, unpaired surrogates). */
int Text_Save(const PwDoc *doc, int encoding, int newline,
              PwWriteFn writeFn, void *ctx);

/* How many characters would be lost saving in this encoding (0 = none).
 * -1 if memory ran out while checking. */
int Text_CountUnencodable(const PwDoc *doc, int encoding);

/* Ready-made callbacks over a Win32 file HANDLE (pass it as ctx):
 * ReadFile, SetFilePointer(0, FILE_BEGIN) and WriteFile. */
int Text_HandleRead(void *hFile, void *buf, int want, int *got);
int Text_HandleRewind(void *hFile);
int Text_HandleWrite(void *hFile, const void *buf, int n);

/* Encoding indicated by a byte order mark at the start of b, or 0.
 * *bomLen receives the BOM size. Exposed for tests and file sniffing. */
int Text_SniffBom(const unsigned char *b, int n, int *bomLen);

#endif /* TEXTIO_H */
