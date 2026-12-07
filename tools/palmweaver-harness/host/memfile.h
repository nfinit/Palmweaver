/*
 * memfile.h - In-memory HANDLE implementation backing the shimmed file API.
 *
 * Lets fileio.c run byte-identical on the host: ReadFile/SetFilePointer/
 * GetFileSize/WriteFile operate on memory buffers the test constructs.
 * MemFile_SetMaxRead forces short reads, so tests can place encoding
 * sequences and DBCS pairs exactly on read-chunk boundaries without
 * building 4 KB corpora.
 */
#ifndef MEMFILE_H
#define MEMFILE_H

#include "hostshim.h"

/* Read-mode handle over a copy of the given bytes. */
HANDLE MemFile_OpenRead(const void *data, DWORD len);

/* Write-mode handle capturing output (inspect with Data/Size). */
HANDLE MemFile_CreateWrite(void);

/* Force ReadFile to return at most maxPerCall bytes per call (0 = off). */
void MemFile_SetMaxRead(HANDLE h, DWORD maxPerCall);

/* Inspection */
const unsigned char *MemFile_DataPtr(HANDLE h);
DWORD MemFile_Size(HANDLE h);

/* Routed entry points (called by hostshim) */
BOOL  MemFile_Read(HANDLE h, void *buf, DWORD toRead, DWORD *bytesRead);
BOOL  MemFile_Write(HANDLE h, const void *buf, DWORD toWrite, DWORD *written);
DWORD MemFile_Seek(HANDLE h, DWORD pos);
void  MemFile_Close(HANDLE h);

#endif /* MEMFILE_H */
