/*
 * textio.c - File decoding/encoding for PwDoc. See textio.h.
 */
#include "textio.h"

#define TIO_CHUNK  4096   /* bytes per read */
#define TIO_SLACK  4096   /* spare chars after the text; becomes the doc's gap */
#define TIO_WCHUNK 1024   /* chars read from the doc per save step */
#define TIO_STAGE  512    /* chars per ANSI conversion on save */
#define TIO_OUTBUF 4096   /* bytes buffered before each write callback */

/* ======================================================================
 * Decoding
 * ====================================================================== */

typedef struct Decoder {
    wchar_t *out;        /* NULL = count only (validation pass) */
    int len;
    int limit;           /* most chars that may be produced */
    int overflow;
    int pendingCR;
    int crlf, lf, cr;
    int bytes;           /* read in this pass */
    int bad;
    int multi;           /* valid multi-byte UTF-8 sequences */
    int stopOnBad;       /* validation pass: stop at first bad byte */
    /* UTF-8 */
    int need;
    unsigned long code;
    unsigned long minCode;
    unsigned char seq[4];
    int seqLen;
    /* UTF-16 LE */
    int pendingLo;
    /* ANSI */
    int carry;           /* lead byte held back from the previous chunk */
    unsigned char *acpIn;
    wchar_t *acpOut;
} Decoder;

static void DecInit(Decoder *dc, wchar_t *out, int limit)
{
    dc->out = out;
    dc->len = 0;
    dc->limit = limit;
    dc->overflow = 0;
    dc->pendingCR = 0;
    dc->crlf = dc->lf = dc->cr = 0;
    dc->bytes = 0;
    dc->bad = 0;
    dc->multi = 0;
    dc->stopOnBad = 0;
    dc->need = 0;
    dc->code = 0;
    dc->minCode = 0;
    dc->seqLen = 0;
    dc->pendingLo = -1;
    dc->carry = -1;
    dc->acpIn = NULL;
    dc->acpOut = NULL;
}

static void Emit(Decoder *dc, wchar_t c)
{
    if (dc->len >= dc->limit) {
        dc->overflow = 1;
        return;
    }
    if (dc->out) dc->out[dc->len] = c;
    dc->len++;
}

/* Newline normalization: CRLF, LF and lone CR all become L'\n'. */
static void Put(Decoder *dc, wchar_t c)
{
    if (dc->pendingCR) {
        dc->pendingCR = 0;
        if (c == L'\n') {
            dc->crlf++;
            Emit(dc, L'\n');
            return;
        }
        dc->cr++;
        Emit(dc, L'\n');
    }
    if (c == L'\r') {
        dc->pendingCR = 1;
        return;
    }
    if (c == L'\n') dc->lf++;
    Emit(dc, c);
}

/*
 * Fast path for runs of plain characters (0.4.0.14). Put() and Emit() cost
 * two calls per char, and per byte that was most of a 4.8 s open of a
 * 568 KB file on the 620LX. While no CR is pending, a char that is not CR
 * goes straight to the output; returns how many of n it took. The caller
 * checks room first (every decoder yields at most one char per input unit).
 */
static int PutRunW(Decoder *dc, const wchar_t *w, int n)
{
    int i, len = dc->len, lf = 0;
    wchar_t *o = dc->out;

    if (dc->pendingCR || n > dc->limit - len) return 0;
    for (i = 0; i < n && w[i] != L'\r'; i++) {
        if (w[i] == L'\n') lf++;
        if (o) o[len] = w[i];
        len++;
    }
    dc->len = len;
    dc->lf += lf;
    return i;
}

/* The same for bytes < 0x80 (UTF-8 with no sequence open). */
static int PutRunAscii(Decoder *dc, const unsigned char *b, int n)
{
    int i, len = dc->len, lf = 0;
    wchar_t *o = dc->out;

    if (dc->pendingCR || dc->need || n > dc->limit - len) return 0;
    for (i = 0; i < n && b[i] < 0x80 && b[i] != '\r'; i++) {
        if (b[i] == '\n') lf++;
        if (o) o[len] = (wchar_t)b[i];
        len++;
    }
    dc->len = len;
    dc->lf += lf;
    return i;
}

