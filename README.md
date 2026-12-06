# Dotfiles Arch Linux + Hyprland + Quickshell

Konfigurasi desktop Arch Linux minimalis dan ringan berbasis **Hyprland (Lua config)**, **Quickshell** (`QT_QUICK_BACKEND=software` + tuning `jemalloc`), **foot**, **swaybg**, dan **GNU Stow**.

---

## 1. Struktur Direktori `~/dotfiles`

```text
~/dotfiles/
├── hypr/        # Konfigurasi Hyprland (~/.config/hypr/*.lua)
├── quickshell/  # Top bar, panel, menu, OSD, notifikasi, polkit, lock, screenshot, screensaver (~/.config/quickshell/)
├── bin/         # Script utilitas harian (~/.local/bin/*)
├── foot/        # Konfigurasi terminal foot (~/.config/foot/)
├── btop/        # Konfigurasi btop (~/.config/btop/btop.conf)
├── nvim/        # Konfigurasi minimal Neovim (~/.config/nvim/init.lua)
├── bash/        # Konfigurasi shell Bash (~/.bashrc, ~/.bash_profile)
├── themes/      # 24 tema warna, wallpaper native JPG, & aset ASCII screensaver (~/.config/desktop/)
├── systemd/     # User systemd service & override autostart (~/.config/systemd/user/, ~/.config/autostart/)
├── system/      # Snapshot file level-sistem (/etc, /usr/local, /usr/lib, contoh /boot/limine.conf) — JANGAN di-stow ke ~!
└── README.md    # Panduan ini
```

> **Penting:** Hanya **9 paket user** (`hypr`, `quickshell`, `bin`, `foot`, `btop`, `nvim`, `bash`, `themes`, `systemd`) yang dikelola oleh GNU Stow ke `$HOME`. Folder `system/` dideploy manual memakai `sudo` ke root filesystem (`/`).

---

## 2. Paket Minimal Arch Linux (Fresh Install)

Install paket dasar yang dibutuhkan sebelum melakukan stow dan deploy:

```bash
sudo pacman -S --needed \
  stow git base-devel \
  hyprland hyprland-guiutils uwsm xdg-desktop-portal-hyprland \
  quickshell swaybg foot btop \
  grim slurp satty wl-clipboard cliphist wtype \
  cmake ninja layer-shell-qt tesseract tesseract-data-eng \
  snapper btrfs-progs \
  networkmanager bluez bluez-utils pipewire wireplumber pamixer \
  brightnessctl upower power-profiles-daemon \
  greetd polkit libnotify ffmpeg \
  ttf-jetbrains-mono-nerd noto-fonts noto-fonts-emoji
```

---

## 3. Cara Menggunakan GNU Stow

GNU Stow membuat symlink rapi dari `~/dotfiles/<paket>/...` ke `$HOME/...` sehingga semua perubahan config selalu tersimpan di satu repositori.

### A. Stow semua paket sekaligus

```bash
stow --restow --dir="$HOME/dotfiles" --target="$HOME" \
  hypr quickshell bin foot btop nvim bash themes systemd
```

### B. Stow per-paket (jika hanya mengubah satu komponen)

```bash
# Hanya script di ~/.local/bin
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bin

# Hanya Quickshell
stow --restow --dir="$HOME/dotfiles" --target="$HOME" quickshell

# Hanya Hyprland
stow --restow --dir="$HOME/dotfiles" --target="$HOME" hypr

# Paket lain (pilih sesuai kebutuhan)
stow --restow --dir="$HOME/dotfiles" --target="$HOME" foot
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bash
stow --restow --dir="$HOME/dotfiles" --target="$HOME" themes
stow --restow --dir="$HOME/dotfiles" --target="$HOME" systemd
```

### C. Dry-run (simulasi tanpa mengubah file) & Unstow

```bash
# Cek symlink apa saja yang akan dibuat/diubah (dry-run, verbose)
stow -nv --restow --dir="$HOME/dotfiles" --target="$HOME" \
  hypr quickshell bin foot btop nvim bash themes systemd

# Cabut symlink satu paket (misal: foot)
stow -D --dir="$HOME/dotfiles" --target="$HOME" foot
```

### D. Menangani File Bentrok (Conflict) Secara Aman

Jika `stow` menolak karena file lama sudah ada (bukan symlink dari `~/dotfiles`), **backup dulu** sebelum restow:

```bash
mkdir -p "$HOME/dotfiles-backup"
mv "$HOME/.bashrc" "$HOME/dotfiles-backup/"
# Ulangi untuk file lain yang dilaporkan bentrok, lalu jalankan stow kembali:
stow --restow --dir="$HOME/dotfiles" --target="$HOME" bash
```

### E. Menambah Script atau Config Baru agar Tetap Terkelola Stow

- **Script baru** (contoh `my-tool`):
  1. Simpan di `~/dotfiles/bin/.local/bin/my-tool`
  2. Beri izin eksekusi: `chmod +x ~/dotfiles/bin/.local/bin/my-tool`
  3. Jalankan: `stow --restow --dir="$HOME/dotfiles" --target="$HOME" bin`
  4. Otomatis tersedia di `~/.local/bin/my-tool`!
- **Config baru di paket existing** (misal plugin Quickshell atau file Lua Hyprland): simpan langsung di dalam `~/dotfiles/<paket>/...` lalu jalankan `stow --restow --dir="$HOME/dotfiles" --target="$HOME" <paket>`.

---

## 4. Cara Deploy Folder `system/` ke Path Sistem

Folder `~/dotfiles/system/` menyimpan salinan utuh semua konfigurasi root (`/etc`, `/usr/local`, `/usr/lib`, dan contoh `/boot/limine.conf`). Deploy per komponen dengan `sudo`:

### A. `greetd`, PAM, dan Quickshell Greeter

```bash
cd "$HOME/dotfiles/system"

# Config greetd & environment sesi
sudo install -Dm644 etc/greetd/config.toml /etc/greetd/config.toml
sudo install -Dm644 etc/greetd/arch-session.env /etc/greetd/arch-session.env

# Config PAM (autologin, greeter, dan lockscreen Quickshell)
sudo install -Dm644 etc/pam.d/arch-login /etc/pam.d/arch-login
sudo install -Dm644 etc/pam.d/greetd-greeter /etc/pam.d/greetd-greeter
sudo install -Dm644 etc/pam.d/desktop-lock-password /etc/pam.d/desktop-lock-password

# Greeter Quickshell + helper wait-drm
sudo mkdir -p /usr/local/share/desktop-greeter
sudo cp -a usr/local/share/desktop-greeter/. /usr/local/share/desktop-greeter/
sudo install -Dm755 usr/local/bin/arch-wait-drm /usr/local/bin/arch-wait-drm
sudo install -Dm644 etc/systemd/system/greetd.service.d/10-wait-drm.conf \
  /etc/systemd/system/greetd.service.d/10-wait-drm.conf
```

### B. Shutdown Splash (`arch-shutdown-splash`) & Faster Shutdown

Pada saat reboot/shutdown, monitor eksternal dimatikan langsung (DPMS off + `FBIOBLANK`), sedangkan layar internal laptop (`eDP-1`) menampilkan animasi geometris `KAYE` sekali jalan (*random-once*) lalu menetap ke wordmark statis yang diteruskan mulus oleh `arch-shutdown-splash` tanpa replay.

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

### C. Boot LUKS Splash (tanpa Plymouth), Battery Charge Limit, & `mkinitcpio`

```bash
cd "$HOME/dotfiles/system"

# Aset Quickshell boot splash (initramfs)
sudo mkdir -p /usr/local/share/desktop-boot-splash
sudo cp -a usr/local/share/desktop-boot-splash/. /usr/local/share/desktop-boot-splash/

# Hook initcpio (desktop-splash & battery-limit)
sudo install -Dm644 etc/initcpio/install/desktop-splash /etc/initcpio/install/desktop-splash
sudo install -Dm644 etc/initcpio/hooks/desktop-splash /etc/initcpio/hooks/desktop-splash
sudo install -Dm644 etc/initcpio/install/battery-limit /etc/initcpio/install/battery-limit
sudo install -Dm644 etc/initcpio/hooks/battery-limit /etc/initcpio/hooks/battery-limit

# Batas cas baterai 80% (initramfs + udev + resume sleep)
sudo install -Dm644 etc/battery-charge-limit /etc/battery-charge-limit
sudo install -Dm755 usr/local/bin/apply-battery-charge-threshold /usr/local/bin/apply-battery-charge-threshold
sudo install -Dm644 etc/udev/rules.d/99-battery-charge-threshold.rules /etc/udev/rules.d/99-battery-charge-threshold.rules
sudo install -Dm755 usr/lib/systemd/system-sleep/battery-charge-threshold /usr/lib/systemd/system-sleep/battery-charge-threshold

# Pacman hook & mkinitcpio
sudo install -Dm644 etc/pacman.d/hooks/90-boot-splash.hook /etc/pacman.d/hooks/90-boot-splash.hook
sudo install -Dm644 etc/mkinitcpio.conf /etc/mkinitcpio.conf
sudo install -Dm644 etc/mkinitcpio.d/linux.preset /etc/mkinitcpio.d/linux.preset

# Rebuild initramfs (default dengan splash + fallback teks)
sudo mkinitcpio -P
sudo udevadm control --reload-rules && sudo udevadm trigger
```

