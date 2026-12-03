/*
 * testutil.h - Shared helpers for core test suites (host only).
 */
#ifndef TESTUTIL_H
#define TESTUTIL_H

#include "check.h"
#include "doc.h"

/* Deterministic PRNG so failures reproduce. */
void     Rng_Seed(unsigned long seed);
int      Rng_Next(int bound);   /* uniform-ish in [0, bound) */

/* Whole-document comparison against a plain array model: text, line
 * count, every line start/end, and LineFromPos at every position.
 * Returns 1 if all match (and counts a single CHECK). */
int      DocMatchesModel(PwDoc *d, const wchar_t *model, int len);

/* Build a doc from a literal (asserts on failure). */
void     DocFromString(PwDoc *d, const wchar_t *s);

/* Copy the whole document into a NUL-terminated static buffer
 * (truncates at 4095 chars) for CHECK_EQ_WSTR. */
const wchar_t *DocText(const PwDoc *d);

#endif /* TESTUTIL_H */