/* The same for UTF-16 LE: n whole code units at b; returns units taken. */
static int PutRunUtf16(Decoder *dc, const unsigned char *b, int n)
{
    int i, len = dc->len, lf = 0;
    wchar_t *o = dc->out, c;

    if (dc->pendingCR || dc->pendingLo >= 0 || n > dc->limit - len) return 0;
    for (i = 0; i < n; i++) {
        c = (wchar_t)(b[2 * i] | (b[2 * i + 1] << 8));
        if (c == L'\r') break;
        if (c == L'\n') lf++;
        if (o) o[len] = c;
        len++;
    }
    dc->len = len;
    dc->lf += lf;
    return i;
}

static void FinishNewlines(Decoder *dc)
{
    if (dc->pendingCR) {
        dc->pendingCR = 0;
        dc->cr++;
        Emit(dc, L'\n');
    }
}

/* ---- UTF-8 ---- */

/* Keep the bytes of a broken sequence as U+DC80-U+DCFF. */
static void Utf8Escape(Decoder *dc)
{
    int i;
    for (i = 0; i < dc->seqLen; i++) Put(dc, (wchar_t)(0xDC00 + dc->seq[i]));
    dc->bad += dc->seqLen;
    dc->need = 0;
    dc->seqLen = 0;
}

static void Utf8Byte(Decoder *dc, unsigned int b)
{
    unsigned long cp;

    for (;;) {
        if (dc->need == 0) {
            if (b < 0x80) {
                Put(dc, (wchar_t)b);
                return;
            }
            dc->seq[0] = (unsigned char)b;
            dc->seqLen = 1;
            if (b >= 0xC2 && b <= 0xDF) {
                dc->need = 1; dc->code = b & 0x1F; dc->minCode = 0x80UL;
            } else if (b >= 0xE0 && b <= 0xEF) {
                dc->need = 2; dc->code = b & 0x0F; dc->minCode = 0x800UL;
            } else if (b >= 0xF0 && b <= 0xF4) {
                dc->need = 3; dc->code = b & 0x07; dc->minCode = 0x10000UL;
            } else {
                Utf8Escape(dc);   /* 0x80-0xC1, 0xF5-0xFF never start one */
            }
            return;
        }
        if ((b & 0xC0) == 0x80) {
            dc->code = (dc->code << 6) | (unsigned long)(b & 0x3F);
            dc->seq[dc->seqLen++] = (unsigned char)b;
            if (--dc->need == 0) {
                cp = dc->code;
                if (cp < dc->minCode || cp > 0x10FFFFUL ||
                    (cp >= 0xD800UL && cp <= 0xDFFFUL)) {
                    Utf8Escape(dc);   /* overlong, too big, or a surrogate */
                } else {
                    if (cp <= 0xFFFFUL) {
                        Put(dc, (wchar_t)cp);
                    } else {
                        cp -= 0x10000UL;
                        Put(dc, (wchar_t)(0xD800 + (cp >> 10)));
                        Put(dc, (wchar_t)(0xDC00 + (cp & 0x3FF)));
                    }
                    dc->multi++;
                    dc->seqLen = 0;
                }
            }
            return;
        }
        /* Sequence cut short: keep its bytes, then re-read b on its own. */
        Utf8Escape(dc);
    }
}

/* ---- UTF-16 LE ---- */

static void Utf16Byte(Decoder *dc, unsigned int b)
{
    if (dc->pendingLo < 0) {
        dc->pendingLo = (int)b;
    } else {
        Put(dc, (wchar_t)(dc->pendingLo | (int)(b << 8)));
        dc->pendingLo = -1;
    }
}

/* ---- ANSI code page ----
 * MultiByteToWideChar converts each chunk. If a chunk ends in the middle
 * of a double-byte character the conversion may fail; then the last byte
 * is held back and joined to the next chunk (same approach as 0.3). Bytes
 * that cannot be converted at all are widened as-is. */
