![Intro](media/intro.png)

Palmweaver: A generalist text editor and notetaker for Windows CE
-----------------------------------------------------------------

**Palmweaver** is an advanced, keyboard-friendly text editor for Handheld PCs
running Windows CE 2.0 and later, designed with an eye to modern use cases of
these aging but still surprisingly useful devices, filling a gap in CE's extant
software base between simple Notepad-likes and rich text document processors
like Pocket Word and TextMaker. Palmweaver supports a number of enhanced
features over many existing CE plaintext editors:

- Full keyboard operability, including a custom file picker
- Full-screen view and toggleable UI elements to maximize text area and minimize
  distraction to user preference
- Enhancements for notetaking including card/volume-aware Quick Notes and text
  insertion shortcuts
- Conveniences for on-device programmers such as line number indication, 
  enforceable column width limits and reflow tools
- Enhanced portability and interoperability with other modern (and legacy)
  platforms through ANSI, UTF-8, UTF-16 and Unix/Mac line ending support
- Large file support (up to 2 MiB)
- File safety as a key principle; Palmweaver saves files to a temporary copy
  before replacing the original, in the exact format in which they first opened 
  unless explicitly converted by the user using Palmweaver's built-in tools,
  with the exception of files with mixed line endings, which are saved in their
  most common style.

Palmweaver supports most common CE 2.0+ H/PCs with a resolution of 480x240 or 
higher on the SH-3, MIPS, SH-4 and ARM architectures, with testing on real
devices: currently the HP 620LX, HP 360LX (both SH-3) and NEC MobilePro 790
(CE 3.0/MIPS). Palmweaver's present release binaries have not yet been tested
on real SH-4 or ARM systems, though we are confident in their reliability.
Likewise, Palmweaver will likely also run on Palm-size and Pocket PCs, but
it has not been tested nor explicitly supported; its menus and dialogs are
currently still not properly adapted to these systems. 

## Distribution

Palmweaver is a standalone Windows CE executable with no external dependencies,
and can be downloaded from the latest GitHub release page as a loose binary
in `.zip` format for directly copying to a device or packaged in a Windows CE
`.cab` installer that additionally automates shortcut setup, associates `.txt`
and `.md` files and cleans the device registry if Palmweaver is uninstalled.
Uninstalling Palmweaver will return `.txt` association to any program that
previously held it.

Palmweaver binaries and installers are built for specific architectures and
are not universal. If you're uncertain what your device needs, you can check 
the **System** view in the Windows CE control panel to determine what type of 
processor it uses.

## Workflow enhancements

Palmweaver pays particular attention to a few key workflows still relevant to
H/PCs in the modern day:

### Notetaking

![Quick Notes](media/quicknote.png)

H/PCs in the 21st century remain excellent notetakers, and Palmweaver
accommodates this niche specifically with **Quick Notes**, a feature that allows
you to quickly access a datestamped daily file for general notetaking.
Palmweaver's Quick Note subsystem is volume-aware, and can designate preferred
volumes for cards in a label-agnostic manner. For those who work with multiple
cards, or have to occasionally sacrifice PCMCIA storage for other
peripherals, Palmweaver includes built-in utilities to migrate and merge
Quick Notes into a single preferred path on-demand, including merging note
files themselves.

### Focused writing

![Full screen](media/fullscreen.png)

All elements of Palmweaver's UI including status indicators and scrollbars
can be readily hidden with simple keyboard shortcuts, which combined with
full-screen editing support make it quite useful as a minimal content-focused
writing environment, especially on larger CE devices.

### On-device programming

![Code sample](media/programming.png)

While Windows CE does not currently have many self-hosted toolchains,
Palmweaver is designed to support existing on-device languages (such as Pocket
Scheme, Dialect, NS Basic and more) with accommodations including a toggleable
line number indicator and reflow (column) limit indicator that help not only
for writing code for local toolchains, but for other systems as well.

### Book reading

![Reading Frankenstein](media/frankenstein.png)

Palmweaver's Unicode and 2 MiB large file support allows it to directly open and
read many plaintext e-books such as those distributed by Project Gutenberg and
other sites. This still remains one of the least developed aspects of 
Palmweaver's feature set in current releases, but future work will aim at 
improving the experience of navigating large files beyond simply opening them.

## Interface

Palmweaver is intended to present as a simple Notepad-like by default with
additional toggleable features for power users, with UI features and strings
regularly reviewed against official Microsoft style guides including the 1995
Windows Interface Guidelines and 1999 Windows User Experience to ensure
professional presentation. Palmweaver's design additionally emphasizes keyboard
usability throughout without sacrificing a CE-native touch/graphical experience,
though due to the constraints of common H/PC keyboards, its shortcut layout does
deviate from Microsoft's desktop and handheld standards for the sake of
convenience and simplicity.

## AI usage

Palmweaver began as an experiment with AI capabilities on unusual platforms,
and its development flow remains mostly AI-driven. Although Palmweaver is not
a one shot, and each release is thoroughly human-tested in both the CE SDK
emulator under Windows NT 4.0 and a range of real devices across tens to
hundreds of iterated builds, it is still ultimately *vibe-coded*, and may
still have strange bugs and stranger patterns lurking in the code, as much as 
frontier AI has improved in developing for CE since the project began.

The following models have contributed to the development of Palmweaver:

- **Original implementations (0.1-0.3):** Claude Opus 4.5
- **0.3 and maintenance:** Claude Opus 4.6 and GPT-5.5
- **0.3 review and 0.4 rewrite:** Claude Opus 5.5
- **0.4 review:** Gemini 4 Neon, GPT-6.2 Astra and Claude Fable 5.2

## Tooling, development and contribution

Palmweaver is built and tested under Windows NT 4.0 and Visual C++ 6.0 with
the relevant Windows CE SDKs, with Visual Studio project and workspace files
provided as part of the source distribution. To begin working with Palmweaver's
source, simply open `palmweaver.dsw` on a Windows system with Visual Studio
and the SDKs installed. Palmweaver's Visual Studio workspace is split into
two projects: `palmweaver.dsp` for the main application, and `pwsetup.dsp`
for the Windows CE Setup DLL that allows for packaged cabinet installers to
accept user input and perform automated actions such as registry cleanup on
removal.

The Palmweaver project also provides a number of developer conveniences in the
`tools/` directory to assist with processes such as release binary collection,
cabinet installer packaging and CE-independent testing mainly in POSIX
environments. These tools are developed and intended mainly for use by AI
agents, but can of course be used by human developers as well.

This project welcomes any issues and pull requests, with some recommendations:
- **Limited scope:** Please bundle fixes or features one at a time, or in small,
  related groups
- **Clear descriptions**
  - *For issues:* We can highly benefit from as much context as possible,
    including the device you're using, the version of Palmweaver and CE it's 
    running, and any details you can recollect of what you were doing including
    the type and size of file, its location (in memory or on a card), and the
    chain of actions you remember performing to produce the issue including
    keystrokes, open dialogs/menus, etc.
  - *For contributions:* Clearly and concisely state changes as best as you can,
    and for enhancements with visual impact, include screenshots. Pull requests
    should pass `make test`, and also state what device(s) they were tested on.

## Licensing

Palmweaver is distributed under the MIT license, see the project 
[LICENSE file](https://github.com/nfinit/Palmweaver/blob/main/LICENSE) 
for more information.
