# FarToml tests

Target environment: MSVC 14.16.27023 x64, Visual Studio 2017 Build Tools,
Windows SDK 10.0.17763.0, C++17. Run `build-tests.cmd` from this directory.

The script builds and runs three test suites:

- `tomldoc-test.cpp` — source text, comments, ranges and source index.
- `toml11tree-test.cpp` — toml11 4.4.0 ordered-value adapter.
- `tomldocument-test.cpp` — document facade, panel rows and navigation.

The existing `../toml11` checkout is used as-is and is not modified.