static void AcpBytes(Decoder *dc, const unsigned char *b, int n)
{
    int k = 0, r, i, use;

    if (dc->carry >= 0) dc->acpIn[k++] = (unsigned char)dc->carry;
    dc->carry = -1;
    for (i = 0; i < n; i++) dc->acpIn[k++] = b[i];
    if (k == 0) return;

    use = k;
    r = MultiByteToWideChar(CP_ACP, 0, (const char *)dc->acpIn, use, dc->acpOut, TIO_CHUNK + 2);
    if (r <= 0 && k > 1) {
        use = k - 1;
        r = MultiByteToWideChar(CP_ACP, 0, (const char *)dc->acpIn, use, dc->acpOut, TIO_CHUNK + 2);
        if (r > 0) dc->carry = dc->acpIn[k - 1];
    }
    if (r > 0) {
        for (i = 0; i < r; i++) {
            i += PutRunW(dc, dc->acpOut + i, r - i);
            if (i < r) Put(dc, dc->acpOut[i]);
        }
        return;
    }
    for (i = 0; i < k; i++) Put(dc, (wchar_t)dc->acpIn[i]);
    dc->bad += k;
}

/* The ANSI decoder's buffers. PW_OK or PW_ENOMEM (none kept). */
static int AcpAlloc(Decoder *dc)
{
    dc->acpIn = (unsigned char *)Pw_AllocBytes(TIO_CHUNK + 2);
    dc->acpOut = Pw_AllocChars(TIO_CHUNK + 2);
    if (dc->acpIn && dc->acpOut) return PW_OK;
    Pw_Free(dc->acpIn);
    Pw_Free(dc->acpOut);
    dc->acpIn = NULL;
    dc->acpOut = NULL;
    return PW_ENOMEM;
}

static void AcpFinish(Decoder *dc)
{
    unsigned char last;

    if (dc->carry < 0) return;
    last = (unsigned char)dc->carry;
    dc->carry = -1;
    if (MultiByteToWideChar(CP_ACP, 0, (const char *)&last, 1, dc->acpOut, TIO_CHUNK + 2) == 1) {
        Put(dc, dc->acpOut[0]);
    } else {
        Put(dc, (wchar_t)last);
        dc->bad++;
    }
}

/* ---- streaming ---- */

static int ReadFull(PwReadFn rd, void *ctx, unsigned char *buf, int want, int *got)
{
    int total = 0, n;

    while (total < want) {
        n = 0;
        if (rd(ctx, buf + total, want - total, &n) != PW_OK) return PW_EIO;
        if (n <= 0) break;
        if (n > want - total) return PW_EIO;   /* misbehaving reader */
        total += n;
    }
    *got = total;
    return PW_OK;
}

static int DecodeStream(Decoder *dc, int enc, PwReadFn rd, void *ctx,
                        unsigned char *buf, int skip)
{
    int got, i, start, first = 1;

    for (;;) {
        if (ReadFull(rd, ctx, buf, TIO_CHUNK, &got) != PW_OK) return PW_EIO;
        if (got == 0) break;
        dc->bytes += got;
        start = first ? skip : 0;
        if (start > got) start = got;
        first = 0;

        if (enc == PW_ENC_UTF16LE) {
            for (i = start; i < got; i++) {
                i += 2 * PutRunUtf16(dc, buf + i, (got - i) / 2);
                if (i >= got) break;
                Utf16Byte(dc, buf[i]);
            }
        } else if (enc == PW_ENC_ACP) {
            AcpBytes(dc, buf + start, got - start);
        } else {
            for (i = start; i < got; i++) {
                i += PutRunAscii(dc, buf + i, got - i);
                if (i >= got) break;
                Utf8Byte(dc, buf[i]);
                if (dc->stopOnBad && dc->bad) return PW_OK;
            }
        }
        if (dc->overflow) return PW_EIO;
        if (got < TIO_CHUNK) break;
    }

    if (enc == PW_ENC_UTF16LE) {
        if (dc->pendingLo >= 0) {
            Put(dc, (wchar_t)0xFFFD);   /* odd trailing byte */
            dc->bad++;
            dc->pendingLo = -1;
        }
    } else if (enc == PW_ENC_ACP) {
        AcpFinish(dc);
    } else if (dc->need > 0) {
        Utf8Escape(dc);
    }
    FinishNewlines(dc);
    return dc->overflow ? PW_EIO : PW_OK;
}

