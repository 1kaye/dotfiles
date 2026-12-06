# Arch Linux + Hyprland + Quickshell Dotfiles

Minimalist, lightweight Arch Linux desktop configuration built around **Hyprland (modular Lua)**, **Quickshell** (`QT_QUICK_BACKEND=software` + `jemalloc` tuning), **C helpers** (`musl-gcc`), **foot**, **swaybg**, and **GNU Stow**.

---

## 1. Repository Structure (`~/dotfiles`)

```text
~/dotfiles/
├── hypr/        # Modular Hyprland Lua config (~/.config/hypr/{apps,lib}/*.lua)
├── quickshell/  # Pure Quickshell bar, panels, menu, toggle, OSD, notifications, polkit, lock, screensaver (~/.config/quickshell/)
├── src/         # Static C helpers built with musl-gcc into bin/.local/bin/
├── bin/         # Compiled helpers & interactive TUI wrappers (~/.local/bin/*)
├── foot/        # foot terminal config (~/.config/foot/)
├── btop/        # btop config (~/.config/btop/btop.conf)
├── nvim/        # Minimal Neovim config (~/.config/nvim/init.lua)
├── bash/        # Bash config (~/.bashrc, ~/.bash_profile)
├── themes/      # App color templates & branding (~/.config/desktop/); heavy theme packs are gitignored
├── systemd/     # User systemd services & autostart overrides (~/.config/systemd/user/, ~/.config/autostart/)
├── system/      # Root-level config snapshots (/etc, /usr/local, /usr/lib, /boot/limine.conf.example) — NEVER stow to ~!
├── AGENTS.md    # Repository safety rules and lessons learned
└── README.md    # This guide
```

> **Important:** Only the **9 user packages** (`hypr`, `quickshell`, `bin`, `foot`, `btop`, `nvim`, `bash`, `themes`, `systemd`) are stowed into `$HOME`. The `system/` directory is deployed manually with `sudo` to `/`.

---

## 2. Minimal Arch Linux Packages (Fresh Install)

Install the base packages before stowing and deploying:

```bash
sudo pacman -S --needed \
  stow git base-devel musl \
  hyprland hyprland-guiutils uwsm xdg-desktop-portal-hyprland \
  quickshell sway swaybg foot btop fzf jq \
  grim slurp satty wl-clipboard wtype \
  cmake ninja layer-shell-qt tesseract tesseract-data-eng \
  snapper btrfs-progs \
  networkmanager bluez bluez-utils pipewire wireplumber pamixer \
  brightnessctl upower power-profiles-daemon \
  greetd polkit libnotify ffmpeg \
  ttf-jetbrains-mono-nerd noto-fonts noto-fonts-emoji
```

*(Note: `sway` is required by the `desktop-splash` `mkinitcpio` hook for the graphical LUKS unlock prompt in `initramfs`.)*

---

## 3. Using GNU Stow

GNU Stow creates symlinks from `~/dotfiles/<package>/...` into `$HOME/...` so all user configs stay tracked in one repository.

### A. Stow all packages

```bash
stow --restow --dir="$HOME/dotfiles" --target="$HOME" \
  hypr quickshell bin foot btop nvim bash themes systemd
```

### B. Stow a single package

```bash
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bin
stow --restow --dir="$HOME/dotfiles" --target="$HOME" quickshell
stow --restow --dir="$HOME/dotfiles" --target="$HOME" hypr
```

### C. Dry-run & Unstow

```bash
# Preview symlinks without modifying files
stow -nv --restow --dir="$HOME/dotfiles" --target="$HOME" \
  hypr quickshell bin foot btop nvim bash themes systemd

# Remove symlinks for one package
stow -D --dir="$HOME/dotfiles" --target="$HOME" foot
```

### D. Resolving Conflicts Safely

If `stow` reports an existing non-symlink file, back it up first before restowing:

```bash
mkdir -p "$HOME/dotfiles-backup"
mv "$HOME/.bashrc" "$HOME/dotfiles-backup/"
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bash
```

### E. Building C Helpers (`src/`)

```bash
make -C "$HOME/dotfiles/src" all
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bin
```

---

## 4. Deploying `system/` to System Paths