### D. `logind` (Suspend Lock Delay), `sysctl` (Quiet Printk), & Timed Passwordless `sudo`

```bash
cd "$HOME/dotfiles/system"

sudo install -Dm644 etc/systemd/logind.conf.d/20-inhibit-delay.conf \
  /etc/systemd/logind.conf.d/20-inhibit-delay.conf
sudo install -Dm644 etc/sysctl.d/20-quiet-printk.conf \
  /etc/sysctl.d/20-quiet-printk.conf
sudo sysctl --system

# Umpan balik bintang password sudo + helper timed passwordless sudo (NOTAFTER + auto-expire)
visudo -cf etc/sudoers.d/10-pwfeedback \
  && sudo install -Dm440 etc/sudoers.d/10-pwfeedback /etc/sudoers.d/10-pwfeedback
sudo install -Dm755 usr/local/bin/desktop-sudo-passwordless /usr/local/bin/desktop-sudo-passwordless
sudo install -Dm644 etc/tmpfiles.d/desktop-nopasswd-sudo.conf /etc/tmpfiles.d/desktop-nopasswd-sudo.conf
```

> **Penggunaan Timed Passwordless Sudo:** Defaultnya `sudo` selalu meminta password. Untuk mengaktifkan sementara (15m / 30m / 1h / 1d / permanen), klik ikon **`󰟵`** yang muncul saat hover di sebelah **Night Light** pada top bar, lewat `Super + Space` → `Toggle` → `Passwordless Sudo`, atau jalankan `sudo-passwordless 15` di terminal. Saat aktif, ikon **`󰟵`** menyala merah di top bar (klik sekali untuk menonaktifkan lebih awal; jika berdurasi, otomatis mati saat waktu habis maupun setelah reboot).

### E. Bootloader Limine (`/boot/limine.conf`)

Konfigurasi memakai `timeout: 0` + `quiet: yes` agar langsung boot ke Arch tanpa menampilkan menu dan tanpa teks terminal (tahan `Shift`/`Space`/`Esc` saat boot untuk membuka menu dan memilih **Fallback — Text Mode**).

1. Cek `PARTUUID` partisi LUKS root terlebih dahulu:
   ```bash
   sudo blkid
   ```
2. Salin template `~/dotfiles/system/boot/limine.conf.example` ke `/boot/limine.conf` dan ganti `<LUKS-PARTUUID>`:
   ```bash
   sudo install -Dm600 "$HOME/dotfiles/system/boot/limine.conf.example" /boot/limine.conf
   sudo $EDITOR /boot/limine.conf
   ```

### F. Snapper Root Snapshots (Hanya saat `pacman -Syu`, Maks 3 Snapshot)

Snapshot root Btrfs dibuat **hanya sebelum full system upgrade (`pacman -Syu`)**, bukan setiap `pacman -S <paket>`, dan dibatasi ketat maksimal **3 snapshot** (tanpa timeline per jam/hari):

```bash
cd "$HOME/dotfiles/system"

# Konfigurasi Snapper root (NUMBER_LIMIT=3, TIMELINE_CREATE=no)
sudo install -Dm640 etc/snapper/configs/root /etc/snapper/configs/root
sudo install -Dm644 etc/conf.d/snapper /etc/conf.d/snapper
sudo systemctl disable --now snapper-timeline.timer 2>/dev/null || true
sudo systemctl enable --now snapper-cleanup.timer

# Pacman PreTransaction hook khusus pacman -Syu
sudo install -Dm755 usr/local/bin/desktop-pacman-snapshot /usr/local/bin/desktop-pacman-snapshot
sudo install -Dm644 etc/pacman.d/hooks/05-snapper-sysupgrade.hook \
  /etc/pacman.d/hooks/05-snapper-sysupgrade.hook
```

Gunakan perintah `snapshots list` / `snapshots create` / `snapshots cleanup` / `snapshots delete <nomor>` untuk mengelola snapshot dari terminal.

### G. Aktifkan Service Systemd