/*
 * NULs: kept in the document as PW_NUL_MARK, saved as NUL again. The EDIT
 * control's text ends at a NUL, so the first key after opening such a file
 * removed the rest of the slice (found in review, 0.4.0.106). After a high
 * surrogate the mark would read as its pair: U+FFFD there. Returns how
 * many there were.
 */
static int MarkNuls(wchar_t *t, int n)
{
    int i, found = 0;

    for (i = 0; i < n; i++) {
        if (t[i] != 0) continue;
        t[i] = (i > 0 && t[i - 1] >= 0xD800 && t[i - 1] <= 0xDBFF) ? (wchar_t)0xFFFD
                                                                  : (wchar_t)PW_NUL_MARK;
        found++;
    }
    return found;
}

int Text_SniffBom(const unsigned char *b, int n, int *bomLen)
{
    if (bomLen) *bomLen = 0;
    if (!b) return 0;
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) {
        if (bomLen) *bomLen = 3;
        return PW_ENC_UTF8BOM;
    }
    if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) {
        if (bomLen) *bomLen = 2;
        return PW_ENC_UTF16LE;
    }
    return 0;
}

int Text_Load(PwDoc *doc, int fileBytes, PwReadFn readFn,
              PwRewindFn rewindFn, void *ctx, PwTextInfo *info)
{
    Decoder dc;
    unsigned char *buf = NULL;
    wchar_t *out = NULL;
    int got, enc, bomLen, bound, cap, status;
    int maxPerChar;

    if (!doc || fileBytes < 0 || !readFn || !rewindFn) return PW_EINVAL;
    if (fileBytes > PW_MAX_CHARS - TIO_SLACK) return PW_ETOOBIG;

    buf = (unsigned char *)Pw_AllocBytes(TIO_CHUNK + 4);
    if (!buf) return PW_ENOMEM;

    /* Pass 0: byte order mark. */
    status = ReadFull(readFn, ctx, buf, TIO_CHUNK, &got);
    if (status == PW_OK) status = rewindFn(ctx);
    if (status != PW_OK) {
        Pw_Free(buf);
        return PW_EIO;
    }
    enc = Text_SniffBom(buf, got, &bomLen);

    /*
     * Decode into the buffer the document will adopt. Every encoding
     * yields at most one char per byte (UTF-16: per two bytes), and
     * newline conversion only shrinks the text.
     *
     * Without a BOM, decode as UTF-8 straight away and stop at the first
     * byte that isn't valid UTF-8; only then rewind and decode as ANSI.
     * ASCII is the same in both, so most files are read once (0.4.0.14;
     * 0.4.0.13 always read twice: a validation pass, then the decode).
     * The rule is unchanged: valid UTF-8 with at least one multi-byte
     * character is UTF-8; pure ASCII and anything invalid are ANSI.
     */
    maxPerChar = (enc == PW_ENC_UTF16LE) ? 2 : 1;
    bound = (fileBytes - bomLen + maxPerChar - 1) / maxPerChar;
    if (bound < 0) bound = 0;
    cap = bound + TIO_SLACK;
    out = Pw_AllocChars(cap);
    if (!out) {
        Pw_Free(buf);
        return PW_ENOMEM;
    }

    DecInit(&dc, out, bound);
    if (enc == 0) {
        dc.stopOnBad = 1;
        status = DecodeStream(&dc, PW_ENC_UTF8, readFn, ctx, buf, 0);
        if (status == PW_OK && dc.bad == 0) {
            enc = (dc.multi > 0) ? PW_ENC_UTF8 : PW_ENC_ACP;
        } else if (status == PW_OK) {
            enc = PW_ENC_ACP;
            status = rewindFn(ctx);
            DecInit(&dc, out, bound);
            if (status == PW_OK) status = AcpAlloc(&dc);
            if (status == PW_OK) status = DecodeStream(&dc, enc, readFn, ctx, buf, 0);
        }
    } else {
        status = DecodeStream(&dc, enc, readFn, ctx, buf, bomLen);
    }
    Pw_Free(dc.acpIn);
    Pw_Free(dc.acpOut);
    Pw_Free(buf);
    if (status != PW_OK && status != PW_ENOMEM) status = PW_EIO;
    /* Ended early (a card pulled out?): part of a file is not the file. */
    if (status == PW_OK && dc.bytes < fileBytes) status = PW_EIO;
    if (status == PW_OK) dc.bad += MarkNuls(out, dc.len);
    if (status == PW_OK) status = Doc_Adopt(doc, out, dc.len, cap);
    if (status != PW_OK) {
        Pw_Free(out);
        return status;
    }

    if (info) {
        int total = dc.crlf + dc.lf + dc.cr;
        int kinds = (dc.crlf > 0) + (dc.lf > 0) + (dc.cr > 0);

        info->encoding = enc;
        info->crlfCount = dc.crlf;
        info->lfCount = dc.lf;
        info->crCount = dc.cr;
        info->noNewlines = (total == 0);
        info->mixed = (kinds > 1);
        info->badBytes = dc.bad;
        /* Most common style; ties prefer CRLF, then LF. */
        if (total == 0 || (dc.crlf >= dc.lf && dc.crlf >= dc.cr)) info->newline = PW_NL_CRLF;
        else if (dc.lf >= dc.cr) info->newline = PW_NL_LF;
        else info->newline = PW_NL_CR;
    }
    return PW_OK;
}

