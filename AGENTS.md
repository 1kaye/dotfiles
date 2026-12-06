# Agent Guidelines (`dotfiles`)

Rules and lessons learned from real breakages in this repository. Follow these strictly to avoid repeating them.

## 1. Boot Splash & `initramfs` (`desktop-splash`) — CRITICAL
- **Never uninstall `sway`.** Even though the desktop runs Hyprland, `/etc/initcpio/install/desktop-splash` embeds `sway`, `seatd`, and `quickshell` into `initramfs` for the graphical LUKS unlock screen. Removing `sway` causes `mkinitcpio` to fail (`ERROR: binary not found: 'sway'`).
- **Preserve the `Logo.qml` property contract** when updating `/usr/local/share/desktop-boot-splash/Logo.qml`:
  `/usr/local/share/desktop-boot-splash/Splash.qml` binds `color`, `autoPlay`, `speedMultiplier`, and `startDelayMs` on `Logo`. If any of those properties are missing, `Splash.qml` fails to load during boot and leaves a **black screen with no LUKS input field**.
- **Only use QML modules bundled by `/etc/initcpio/install/desktop-splash`** (`QtQuick`, `QtQuick/Shapes`, `Quickshell`, `Quickshell/Wayland`, `Quickshell/I3`, `Quickshell/Io`). Do not import `QtQuick.Controls` or `QtQuick.Layouts` in boot-splash QML.
- **Test before running `mkinitcpio -P`**: run `/usr/lib/qt6/bin/qmllint` on `/usr/local/share/desktop-boot-splash/Splash.qml` and `Logo.qml` and ensure 0 errors.

## 2. Quickshell (`QT_QUICK_BACKEND=software`)
- **Use `Canvas.Image`, never `Canvas.FramebufferObject`** in `Canvas` items (`KayeWordmark.qml`, `screensaver/shell.qml`). Quickshell runs with `QT_QUICK_BACKEND=software`.
- **Keep corners sharp (`radius: 0`)** when `Style.cornerRadius === 0`; avoid `scale` animations on small circles or `antialiasing: true` hacks that artifact in software rendering.
- **IPC targets called in-process via `IpcRegistry.call(...)` must use `ShellIpc`**, not raw `IpcHandler`.
- **Call binaries from `PATH`**, not `root.shellRootPath + "/bin/..."` — all compiled helpers live in `~/.local/bin/` (via `bin/.local/bin/`).

## 3. Hyprland & GNU Stow (`hypr/.config/hypr/`)
- **Re-stow after adding/moving files**: `~/.config/hypr/` and `~/.local/bin/` use per-file symlinks. Run `stow --restow --dir="$HOME/dotfiles" --target="$HOME" hypr bin` whenever files are added, deleted, or moved into `apps/` or `lib/`.
- **Preserve `desktop.*` contracts**: C binaries in `src/` and `bin/.local/bin/hypr-keybindings` call `desktop.universal_paste`, `desktop.workspaces.focus`, and `desktop.monitor_settings.update_gdk_scale` directly.
- **`hl.dispatch` syntax**: pass Lua function references without `()` (e.g. `desktop.universal_paste`, not `desktop.universal_paste()`).
- **`hl.window_rule` sizes**: use integer pixel dimensions (`size = { 960, 540 }`), not percentage strings like `"75%"`.
- **Verify with `hyprctl reload && hyprctl configerrors`** after any Hyprland config change.

## 4. C Binaries (`src/`)
- Rebuild modified `src/*.c` files with `make -C /home/ikaye/dotfiles/src <target>` (`musl-gcc`, `-Wall -Wextra`) and fix all warnings before finishing.
- Keep `src/Makefile` targets compiled with zero warnings; signature mismatches (e.g. `run_cmd_alloc` / `qs_ipc_call`) are caught by `-Wall`.

## 5. Privilege Elevation
- In a GUI session, use `pkexec` (with `BypassSandbox: true`).
- If the user is in a text TTY without a Polkit agent, cancel `pkexec` and provide the exact `sudo` command for the user to run.