`~/dotfiles/system/` holds snapshots of root-level files (`/etc`, `/usr/local`, `/usr/lib`, and `/boot/limine.conf.example`). Deploy per component with `sudo`:

### A. `greetd`, PAM, and Quickshell Greeter

```bash
cd "$HOME/dotfiles/system"

sudo install -Dm644 etc/greetd/config.toml /etc/greetd/config.toml
sudo install -Dm644 etc/greetd/arch-session.env /etc/greetd/arch-session.env

sudo install -Dm644 etc/pam.d/arch-login /etc/pam.d/arch-login
sudo install -Dm644 etc/pam.d/greetd-greeter /etc/pam.d/greetd-greeter
sudo install -Dm644 etc/pam.d/desktop-lock-password /etc/pam.d/desktop-lock-password

sudo mkdir -p /usr/local/share/desktop-greeter
sudo cp -a usr/local/share/desktop-greeter/. /usr/local/share/desktop-greeter/
sudo install -Dm755 usr/local/bin/arch-wait-drm /usr/local/bin/arch-wait-drm
sudo install -Dm644 etc/systemd/system/greetd.service.d/10-wait-drm.conf \
  /etc/systemd/system/greetd.service.d/10-wait-drm.conf
```

### B. Shutdown Splash (`arch-shutdown-splash`) & Faster Shutdown

During reboot/shutdown, external monitors power off immediately (DPMS off + `FBIOBLANK`), while the internal laptop panel (`eDP-1`) plays a one-shot geometric `KAYE` wordmark animation (`KayeWordmark.qml`) and hands off cleanly to `arch-shutdown-splash`.

```bash
cd "$HOME/dotfiles/system"

sudo install -Dm755 usr/local/bin/arch-shutdown-splash /usr/local/bin/arch-shutdown-splash
sudo install -Dm755 usr/local/bin/arch-shutdown-handoff-wait /usr/local/bin/arch-shutdown-handoff-wait
sudo mkdir -p /usr/local/share/desktop-splash
sudo cp -a usr/local/share/desktop-splash/. /usr/local/share/desktop-splash/

sudo install -Dm644 etc/systemd/system/arch-shutdown-splash.service /etc/systemd/system/arch-shutdown-splash.service
sudo install -Dm644 etc/systemd/system/arch-shutdown-hold.service /etc/systemd/system/arch-shutdown-hold.service
sudo install -Dm644 etc/systemd/system/greetd.service.d/20-shutdown-splash.conf \
  /etc/systemd/system/greetd.service.d/20-shutdown-splash.conf
sudo install -Dm644 etc/systemd/system/user@.service.d/10-faster-shutdown.conf \
  /etc/systemd/system/user@.service.d/10-faster-shutdown.conf
sudo install -Dm644 etc/systemd/system/user@.service.d/30-shutdown-splash.conf \
  /etc/systemd/system/user@.service.d/30-shutdown-splash.conf
sudo install -Dm644 etc/systemd/system/session-.scope.d/10-shutdown-splash.conf \
  /etc/systemd/system/session-.scope.d/10-shutdown-splash.conf
sudo install -Dm644 etc/systemd/system.conf.d/faster-shutdown.conf \
  /etc/systemd/system.conf.d/faster-shutdown.conf
```

### C. Boot LUKS Splash (Plymouth-free), Battery Charge Limit, & `mkinitcpio`

