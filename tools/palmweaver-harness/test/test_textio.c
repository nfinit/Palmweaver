/*
 * test_textio.c - textio.c: encoding detection, decoding, newline styles,
 * saving, and byte-exact round trips. Files are in-memory (memfile.c) and
 * go through the same HANDLE callbacks the app will use.
 */
#include <stdlib.h>
#include <string.h>
#include "testutil.h"
#include "textio.h"
#include "memfile.h"

/* Load bytes into d. maxRead > 0 forces short reads. */
static int LoadBytes(PwDoc *d, const void *bytes, int n, int maxRead, PwTextInfo *info)
{
    HANDLE h = MemFile_OpenRead(bytes, (DWORD)n);
    int st;
    if (maxRead > 0) MemFile_SetMaxRead(h, (DWORD)maxRead);
    st = Text_Load(d, n, Text_HandleRead, Text_HandleRewind, h, info);
    CloseHandle(h);
    return st;
}

/* Save d and compare with the expected bytes. */
static int SavesAs(PwDoc *d, int enc, int nl, const void *want, int wantLen)
{
    HANDLE h = MemFile_CreateWrite();
    int ok;
    int st = Text_Save(d, enc, nl, Text_HandleWrite, h);
    ok = (st == PW_OK && (int)MemFile_Size(h) == wantLen &&
          memcmp(MemFile_DataPtr(h), want, (size_t)wantLen) == 0);
    if (!ok) {
        int i, n = (int)MemFile_Size(h);
        fprintf(stderr, "  save: status %d, %d bytes (want %d):", st, n, wantLen);
        for (i = 0; i < n && i < 24; i++) fprintf(stderr, " %02X", MemFile_DataPtr(h)[i]);
        fprintf(stderr, "\n");
    }
    CloseHandle(h);
    return ok;
}

/* Load then save in the detected encoding/newline style: bytes identical. */
static int RoundTrips(const void *bytes, int n)
{
    PwDoc d;
    PwTextInfo info;
    int ok;
    Doc_Init(&d);
    ok = (LoadBytes(&d, bytes, n, 0, &info) == PW_OK) &&
         SavesAs(&d, info.encoding, info.newline, bytes, n);
    Doc_Free(&d);
    return ok;
}

void suite_text_sniff(void)
{
    static const unsigned char u16[] = { 0xFF, 0xFE, 'a', 0 };
    static const unsigned char u8[] = { 0xEF, 0xBB, 0xBF, 'a' };
    static const unsigned char be[] = { 0xFE, 0xFF, 0, 'a' };
    int bom;

    CHECK_EQ_INT(Text_SniffBom(u16, 4, &bom), PW_ENC_UTF16LE);
    CHECK_EQ_INT(bom, 2);
    CHECK_EQ_INT(Text_SniffBom(u8, 4, &bom), PW_ENC_UTF8BOM);
    CHECK_EQ_INT(bom, 3);
    CHECK_EQ_INT(Text_SniffBom(u8, 2, &bom), 0);    /* truncated BOM */
    CHECK_EQ_INT(Text_SniffBom(be, 4, &bom), 0);    /* UTF-16 BE: unsupported */
    CHECK_EQ_INT(bom, 0);
}

