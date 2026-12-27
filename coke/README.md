# Coke

[Coke](https://github.com/aktionkokain/coke) (MIT, by aktionkokain) adds window modes, F11, UI re-layout after a resize and an FPS counter.
Our DLL loads it as `coke_gl.dll`: game -> Anthracite -> Coke -> Windows OpenGL. `install.ps1` copies it, its Cold War profile and `coke_config.ini`.

Built from commit 85b273f with one fix, `window-hook.patch`: Coke could hook the window on top of Windows' own OpenGL hook, and the two
then called each other until the stack overflowed.

    git clone https://github.com/aktionkokain/coke.git ext/coke
    git -C ext/coke checkout 85b273f
    git -C ext/coke apply ../../coke/window-hook.patch
    cargo build --locked --release        (run in ext/coke)

- Keys: F11 window or fullscreen, F10 FPS counter, F9 writes the UI layout to `coke.log`. Ours are Ctrl+Shift+F5, F6 and F12.
- Coke checks a fingerprint of the game's code. Any patch of ours to game code must be applied after that check.
- `check_updates` is off, so it never contacts GitHub. `forced_exit` is off, so the game shuts down normally.