```bash
cd "$HOME/dotfiles/system"

# Quickshell boot splash assets (initramfs, uses KayeWordmark in Logo.qml)
sudo mkdir -p /usr/local/share/desktop-boot-splash
sudo cp -a usr/local/share/desktop-boot-splash/. /usr/local/share/desktop-boot-splash/

# initcpio hooks (desktop-splash & battery-limit)
sudo install -Dm644 etc/initcpio/install/desktop-splash /etc/initcpio/install/desktop-splash
sudo install -Dm644 etc/initcpio/hooks/desktop-splash /etc/initcpio/hooks/desktop-splash
sudo install -Dm644 etc/initcpio/install/battery-limit /etc/initcpio/install/battery-limit
sudo install -Dm644 etc/initcpio/hooks/battery-limit /etc/initcpio/hooks/battery-limit

# 80% battery charge limit (initramfs + udev + sleep resume)
sudo install -Dm644 etc/battery-charge-limit /etc/battery-charge-limit
sudo install -Dm755 usr/local/bin/apply-battery-charge-threshold /usr/local/bin/apply-battery-charge-threshold
sudo install -Dm644 etc/udev/rules.d/99-battery-charge-threshold.rules /etc/udev/rules.d/99-battery-charge-threshold.rules
sudo install -Dm755 usr/lib/systemd/system-sleep/battery-charge-threshold /usr/lib/systemd/system-sleep/battery-charge-threshold

# Pacman hook & mkinitcpio
sudo install -Dm644 etc/pacman.d/hooks/90-boot-splash.hook /etc/pacman.d/hooks/90-boot-splash.hook
sudo install -Dm644 etc/mkinitcpio.conf /etc/mkinitcpio.conf
sudo install -Dm644 etc/mkinitcpio.d/linux.preset /etc/mkinitcpio.d/linux.preset

# Rebuild initramfs (default with splash + text fallback)
sudo mkinitcpio -P
sudo udevadm control --reload-rules && sudo udevadm trigger
```

### D. `logind`, `sysctl`, & Timed Passwordless `sudo`

```bash
cd "$HOME/dotfiles/system"

sudo install -Dm644 etc/systemd/logind.conf.d/20-inhibit-delay.conf \
  /etc/systemd/logind.conf.d/20-inhibit-delay.conf
sudo install -Dm644 etc/sysctl.d/20-quiet-printk.conf \
  /etc/sysctl.d/20-quiet-printk.conf
sudo sysctl --system

visudo -cf etc/sudoers.d/10-pwfeedback \
  && sudo install -Dm440 etc/sudoers.d/10-pwfeedback /etc/sudoers.d/10-pwfeedback
sudo install -Dm755 usr/local/bin/desktop-sudo-passwordless /usr/local/bin/desktop-sudo-passwordless
sudo install -Dm644 etc/tmpfiles.d/desktop-nopasswd-sudo.conf /etc/tmpfiles.d/desktop-nopasswd-sudo.conf
```

> **Timed Passwordless Sudo:** By default `sudo` always prompts for a password. Toggle temporary access (`15m` / `30m` / `1h` / `1d` / `permanent`) via the `Toggle` plugin (`Super + Ctrl + O`), the **`󰟵`** bar indicator, or `sudo-passwordless 15`.

### E. Limine Bootloader (`/boot/limine.conf`)

1. Check your LUKS root partition `PARTUUID`:
   ```bash
   sudo blkid
   ```
2. Copy `~/dotfiles/system/boot/limine.conf.example` to `/boot/limine.conf` and replace `<LUKS-PARTUUID>`:
   ```bash
   sudo install -Dm600 "$HOME/dotfiles/system/boot/limine.conf.example" /boot/limine.conf
   sudo $EDITOR /boot/limine.conf
   ```

### F. Snapper Root Snapshots (`pacman -Syu` only, max 3)

```bash
cd "$HOME/dotfiles/system"

sudo install -Dm640 etc/snapper/configs/root /etc/snapper/configs/root
sudo install -Dm644 etc/conf.d/snapper /etc/conf.d/snapper
sudo systemctl disable --now snapper-timeline.timer 2>/dev/null || true
sudo systemctl enable --now snapper-cleanup.timer

sudo install -Dm755 usr/local/bin/desktop-pacman-snapshot /usr/local/bin/desktop-pacman-snapshot
sudo install -Dm644 etc/pacman.d/hooks/05-snapper-sysupgrade.hook \
  /etc/pacman.d/hooks/05-snapper-sysupgrade.hook
```

### G. Enable Systemd Services

```bash
sudo systemctl daemon-reload
sudo systemctl enable greetd.service arch-shutdown-splash.service \
  NetworkManager.service bluetooth.service upower.service power-profiles-daemon.service

systemctl --user daemon-reload
systemctl --user enable --now desktop-sleep-lock.service desktop-monitor-watch.service
```

### H. Safe Rollback