void suite_text_load(void)
{
    PwDoc d;
    PwTextInfo info;

    Doc_Init(&d);

    { /* UTF-16 LE, CRLF */
        static const unsigned char f[] = { 0xFF, 0xFE, 'a', 0, '\r', 0, '\n', 0, 0xE9, 0 };
        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"a\n\x00E9");
        CHECK_EQ_INT(info.encoding, PW_ENC_UTF16LE);
        CHECK_EQ_INT(info.newline, PW_NL_CRLF);
        CHECK_EQ_INT(info.crlfCount, 1);
        CHECK_EQ_INT(info.mixed, 0);
    }
    { /* UTF-8 BOM with 2-, 3- and 4-byte sequences; LF */
        static const unsigned char f[] = { 0xEF, 0xBB, 0xBF, 0xC3, 0xA9, '\n',
            0xE4, 0xB8, 0xAD, 0xF0, 0x9D, 0x84, 0x9E };
        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"\x00E9\n\x4E2D\xD834\xDD1E");
        CHECK_EQ_INT(info.encoding, PW_ENC_UTF8BOM);
        CHECK_EQ_INT(info.newline, PW_NL_LF);
        CHECK_EQ_INT(info.badBytes, 0);
    }
    { /* BOM-less valid UTF-8 */
        static const unsigned char f[] = { 'c', 'a', 'f', 0xC3, 0xA9 };
        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"caf\x00E9");
        CHECK_EQ_INT(info.encoding, PW_ENC_UTF8);
    }
    { /* BOM-less, not valid UTF-8 (cp1252 e-acute): ANSI */
        static const unsigned char f[] = { 'c', 'a', 'f', 0xE9, '!' };
        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"caf\x00E9!");
        CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
    }
    { /* Pure ASCII without BOM counts as ANSI (as in 0.3) */
        static const char f[] = "plain\r\ntext\r\n";
        CHECK_EQ_INT(LoadBytes(&d, f, 13, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"plain\ntext\n");
        CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
        CHECK_EQ_INT(Doc_LineCount(&d), 3);
    }
    { /* Mixed newlines: majority wins, flagged */
        static const char f[] = "a\r\nb\nc\rd\ne";
        CHECK_EQ_INT(LoadBytes(&d, f, 10, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"a\nb\nc\nd\ne");
        CHECK_EQ_INT(info.crlfCount, 1);
        CHECK_EQ_INT(info.lfCount, 2);
        CHECK_EQ_INT(info.crCount, 1);
        CHECK_EQ_INT(info.newline, PW_NL_LF);
        CHECK_EQ_INT(info.mixed, 1);
    }
    { /* Classic Mac CR, trailing CR */
        static const char f[] = "x\ry\r";
        CHECK_EQ_INT(LoadBytes(&d, f, 4, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"x\ny\n");
        CHECK_EQ_INT(info.newline, PW_NL_CR);
    }
    { /* No newlines at all: default CRLF, flagged */
        CHECK_EQ_INT(LoadBytes(&d, "abc", 3, 0, &info), PW_OK);
        CHECK_EQ_INT(info.noNewlines, 1);
        CHECK_EQ_INT(info.newline, PW_NL_CRLF);
    }
    { /* Empty file */
        CHECK_EQ_INT(LoadBytes(&d, "", 0, 0, &info), PW_OK);
        CHECK_EQ_INT(Doc_Length(&d), 0);
        CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
    }
    { /* UTF-16 odd trailing byte becomes U+FFFD */
        static const unsigned char f[] = { 0xFF, 0xFE, 'a', 0, 'b' };
        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_WSTR(DocText(&d), L"a\xFFFD");
        CHECK_EQ_INT(info.badBytes, 1);
    }
    { /* NUL bytes survive (0.3's NUL-terminated buffers cut the file),
       * as a mark: an EDIT control's text would end at a real one. */
        static const unsigned char f[] = { 0xFF, 0xFE, 'a', 0, 0, 0, 'b', 0 };
        static const unsigned char a[] = { 'x', 0, 'y', '\r', '\n', 0, 0xE9 };
        static const unsigned char u[] = { 0xC3, 0xA9, 0, 'z' };
        static const unsigned char n[] = { 'H', 0, 'i', 0 };   /* UTF-16, no BOM */
        static const unsigned char p[] = { 0xF0, 0x90, 0x80, 0x80, 0 };   /* U+10000 = D800 DC00 */
        static const unsigned char h[] = { 0xFF, 0xFE, 0, 0xD8, 0, 0, 'b', 0 };   /* D800, NUL */
        int i;

        CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
        CHECK_EQ_INT(Doc_Length(&d), 3);
        CHECK_EQ_INT(Doc_CharAt(&d, 1), PW_NUL_MARK);
        CHECK_EQ_INT(Doc_CharAt(&d, 2), L'b');
        CHECK_EQ_INT(info.badBytes, 1);
        CHECK(SavesAs(&d, PW_ENC_UTF16LE, PW_NL_CRLF, f, sizeof f));
        CHECK_EQ_INT(LoadBytes(&d, a, sizeof a, 0, &info), PW_OK);
        CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
        CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_ACP), 0);
        CHECK(SavesAs(&d, PW_ENC_ACP, PW_NL_CRLF, a, sizeof a));
        CHECK_EQ_INT(LoadBytes(&d, u, sizeof u, 0, &info), PW_OK);
        CHECK_EQ_INT(info.encoding, PW_ENC_UTF8);   /* a NUL doesn't make it ANSI */
        CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_UTF8), 0);
        CHECK(SavesAs(&d, PW_ENC_UTF8, PW_NL_CRLF, u, sizeof u));
        CHECK_EQ_INT(LoadBytes(&d, n, sizeof n, 0, &info), PW_OK);
        CHECK(SavesAs(&d, info.encoding, PW_NL_CRLF, n, sizeof n));
        for (i = 0; i < Doc_Length(&d); i++) CHECK(Doc_CharAt(&d, i) != 0);
        CHECK_EQ_INT(LoadBytes(&d, p, sizeof p, 0, &info), PW_OK);
        CHECK_EQ_INT(Doc_Length(&d), 3);   /* the pair, then the mark */
        CHECK(SavesAs(&d, PW_ENC_UTF8, PW_NL_CRLF, p, sizeof p));
        CHECK_EQ_INT(LoadBytes(&d, h, sizeof h, 0, &info), PW_OK);
        CHECK_EQ_INT(Doc_CharAt(&d, 1), 0xFFFD);   /* a mark would make a pair */
    }
    { /* The file ends before its size says: refused, the document kept. */
        HANDLE h = MemFile_OpenRead("ab", 2);
        CHECK_EQ_INT(LoadBytes(&d, "keep", 4, 0, &info), PW_OK);
        CHECK_EQ_INT(Text_Load(&d, 10, Text_HandleRead, Text_HandleRewind, h, &info), PW_EIO);
        CHECK_EQ_WSTR(DocText(&d), L"keep");
        CloseHandle(h);
    }
    Doc_Free(&d);
}