/* ======================================================================
 * Encoding
 * ====================================================================== */

typedef struct Encoder {
    PwWriteFn wr;
    void *ctx;
    int enc;
    int status;
    int n;                                  /* bytes in out */
    unsigned char out[TIO_OUTBUF + 8];
    wchar_t pendingHigh;                    /* UTF-8: high surrogate seen */
    int afterHigh;                          /* the last unit was a high surrogate */
    wchar_t chunk[TIO_WCHUNK];
    wchar_t stage[TIO_STAGE];               /* ANSI: chars to convert */
    int stageLen;
    unsigned char acp[TIO_STAGE * 2 + 8];
} Encoder;

static void Flush(Encoder *e)
{
    if (e->n > 0 && e->status == PW_OK) {
        if (e->wr(e->ctx, e->out, e->n) != PW_OK) e->status = PW_EIO;
    }
    e->n = 0;
}

static void PutByte(Encoder *e, unsigned int b)
{
    e->out[e->n++] = (unsigned char)b;
    if (e->n >= TIO_OUTBUF) Flush(e);
}

static void PutUtf8(Encoder *e, unsigned long cp)
{
    if (cp < 0x80UL) {
        PutByte(e, (unsigned int)cp);
    } else if (cp < 0x800UL) {
        PutByte(e, 0xC0 | (unsigned int)(cp >> 6));
        PutByte(e, 0x80 | (unsigned int)(cp & 0x3F));
    } else if (cp < 0x10000UL) {
        PutByte(e, 0xE0 | (unsigned int)(cp >> 12));
        PutByte(e, 0x80 | (unsigned int)((cp >> 6) & 0x3F));
        PutByte(e, 0x80 | (unsigned int)(cp & 0x3F));
    } else {
        PutByte(e, 0xF0 | (unsigned int)(cp >> 18));
        PutByte(e, 0x80 | (unsigned int)((cp >> 12) & 0x3F));
        PutByte(e, 0x80 | (unsigned int)((cp >> 6) & 0x3F));
        PutByte(e, 0x80 | (unsigned int)(cp & 0x3F));
    }
}

