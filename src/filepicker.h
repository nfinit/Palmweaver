/*
 * filepicker.h - Keyboard-friendly file picker (carried over from 0.3).
 */
#ifndef FILEPICKER_H
#define FILEPICKER_H

#include <windows.h>

/* Modal picker. filePath: in, a name to pre-fill (may be ""; a full path
 * also starts the picker in its folder, if that exists); out, the chosen
 * full path. filter: "Desc\0*.ext\0...\0\0". saveMode 1 shows Save, a New
 * Folder button, and confirms replacing. Returns 1 if a file was chosen. */
int FilePicker(HWND hwndOwner, wchar_t *filePath, int maxPath,
               const wchar_t *title, const wchar_t *filter,
               const wchar_t *defExt, const wchar_t *initialDir,
               int saveMode);

/* The folder last used, kept for the session (for settings later). */
void FilePickerGetLastDir(wchar_t *buf, int maxLen);
void FilePickerSetLastDir(const wchar_t *dir);

#endif /* FILEPICKER_H */
