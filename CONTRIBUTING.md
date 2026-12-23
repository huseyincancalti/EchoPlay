# Contributing

Bug reports, translations and code are welcome.

## Report a bug

Open an [issue](https://github.com/huseyincancalti/EchoPlay/issues/new) and include:

- EchoPlay version and Windows version
- The steps that lead to the problem, and which recorder made the clip
- A screenshot, and what **Media info** (`I`) shows for the file

## Suggest a feature

Open an [issue](https://github.com/huseyincancalti/EchoPlay/issues/new) that says what you want to do and why.

## Send a pull request

You need 64-bit Windows 10 or 11, [Git for Windows](https://git-scm.com) (run the scripts in its Bash) and Python 3. Inno Setup 6 is only needed for the installer.

```bash
bash tools/setup-dev.sh   # one time: Qt, CMake, Ninja and libmpv into ~/.echoplay-dev
bash tools/check.sh v2    # configure, build and the unit tests
bash tools/e2e.sh         # opens the real player window and drives it
```

Branch from `main` (for example `fix/resume-position`). In the pull request, say what changed, why, and how you checked it. CI builds and tests it on Windows.

The app is in `app/`. The 1.x scripts in `mpv/` still serve macOS and Linux and only take bug fixes.

## Add a language

Copy `app/lang/en.json` to `<code>.json`, translate the values and set `lang_name` to the language's own name. EchoPlay lists it by itself. Send it as a pull request.

## Change the theme

Colors, radii, blur, fonts and opacity are tokens in `app/theme/theme.json`.

## Contact

karakedidub@gmail.com
