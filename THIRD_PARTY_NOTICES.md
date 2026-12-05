# Third-party dependencies

## JUCE

- Upstream: juce-framework/JUCE on GitHub.
- Version: 9.0.5.
- Pinned commit: d60b7a78030661574a615b586d9325ba7a7fa7dd.
- The configure step downloads source; JUCE is not vendored in this project.
- Upstream identifies JUCE as AGPLv3/commercial. Review the pinned source's
  LICENSE.md and applicable terms before distribution.
- Retain upstream notices and review any notices for bundled third-party code
  when preparing a release. This file is not a replacement for those notices.

## libzip and zlib

- [libzip 1.12.1](https://github.com/nih-at/libzip/tree/8e037534ccd62f444abbe4ce265443ee74bbfeb3),
  BSD 3-Clause. See the pinned source's `LICENSE` for its copyright and redistribution terms.
- [zlib 1.3.2](https://github.com/madler/zlib/tree/da607da739fa6047df13e66a2af6b8bec7c2a498),
  zlib licence. See the pinned source's `LICENSE`.
- CMake fetches both into the build directory and links the static libraries.
  Keep the upstream notices with any binary distribution.

SQLite remains planned for E2 and is not a build dependency.

## Project licence

WaveCrate's own distribution licence is undecided. No licence for the application
has been selected by creating this scaffold.
