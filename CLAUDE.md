# Koolaid Man: notes for Claude

- A JUCE 8 beat-drop and transition plug-in (VST3, AU, Standalone). `src/` holds everything; the engine (no UI) is the
  `KOOLAID_CORE_SOURCES` list in `CMakeLists.txt`, the rest is the plug-in and its screen.
- The owner is a musician, not a programmer: explain things in plain language, no jargon. They use Cubase on Windows.
- **The in-app manual** is `docs/MANUAL.md` (built into the plug-in): update it in the same commit whenever behaviour,
  a button's name or a step changes.
- Build and test (Linux needs the packages listed in `.github/workflows/build.yml`):
  `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKOOLAID_BUILD_TESTS=ON && cmake --build build`, then
  `./build/KoolaidTests_artefacts/Release/KoolaidTests "$PWD/test-wavs"` (and `- 44100`, `- 96000`), the host test
  (`xvfb-run -a ./build/KoolaidHostTest_artefacts/Release/KoolaidHostTest <the .vst3> beat.wav`) and the UI snapshot
  (`xvfb-run -a ./build/KoolaidSnapshot_artefacts/Release/KoolaidSnapshot snapshot.png beat.wav 1.0`), as CI does.
- CI sets the version to 1.0.<run number>; the Windows installer is the "KoolaidMan-Windows-Installer" artifact.
- Never commit anything read from the owner's computer (logs can contain their file names).
- **The Grabber Audio Cloud** (working away from home, five apps): the plan is `docs/CLOUD-PLAN.md` in Song Savant
  (https://github.com/DK7602/song-savant). The server and the shared `grabber_cloud` module live in
  https://github.com/DK7602/grabber-audio-cloud (`ThirdParty/grabber_cloud` is a copy: change it there first, with its
  tests, then copy it here). Koolaid Man's part (step 4) is tracked in `docs/CLOUD-PROGRESS.md`: carry on from the first
  unticked item, committing and pushing after each piece. The sync code is like a password: never log it or put it in a
  file name, and nothing about the cloud happens until the owner turns it on.