/* Invalid UTF-8 keeps its exact bytes through load and save. */
void suite_text_badutf8(void)
{
    static const unsigned char f[] = { 0xEF, 0xBB, 0xBF, 'a', 0xFF, 'b',
        0xC3, '(', 0xE0, 0x80, 0xAF, 0xED, 0xA0, 0x80, 'z', 0xC3 };
    PwDoc d;
    PwTextInfo info;

    Doc_Init(&d);
    CHECK_EQ_INT(LoadBytes(&d, f, sizeof f, 0, &info), PW_OK);
    CHECK_EQ_INT(info.encoding, PW_ENC_UTF8BOM);
    /* FF; C3 cut short; E0 80 AF overlong; ED A0 80 surrogate; final C3 */
    CHECK_EQ_INT(info.badBytes, 9);
    CHECK_EQ_INT(Doc_CharAt(&d, 1), 0xDCFF);
    CHECK_EQ_INT(Doc_CharAt(&d, 3), 0xDCC3);
    CHECK_EQ_INT(Doc_CharAt(&d, 4), L'(');
    CHECK(SavesAs(&d, PW_ENC_UTF8BOM, PW_NL_LF, f, sizeof f));
    CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_UTF8BOM), 0);
    Doc_Free(&d);

    /* BOM-less with a bad byte is not UTF-8: the validator rejects it. */
    CHECK(RoundTrips("caf\xE9 au lait \xC3\xA9", 16));
}