static void AcpFlush(Encoder *e)
{
    int r, i;

    if (e->stageLen == 0) return;
    r = WideCharToMultiByte(CP_ACP, 0, e->stage, e->stageLen,
                            (char *)e->acp, (int)sizeof(e->acp), NULL, NULL);
    if (r <= 0) {
        e->status = PW_EIO;
    } else {
        for (i = 0; i < r; i++) PutByte(e, e->acp[i]);
    }
    e->stageLen = 0;
}

static void Unit(Encoder *e, wchar_t c)
{
    unsigned int u = (unsigned int)c;
    int afterHigh = e->afterHigh;

    e->afterHigh = (u >= 0xD800 && u <= 0xDBFF);
    if (u == PW_NUL_MARK && !afterHigh) {   /* a NUL from loading */
        u = 0;
        c = 0;
    }
    if (e->enc == PW_ENC_UTF16LE) {
        PutByte(e, u & 0xFF);
        PutByte(e, u >> 8);
        return;
    }
    if (e->enc == PW_ENC_ACP) {
        e->stage[e->stageLen++] = c;
        if (e->stageLen == TIO_STAGE) AcpFlush(e);
        return;
    }

    /* UTF-8 */
    if (e->pendingHigh) {
        unsigned int hi = (unsigned int)e->pendingHigh;
        e->pendingHigh = 0;
        if (u >= 0xDC00 && u <= 0xDFFF) {
            PutUtf8(e, 0x10000UL + ((unsigned long)(hi - 0xD800) << 10) + (u - 0xDC00));
            return;
        }
        PutUtf8(e, 0xFFFDUL);   /* unpaired high surrogate */
    }
    if (u >= 0xD800 && u <= 0xDBFF) {
        e->pendingHigh = c;
    } else if (u >= 0xDC80 && u <= 0xDCFF) {
        PutByte(e, u - 0xDC00);   /* escaped raw byte from loading */
    } else if (u >= 0xDC00 && u <= 0xDFFF) {
        PutUtf8(e, 0xFFFDUL);
    } else {
        PutUtf8(e, u);
    }
}

