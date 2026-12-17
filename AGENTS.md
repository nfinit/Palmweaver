Palmweaver: a generalist text editor for Windows CE
---------------------------------------------------

Palmweaver is a text editor for Windows CE devices running CE 2.0 and later
targeting both average and advanced users with special attention paid to
modern-day use cases for this aging, but still practical class of systems.

This application intends to fill a gap in CE's existing software base between
simple Notepad-likes and full-fledged word processors, providing a number of
advanced features such as full-keyboard navigation, line number indication,
Unix line ending support and more while maintaining a native, approachable
interface and a focus on pure-text files rather than documents. Some examples
of use cases Palmweaver explicitly targets include:
- Notetaking (via Quick Note, storage card awareness, timestamp/rule hotkeys)
- On-device programming (line number indication, column limiting/auto-wrap)
- E-book reading (large file support and future enhancements)

## Developing and contributing to Palmweaver

Building Palmweaver requires access to a Windows system with Microsoft Visual
C++ and a relevant version of the Windows CE SDK for your target device. This
repository also provides a number of utilities (in `tools/`) that run locally
in a Unix-like environment, including a testing harness
(`tools/palmweaver-harness`) for validating core (non-graphical) functionality
and a cabinet installer builder. A typical agent workflow looks like:

- Code implementation
- Validation against `palmweaver-harness`
- Increase the build number (see [Versions](#versions))
- (optional) Update `.dsp`/`.dsw` Visual C++ project files to include any new
  files or resources added in the implementation
- Copy to Windows development system
  (typically only `src/` and `palmweaver.dsp`; `pwsetup.dsp` too when the
  setup DLL changes)
- Build project for target (device or emulator) and test in Visual C++

### Design principles

When choosing and implementing new features in Palmweaver, we consider the
following core principles:

- **File safety:** Palmweaver must ensure data integrity as a first priority:
  - A file saves back the way it came: its encoding (UTF-8, UTF-16 or ANSI),
    its byte order mark or lack of one, its line endings, and even bytes that
    aren't valid text.
  - Saving writes a temporary copy (`<name>.pw~`) first and replaces the
    original only once that has succeeded.
  - Code that deletes files, such as merging Quick Notes, must never lose
    text, whatever fails along the way.
- **Native design:** Palmweaver aims to present as a proper, professionally
  designed Windows CE application. UI enhancements, dialog strings and anything
  else that presents to the user should be checked against official Microsoft
  style guides, and interface text kept short and plain: one sentence where
  one will do. We recommend the following:
  - *The Windows Interface Guidelines for Software Design* (1995), a general
    style guide for designing Windows 9x/NT applications that predates CE, but
    generally applies to it.
  - *Microsoft Windows User Experience: Official Guidelines for User Interface
    Developers and Designers* (1999), an updated style guide for the Windows 98
    era, which also features a small section on H/PC interfaces. We recommend
    referencing this one primarily.

### Developing for Windows CE

Windows CE is a fairly capable operating system, but special attention should
be paid to potential performance and memory usage problems as you implement
new features or fixes. While most commonly collected Windows CE devices today
are generally later, faster systems, Palmweaver also extends support and
attention to some of the earliest Windows CE 2.0 devices, which often sport
grayscale displays, processors as slow as 40 MHz and as little as 2-4 MiB of
application memory. Additional considerations include:

- **Memory:** Any allocation can fail. An operation either succeeds or leaves
  everything as it was, never half done.
- **Speed:** Work in proportion to the change. Typing a letter shouldn't touch
  the whole document: files can be up to 2 MB, and a slow CPU makes
  whole-file work on every keystroke visible.
- **Keyboards:** The majority of keyboard-equipped Windows CE devices do not
  feature F-keys or a numeric keypad, and no shortcuts should rely on them,
  even as fallbacks. While Palmweaver attempts to closely follow official
  Windows design conventions where feasible, the project deviates significantly
  here with an emphasis on simple two-key shortcuts over more complex patterns.
  Shortcuts live in one table (`g_keys` in `src/main.c`).
- **Displays:** Palmweaver is generally tuned to the common 640x240 "HVGA"
  resolution found across most Windows CE Handheld PCs, but also extends
  support to earlier 480x240 devices and larger VGA/SVGA resolutions.
  Palmweaver generally encourages these practices for maximal compatibility:
  - No more than 10 items may be featured on a drop-down menu
    - Group like items into submenus where possible
  - All dialogs should fit fully on a 480x240 device
    - More complex dialogs (such as Options) generally use tabs
  - Palmweaver supports grayscale and black-and-white displays, with no
    functionality assuming color support. Features that depend on color must
    implement grayscale-aware paths that either render essential elements in
    high contrast (black-and-white only) or disable the feature altogether,
    including hiding from menus.

### Building

Palmweaver is built with Microsoft Visual C++ 6.0 and the Windows CE
Toolkit, from `palmweaver.dsw`, which holds two projects: `Palmweaver` and
`pwsetup` (the installer's setup DLL). There is no command-line build.
Programs land in `bin\<configuration>\`, objects in `obj\<configuration>\`.

- SH3, MIPS and the x86 emulator build for the H/PC 2.0 platform, so they
  run on CE 2.0; SH4 and ARM build for H/PC Pro 2.11.
- **C89 only:** declarations at the start of a block, `/* */` comments, no
  C99 features.
- **Unicode `W` functions only:** CE has no `A` versions.
- **No C runtime to speak of:** use `LocalAlloc`/`LocalFree`, `lstrlenW`
  and friends. No `GetModuleHandle`: keep the `hInstance` WinMain receives.
- Project files (`.dsp`, `.dsw`) and batch files must keep CRLF line
  endings; `.gitattributes` takes care of it.

### How the code is organised

- `src/` is split into a **portable core** and the **app**. The core (the
  document, undo, file loading and saving, search, settings, Recent Files,
  Quick Note and merge rules) uses only the Windows functions declared in
  `tools/palmweaver-harness/host/hostshim.h`, so it compiles and runs on
  Linux too. The app is the windows, menus and dialogs.
- `view.c` is the only module that touches the edit control. The text
  itself lives in the core's document; the control shows a slice of it.
- `src/setup/` is the installer's setup DLL. It shares no code with the
  program.
- `tools/` holds the release scripts and the test harness; see
  `tools/README.md`.

### Testing

The harness in `tools/palmweaver-harness/` needs Linux and gcc:

- `make test`: the core's tests, under AddressSanitizer and UBSan. New core
  code gets tests first.
- `make wincheck` and `make appcheck`: the core, then every source file,
  the setup DLL and the resources, compiled against real Win32 headers.
- `make mergetest`: required for changes to merging or saving, since those
  delete files.

Then the CE emulator and, for anything about drawing, speed or storage, a
real device. When you report a change, say which of these actually ran.

### Versions

The version is `PALMWEAVER_VERSION` in `src/resource.h`:
`MAJOR.MINOR.PATCH.BUILD` while in development. Increase BUILD with every
change to program logic; it is how a build is recognised on a device. A
release drops BUILD (`0.4.0`) and is tagged; the next cycle starts at
`0.5.0.1`.

Debug configurations compile in a Debug menu of diagnostic tools, and About
says "Debug" after the processor on any build that has them. Releases ship the Release
configurations. New diagnostics go in the Debug menu.