void suite_text_save(void)
{
    PwDoc d;

    DocFromString(&d, L"a\n\x00E9\x4E2D\xD834\xDD1E");

    { static const unsigned char w[] = { 0xFF, 0xFE, 'a', 0, '\r', 0, '\n', 0,
          0xE9, 0, 0x2D, 0x4E, 0x34, 0xD8, 0x1E, 0xDD };
      CHECK(SavesAs(&d, PW_ENC_UTF16LE, PW_NL_CRLF, w, sizeof w)); }
    { static const unsigned char w[] = { 'a', '\n', 0xC3, 0xA9, 0xE4, 0xB8, 0xAD,
          0xF0, 0x9D, 0x84, 0x9E };
      CHECK(SavesAs(&d, PW_ENC_UTF8, PW_NL_LF, w, sizeof w)); }
    { static const unsigned char w[] = { 0xEF, 0xBB, 0xBF, 'a', '\r', 0xC3, 0xA9,
          0xE4, 0xB8, 0xAD, 0xF0, 0x9D, 0x84, 0x9E };
      CHECK(SavesAs(&d, PW_ENC_UTF8BOM, PW_NL_CR, w, sizeof w)); }

    /* ANSI: U+4E2D and the surrogate pair don't fit (host ACP = Latin-1). */
    CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_ACP), 3);
    CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_UTF16LE), 0);
    CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_UTF8), 0);
    { static const unsigned char w[] = { 'a', '\r', '\n', 0xE9, '?', '?', '?' };
      CHECK(SavesAs(&d, PW_ENC_ACP, PW_NL_CRLF, w, sizeof w)); }

    /* Unpaired surrogates: U+FFFD in UTF-8, and counted as lost. */
    Doc_Replace(&d, 0, Doc_Length(&d), L"\xD800x\xDC01", 3);
    CHECK_EQ_INT(Text_CountUnencodable(&d, PW_ENC_UTF8), 2);
    { static const unsigned char w[] = { 0xEF, 0xBF, 0xBD, 'x', 0xEF, 0xBF, 0xBD };
      CHECK(SavesAs(&d, PW_ENC_UTF8, PW_NL_LF, w, sizeof w)); }
    /* High surrogate at the very end. */
    Doc_Replace(&d, 0, Doc_Length(&d), L"y\xDBFF", 2);
    { static const unsigned char w[] = { 'y', 0xEF, 0xBF, 0xBD };
      CHECK(SavesAs(&d, PW_ENC_UTF8, PW_NL_LF, w, sizeof w)); }

    CHECK_EQ_INT(Text_Save(&d, 9, PW_NL_LF, Text_HandleWrite, NULL), PW_EINVAL);
    CHECK_EQ_INT(Text_Save(&d, PW_ENC_UTF8, 0, Text_HandleWrite, NULL), PW_EINVAL);
    Doc_Free(&d);
}

/* Build a file whose interesting bytes straddle the 4096-byte read
 * chunk, in every encoding, with odd short reads on top. */
void suite_text_boundaries(void)
{
    enum { N = 8200 };
    static unsigned char f[N];
    PwDoc d;
    PwTextInfo info;
    int i, at;

    Doc_Init(&d);

    /* CRLF split across the chunk boundary (ANSI). */
    for (i = 0; i < N; i++) f[i] = 'x';
    f[4095] = '\r';
    f[4096] = '\n';
    CHECK_EQ_INT(LoadBytes(&d, f, N, 0, &info), PW_OK);
    CHECK_EQ_INT(info.crlfCount, 1);
    CHECK_EQ_INT(info.crCount, 0);
    CHECK_EQ_INT(Doc_Length(&d), N - 1);
    CHECK(RoundTrips(f, N));

    /* UTF-8 multi-byte sequences at every offset around the boundary. */
    for (at = 4092; at <= 4096; at++) {
        for (i = 0; i < N; i++) f[i] = 'y';
        f[0] = 0xEF; f[1] = 0xBB; f[2] = 0xBF;
        f[at] = 0xF0; f[at + 1] = 0x9D; f[at + 2] = 0x84; f[at + 3] = 0x9E;
        CHECK_EQ_INT(LoadBytes(&d, f, N, 7, &info), PW_OK);
        CHECK_EQ_INT(info.badBytes, 0);
        CHECK_EQ_INT(Doc_CharAt(&d, at - 3), 0xD834);
        CHECK_EQ_INT(Doc_CharAt(&d, at - 2), 0xDD1E);
        CHECK(RoundTrips(f, N));
    }

    /* Same without a BOM: the validation pass must accept it. */
    for (i = 0; i < N; i++) f[i] = 'y';
    f[4095] = 0xC3; f[4096] = 0xA9;
    CHECK_EQ_INT(LoadBytes(&d, f, N, 0, &info), PW_OK);
    CHECK_EQ_INT(info.encoding, PW_ENC_UTF8);
    CHECK(RoundTrips(f, N));

    /* A bad byte far past the first chunk sends the whole file to ANSI. */
    f[8000] = 0xFF;
    CHECK_EQ_INT(LoadBytes(&d, f, N, 0, &info), PW_OK);
    CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
    CHECK_EQ_INT(Doc_CharAt(&d, 4095), 0x00C3);
    CHECK(RoundTrips(f, N));

    /* Fake-DBCS ANSI: a double-byte char split by the chunk boundary is
     * carried into the next chunk instead of being corrupted. */
    HostShim_SetAcpMode(PW_ACP_FAKEDBCS);
    for (i = 0; i < N; i++) f[i] = 'A';
    f[4095] = 0x82;
    f[4096] = 0x60;
    CHECK_EQ_INT(LoadBytes(&d, f, N, 0, &info), PW_OK);
    CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
    CHECK_EQ_INT(Doc_Length(&d), N - 1);
    CHECK_EQ_INT(Doc_CharAt(&d, 4094), L'A');
    CHECK((int)Doc_CharAt(&d, 4095) >= 0x3000);
    CHECK_EQ_INT(Doc_CharAt(&d, 4096), L'A');
    CHECK_EQ_INT(info.badBytes, 0);
    CHECK(RoundTrips(f, N));
    /* Lead byte as the very last byte of the file. */
    f[N - 1] = 0x82;
    CHECK_EQ_INT(LoadBytes(&d, f, N, 0, &info), PW_OK);
    CHECK_EQ_INT(info.badBytes, 1);
    HostShim_SetAcpMode(PW_ACP_IDENTITY);

    Doc_Free(&d);
}