int Text_Save(const PwDoc *doc, int encoding, int newline,
              PwWriteFn writeFn, void *ctx)
{
    Encoder *e;
    int len, pos, n, i, status;

    if (!doc || !writeFn) return PW_EINVAL;
    if (encoding < PW_ENC_UTF16LE || encoding > PW_ENC_ACP) return PW_EINVAL;
    if (newline < PW_NL_CRLF || newline > PW_NL_CR) return PW_EINVAL;

    e = (Encoder *)Pw_AllocBytes((int)sizeof(Encoder));
    if (!e) return PW_ENOMEM;
    e->wr = writeFn;
    e->ctx = ctx;
    e->enc = encoding;
    e->status = PW_OK;
    e->n = 0;
    e->pendingHigh = 0;
    e->afterHigh = 0;
    e->stageLen = 0;

    if (encoding == PW_ENC_UTF16LE) {
        PutByte(e, 0xFF);
        PutByte(e, 0xFE);
    } else if (encoding == PW_ENC_UTF8BOM) {
        PutByte(e, 0xEF);
        PutByte(e, 0xBB);
        PutByte(e, 0xBF);
    }

    len = Doc_Length(doc);
    for (pos = 0; pos < len && e->status == PW_OK; pos += n) {
        n = len - pos;
        if (n > TIO_WCHUNK) n = TIO_WCHUNK;
        Doc_GetText(doc, pos, n, e->chunk);

        if (encoding == PW_ENC_UTF8 || encoding == PW_ENC_UTF8BOM) {
            unsigned char *out = e->out;
            int outN = e->n;
            for (i = 0; i < n && e->status == PW_OK; i++) {
                wchar_t c = e->chunk[i];
                if (!e->pendingHigh && !e->afterHigh) {
                    if (c == L'\n') {
                        if (newline != PW_NL_LF) out[outN++] = '\r';
                        if (newline != PW_NL_CR) out[outN++] = '\n';
                        if (outN >= TIO_OUTBUF) {
                            e->n = outN;
                            Flush(e);
                            outN = e->n;
                        }
                        continue;
                    }
                    if ((unsigned int)c < 0x80) {
                        out[outN++] = (unsigned char)c;
                        if (outN >= TIO_OUTBUF) {
                            e->n = outN;
                            Flush(e);
                            outN = e->n;
                        }
                        continue;
                    }
                }
                e->n = outN;
                if (c == L'\n') {
                    if (newline != PW_NL_LF) Unit(e, L'\r');
                    if (newline != PW_NL_CR) Unit(e, L'\n');
                } else {
                    Unit(e, c);
                }
                outN = e->n;
            }
            e->n = outN;
        } else if (encoding == PW_ENC_UTF16LE) {
            unsigned char *out = e->out;
            int outN = e->n;
            for (i = 0; i < n && e->status == PW_OK; i++) {
                unsigned int u = (unsigned int)e->chunk[i];
                if (!e->afterHigh) {
                    if (u == (unsigned int)L'\n') {
                        if (newline != PW_NL_LF) {
                            out[outN++] = '\r';
                            out[outN++] = 0;
                        }
                        if (newline != PW_NL_CR) {
                            out[outN++] = '\n';
                            out[outN++] = 0;
                        }
                        if (outN >= TIO_OUTBUF) {
                            e->n = outN;
                            Flush(e);
                            outN = e->n;
                        }
                        continue;
                    }
                    if (u != PW_NUL_MARK && (u < 0xD800 || u > 0xDBFF)) {
                        out[outN++] = (unsigned char)(u & 0xFF);
                        out[outN++] = (unsigned char)(u >> 8);
                        if (outN >= TIO_OUTBUF) {
                            e->n = outN;
                            Flush(e);
                            outN = e->n;
                        }
                        continue;
                    }
                }
                e->n = outN;
                if (u == (unsigned int)L'\n') {
                    if (newline != PW_NL_LF) Unit(e, L'\r');
                    if (newline != PW_NL_CR) Unit(e, L'\n');
                } else {
                    Unit(e, (wchar_t)u);
                }
                outN = e->n;
            }
            e->n = outN;
        } else {
            /* PW_ENC_ACP: 0x00..0x7F is identical in every Windows ANSI
             * codepage, so emit ASCII runs and newlines directly to out[]
             * without staging through WideCharToMultiByte (~3x faster on
             * 620LX). Non-ASCII characters still batch in e->stage[]. */
            unsigned char *out = e->out;
            int outN = e->n;
            for (i = 0; i < n && e->status == PW_OK; i++) {
                wchar_t c = e->chunk[i];
                if (c == L'\n') {
                    e->afterHigh = 0;
                    if (e->stageLen > 0) {
                        e->n = outN;
                        AcpFlush(e);
                        outN = e->n;
                        if (e->status != PW_OK) break;
                    }
                    if (newline != PW_NL_LF) out[outN++] = '\r';
                    if (newline != PW_NL_CR) out[outN++] = '\n';
                    if (outN >= TIO_OUTBUF) {
                        e->n = outN;
                        Flush(e);
                        outN = e->n;
                    }
                    continue;
                }
                if ((unsigned int)c < 0x80) {
                    e->afterHigh = 0;
                    if (e->stageLen > 0) {
                        e->n = outN;
                        AcpFlush(e);
                        outN = e->n;
                        if (e->status != PW_OK) break;
                    }
                    out[outN++] = (unsigned char)c;
                    if (outN >= TIO_OUTBUF) {
                        e->n = outN;
                        Flush(e);
                        outN = e->n;
                    }
                    continue;
                }
                e->n = outN;
                Unit(e, c);
                outN = e->n;
            }
            e->n = outN;
        }
    }
    if (e->pendingHigh) {
        e->pendingHigh = 0;
        PutUtf8(e, 0xFFFDUL);
    }
    AcpFlush(e);
    Flush(e);
    status = e->status;
    Pw_Free(e);
    return status;
}