```bash
sudo systemctl daemon-reload
sudo systemctl enable greetd.service arch-shutdown-splash.service \
  NetworkManager.service bluetooth.service upower.service power-profiles-daemon.service

# User service (kunci layar otomatis sebelum suspend/lid-close)
systemctl --user daemon-reload
systemctl --user enable --now desktop-sleep-lock.service
```

### H. Langkah Rollback Aman

- **Boot gagal / splash bermasalah:** Pada menu Limine, pilih **`Arch Linux (Fallback — Text Mode)`** (memakai `initramfs-linux-fallback.img` + `loglevel=3`). Setelah masuk shell, hapus `desktop-splash` dari baris `HOOKS=` di `/etc/mkinitcpio.conf` lalu jalankan `sudo mkinitcpio -P`.
- **Matikan shutdown splash:** `sudo systemctl disable --now arch-shutdown-splash.service` dan hapus drop-in `*-shutdown-splash.conf`, lalu `sudo systemctl daemon-reload`.
- **Matikan batas baterai 80%:** `battery-limit off` atau hapus `/etc/udev/rules.d/99-battery-charge-threshold.rules` dan `/usr/lib/systemd/system-sleep/battery-charge-threshold`.

---

## 5. Panduan Harian: Tema, Screensaver, & Shortcut

### Tema & Wallpaper

- **Ganti tema langsung (live reload bar, foot, btop, Hyprland, GTK, & wallpaper):**
  ```bash
  theme-set nord
  theme-set tokyo-night
  ```
- **Ganti wallpaper:**
  ```bash
  theme-bg-next                     # Ganti ke wallpaper berikutnya di tema aktif
  theme-bg-set /path/ke/gambar.jpg  # Pakai gambar kustom & ingat untuk tema aktif
  theme-bg-set --restore            # Pulihkan wallpaper tema aktif (dipanggil otomatis saat login)
  ```
- **Install tema baru** (format folder `colors.toml` + `backgrounds/`):
  ```bash
  theme-install /path/atau/url-git-tema
  ```

### Screensaver (`KAYE` ASCII)

- Aset ASCII tersimpan di `~/dotfiles/themes/.config/desktop/branding/screensaver.txt` (otomatis ter-stow ke `~/.config/desktop/branding/screensaver.txt`).
- Mengikuti palet warna tema aktif secara otomatis (`colors.toml`) dengan 6 efek animasi (`beams`, `decrypt`, `rain`, `waves`, `slide`, `print`).
- Otomatis aktif setelah **150 detik** idle (sebelum auto-lock di **300 detik**), dapat diubah di `~/dotfiles/quickshell/.config/quickshell/config/shell.json` (`idle.screensaver` & `idle.lock`). Tidak aktif bila **Stay Awake** menyala atau ada aplikasi yang menahan `org.freedesktop.ScreenSaver` (mis. video fullscreen).
- Perintah manual:
  ```bash
  screensaver                  # Jalankan mode auto-cycle di semua monitor
  screensaver --effect decrypt # Jalankan 1 efek spesifik
  screensaver --stop           # Hentikan screensaver yang sedang berjalan
  ```

### Shortcut Penting Hyprland

| Shortcut | Fungsi |
| :--- | :--- |
| `Super + Space` | Menu utama (Apps, Appearance, Capture, Toggle, System) |
| `Super + Alt + Space` | App launcher cepat |
| `Super + K` | Daftar seluruh keybinding interaktif |
| `Super + Escape` | Menu System (Screensaver, Lock, Suspend, Logout, Reboot, Shutdown) |
| `Super + Ctrl + T` / `Super + Shift + Ctrl + Space` | Theme Picker |
| `Super + Ctrl + W` | Wallpaper / Background Picker |
| `Super + Ctrl + Space` | Next Background (`theme-bg-next`) |
| `Super + Alt + L` | Jalankan Screensaver |
| `Super + Ctrl + L` | Lock screen |
| `Print` / `Super + Ctrl + Alt + C` | Screenshot & editor anotasi inline (`desktop-snap`) |
| `Super + Ctrl + V` | Clipboard manager |
| `Super + Ctrl + E` | Emoji picker |
| `Super + Ctrl + A / B / N / P / D` | Panel Audio / Bluetooth / Network / Power / Display |
| `Super + ,` / `Super + Shift + ,` | Aksi notifikasi terakhir / Dismiss semua notifikasi |
| `Super + Ctrl + Alt + ,` | Toggle Do Not Disturb (DND) |