/* Load never leaves a half-loaded document. */
static int g_failAfterReads = -1;
static int FailingRead(void *ctx, void *buf, int want, int *got)
{
    if (g_failAfterReads == 0) return PW_EIO;
    if (g_failAfterReads > 0) g_failAfterReads--;
    return Text_HandleRead(ctx, buf, want, got);
}

static int g_failAfterWrites = -1;
static int FailingWrite(void *ctx, const void *buf, int n)
{
    if (g_failAfterWrites == 0) return PW_EIO;
    if (g_failAfterWrites > 0) g_failAfterWrites--;
    return Text_HandleWrite(ctx, buf, n);
}

void suite_text_failures(void)
{
    enum { N = 10000 };
    static unsigned char f[N];
    PwDoc d;
    PwTextInfo info;
    HANDLE h;
    int i, k, st;

    for (i = 0; i < N; i++) f[i] = (unsigned char)((i % 61 == 60) ? '\n' : 'a' + i % 26);
    DocFromString(&d, L"original");

    /* Read errors at every stage: ASCII is read once (BOM sniff, then 3
     * chunks, the last one ending on an empty read); with a non-UTF-8 byte near the end the ANSI fallback reads
     * it all again. */
    for (i = 0; i < 2; i++) {
        if (i == 1) f[N - 10] = 0xE9;
        for (k = 0; k < 12; k++) {
            h = MemFile_OpenRead(f, N);
            g_failAfterReads = k;
            st = Text_Load(&d, N, FailingRead, Text_HandleRewind, h, &info);
            g_failAfterReads = -1;
            CloseHandle(h);
            if (st == PW_OK) break;
            CHECK_EQ_INT(st, PW_EIO);
            CHECK_EQ_WSTR(DocText(&d), L"original");
        }
        CHECK_EQ_INT(k, i == 0 ? 5 : 9);
        CHECK_EQ_INT(info.encoding, PW_ENC_ACP);
        CHECK_EQ_INT(Doc_Length(&d), N);
        CHECK(PW_DOC_AT(&d, N - 10) == (i == 0 ? L'a' + (N - 10) % 26 : 0xE9));
        Doc_Replace(&d, 0, Doc_Length(&d), L"original", 8);
    }
    f[N - 10] = (unsigned char)('a' + (N - 10) % 26);

    /* Out of memory at every allocation. */
    for (k = 0; k < 8; k++) {
        h = MemFile_OpenRead(f, N);
        HostShim_FailAllocAfter(k);
        st = Text_Load(&d, N, Text_HandleRead, Text_HandleRewind, h, &info);
        HostShim_FailAllocAfter(-1);
        CloseHandle(h);
        if (st == PW_OK) {
            CHECK_EQ_INT(Doc_Length(&d), N);
            break;
        }
        CHECK_EQ_INT(st, PW_ENOMEM);
        CHECK_EQ_WSTR(DocText(&d), L"original");
    }
    CHECK(k < 8);   /* eventually enough allocations succeed */

    /* The file grew after its size was taken: refuse, keep the doc. */
    Doc_Replace(&d, 0, Doc_Length(&d), L"original", 8);
    h = MemFile_OpenRead(f, N);
    st = Text_Load(&d, N / 2, Text_HandleRead, Text_HandleRewind, h, &info);
    CloseHandle(h);
    CHECK_EQ_INT(st, PW_EIO);
    CHECK_EQ_WSTR(DocText(&d), L"original");

    /* Write failures are reported. */
    Doc_Replace(&d, 0, Doc_Length(&d), NULL, 0);
    for (i = 0; i < 3000; i++) Doc_Replace(&d, i, i, L"w", 1);
    for (k = 0; k < 2; k++) {   /* 6002 bytes = two buffered writes */
        h = MemFile_CreateWrite();
        g_failAfterWrites = k;
        CHECK_EQ_INT(Text_Save(&d, PW_ENC_UTF16LE, PW_NL_CRLF, FailingWrite, h), PW_EIO);
        g_failAfterWrites = -1;
        CloseHandle(h);
    }
    Doc_Free(&d);
}