- **Boot splash issue:** Select **`Arch Linux (Fallback — Text Mode)`** in Limine, remove `desktop-splash` from `HOOKS=` in `/etc/mkinitcpio.conf`, and run `sudo mkinitcpio -P`.
- **Disable shutdown splash:** `sudo systemctl disable --now arch-shutdown-splash.service` and remove `*-shutdown-splash.conf` drop-ins, then `sudo systemctl daemon-reload`.
- **Disable 80% battery limit:** Run `battery-limit off` or remove `/etc/udev/rules.d/99-battery-charge-threshold.rules` and `/usr/lib/systemd/system-sleep/battery-charge-threshold`.

---

## 5. Daily Usage: Themes, Screensaver, & Keybindings

### Themes, Fonts, & Wallpapers

- **Switch theme (live reload for bar, foot, btop, Hyprland, GTK, Brave policy, & wallpaper):**
  ```bash
  theme-set nord
  theme-set tokyo-night
  ```
- **Switch wallpaper (with expanding-box transition):**
  ```bash
  theme-bg-set /path/to/image.jpg   # Set custom wallpaper & remember per theme
  theme-bg-set --restore            # Restore active theme wallpaper
  ```
- **Switch monospace font (live reload in Quickshell & new foot windows):**
  ```bash
  desktop-font list
  desktop-font set "JetBrainsMono Nerd Font"
  ```
- **Install a theme** (`colors.toml` + `backgrounds/`):
  ```bash
  theme-install /path/or/git-url
  ```

### Screensaver & Lock Screen (`KAYE` Geometric Wordmark)

- Powered by **`KayeWordmark`** (`Canvas.Image`, software-renderer safe) in `quickshell/.config/quickshell/screensaver/shell.qml` and `plugins/lock/LockView.qml`.
- Cycles across **9 geometric animations** (`k_to_kaye`, `stencil`, `wire_scan`, `shutter`, `cascade`, `decrypt`, `glitch`, `radar`, `echo`) and **5 layouts** (`wordmark`, `monolith`, `totem`, `hud`, `matrix`), synced across all monitors on the lock screen (with a 30s lock-screen idle blank).
- Auto-starts after **150s** idle (before auto-lock at **300s**), configured in `quickshell/.config/quickshell/user-shell.json`.
- Manual CLI:
  ```bash
  screensaver                  # Random auto-cycling wordmark across all monitors
  screensaver --effect radar   # Run a specific animation mode
  screensaver --stop           # Stop running screensaver
  ```

### Key Hyprland Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Super + Space` | Main menu (`Apps`, `Appearance`, `Capture`, `Setup`, `Install`, `Remove`, `Update`, `Keybindings`, `System`) |
| `Super + Alt + Space` | App launcher (`Apps`) |
| `Super + Ctrl + O` | Toggle plugin (`Night Light`, `Stay Awake`, `DND`, `Top Bar`, `Gaps`, `Transparency`, `Passwordless Sudo`) |
| `Super + Ctrl + S` | Setup menu (`Power Profile`, `DNS`, `Battery Limit`, `Git`, `Config`) |
| `Super + Ctrl + Alt + I` | Install menu (`Package`, `AUR`, `Development`, `Web App`, `TUI`, `Theme`) |
| `Super + K` | Interactive keybindings viewer |
| `Super + Escape` | System menu (`Screensaver`, `Lock`, `Suspend`, `Logout`, `Reboot`, `Shutdown`) |
| `Super + Ctrl + T` / `Super + Shift + Ctrl + Space` | Theme picker |
| `Super + Ctrl + W` | Wallpaper / Background picker |
| `Super + Alt + L` | Launch Screensaver |
| `Super + Ctrl + L` | Lock screen |
| `Print` / `Super + Ctrl + Alt + C` | Screenshot & inline annotation (`desktop-snap`) |
| `Super + Ctrl + V` | Clipboard manager |
| `Super + Ctrl + E` | Emoji picker |
| `Super + Ctrl + A / B / N / P / D` | Audio / Bluetooth / Network / Power / Display panels |
| `Super + ,` / `Super + Shift + ,` | Act on last notification / Dismiss all |
| `Super + Ctrl + Alt + ,` | Toggle Do Not Disturb (DND) |