int Text_CountUnencodable(const PwDoc *doc, int encoding)
{
    int len, pos, n, i, r, back, lost = 0;
    wchar_t *src, *round;
    unsigned char *mb;
    unsigned int u, next;

    if (!doc) return 0;
    len = Doc_Length(doc);

    if (encoding == PW_ENC_UTF16LE) return 0;

    if (encoding == PW_ENC_UTF8 || encoding == PW_ENC_UTF8BOM) {
        /* Only unpaired surrogates (other than escaped bytes) are lost. */
        for (i = 0; i < len; i++) {
            u = (unsigned int)PW_DOC_AT(doc, i);
            if (u >= 0xD800 && u <= 0xDBFF) {
                next = (i + 1 < len) ? (unsigned int)PW_DOC_AT(doc, i + 1) : 0;
                if (next >= 0xDC00 && next <= 0xDFFF) i++;
                else lost++;
            } else if (u >= 0xDC00 && u <= 0xDFFF && u != PW_NUL_MARK &&
                       !(u >= 0xDC80 && u <= 0xDCFF)) {
                lost++;
            }
        }
        return lost;
    }

    /* ANSI: convert and convert back; whatever differs was lost. This
     * avoids relying on lpUsedDefaultChar, whose CE support is unverified,
     * and also catches "best fit" substitutions. */
    src = Pw_AllocChars(TIO_STAGE);
    round = Pw_AllocChars(TIO_STAGE + 8);
    mb = (unsigned char *)Pw_AllocBytes(TIO_STAGE * 2 + 8);
    if (!src || !round || !mb) {
        Pw_Free(src);
        Pw_Free(round);
        Pw_Free(mb);
        return -1;
    }
    for (pos = 0; pos < len; pos += n) {
        n = len - pos;
        if (n > TIO_STAGE) n = TIO_STAGE;
        Doc_GetText(doc, pos, n, src);
        for (i = 0; i < n; i++) {   /* NULs save as NUL (Unit) */
            if (src[i] != PW_NUL_MARK) continue;
            u = (pos + i > 0) ? (unsigned int)PW_DOC_AT(doc, pos + i - 1) : 0;
            if (u < 0xD800 || u > 0xDBFF) src[i] = 0;
        }
        r = WideCharToMultiByte(CP_ACP, 0, src, n, (char *)mb, TIO_STAGE * 2 + 8, NULL, NULL);
        back = (r > 0) ? MultiByteToWideChar(CP_ACP, 0, (const char *)mb, r, round, TIO_STAGE + 8) : 0;
        if (back != n) {
            lost += n;   /* lengths differ: treat the whole chunk as lossy */
            continue;
        }
        for (i = 0; i < n; i++) {
            if (round[i] != src[i]) lost++;
        }
    }
    Pw_Free(src);
    Pw_Free(round);
    Pw_Free(mb);
    return lost;
}

/* ======================================================================
 * HANDLE callbacks
 * ====================================================================== */

int Text_HandleRead(void *hFile, void *buf, int want, int *got)
{
    DWORD n = 0;

    if (!got || want < 0) return PW_EINVAL;
    *got = 0;
    if (!ReadFile((HANDLE)hFile, buf, (DWORD)want, &n, NULL)) return PW_EIO;
    *got = (int)n;
    return PW_OK;
}

int Text_HandleRewind(void *hFile)
{
    if (SetFilePointer((HANDLE)hFile, 0, NULL, FILE_BEGIN) == 0xFFFFFFFF) return PW_EIO;
    return PW_OK;
}

int Text_HandleWrite(void *hFile, const void *buf, int n)
{
    DWORD written = 0;

    if (n <= 0) return PW_OK;
    if (!WriteFile((HANDLE)hFile, buf, (DWORD)n, &written, NULL)) return PW_EIO;
    return (written == (DWORD)n) ? PW_OK : PW_EIO;
}