/* Bigger random files survive load/save byte-for-byte in every encoding. */
void suite_text_roundtrip(void)
{
    enum { N = 30000 };
    static unsigned char f[N + 4];
    static const wchar_t pool[] = L"abc xyz\n\x00E9\x00FC\x4E2D\xD834\xDD1E";
    PwDoc d;
    int i, n, enc, nl;
    HANDLE h;

    Rng_Seed(77UL);
    Doc_Init(&d);
    /* Random text (surrogates kept paired). */
    for (i = 0; i < 9000; i++) {
        int k = Rng_Next(12);
        if (k == 10) {
            Doc_Replace(&d, Doc_Length(&d), Doc_Length(&d), L"\xD834\xDD1E", 2);
        } else {
            Doc_Replace(&d, Doc_Length(&d), Doc_Length(&d), &pool[k > 10 ? 0 : k], 1);
        }
    }
    for (enc = PW_ENC_UTF16LE; enc <= PW_ENC_UTF8; enc++) {
        for (nl = PW_NL_CRLF; nl <= PW_NL_CR; nl++) {
            h = MemFile_CreateWrite();
            CHECK_EQ_INT(Text_Save(&d, enc, nl, Text_HandleWrite, h), PW_OK);
            n = (int)MemFile_Size(h);
            CHECK(n <= N);
            if (n <= N) {
                memcpy(f, MemFile_DataPtr(h), (size_t)n);
                CHECK(RoundTrips(f, n));
            }
            CloseHandle(h);
        }
    }
    Doc_Free(&d);
}

/* Real files from ../../examples: each must load and save back byte for
 * byte. Skipped quietly when the folder isn't there. */
void suite_text_examples(void)
{
    static const char *names[] = {
        "codepoints.txt", "codepoints-bom.txt", "codepoints-bom-crlf.txt",
        "codepoints-utf16le-bom.txt", "codepoints-utf16le-bom-crlf.txt",
        "shelley_frankenstein.txt", "berkeley_giant-brains.txt"
    };
    static const char *encNames[] = { "?", "UTF-16LE", "UTF-8 BOM", "UTF-8", "ANSI" };
    static const char *nlNames[] = { "?", "CRLF", "LF", "CR" };
    char path[256];
    unsigned i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        FILE *fp;
        long n;
        unsigned char *bytes;
        PwDoc d;
        PwTextInfo info;

        sprintf(path, "../../examples/%s", names[i]);
        fp = fopen(path, "rb");
        if (!fp) continue;
        fseek(fp, 0, SEEK_END);
        n = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        bytes = (unsigned char *)malloc((size_t)n + 1);
        if (fread(bytes, 1, (size_t)n, fp) != (size_t)n) n = -1;
        fclose(fp);
        if (n < 0) { free(bytes); CHECK(0); continue; }

        Doc_Init(&d);
        CHECK_EQ_INT(LoadBytes(&d, bytes, (int)n, 0, &info), PW_OK);
        fprintf(stderr, "\n    %-32s %7ld B -> %7d chars, %6d lines, %-9s %s%s%s",
                names[i], n, Doc_Length(&d), Doc_LineCount(&d),
                encNames[info.encoding], nlNames[info.newline],
                info.mixed ? " mixed" : "", info.badBytes ? " BAD" : "");
        CHECK(SavesAs(&d, info.encoding, info.newline, bytes, (int)n));
        Doc_Free(&d);
        free(bytes);
    }
    fprintf(stderr, "\n                                    ");
}
