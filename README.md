# Kairn

**Kairn** is a fast, native Kopia Backup & Restore Manager built for **Omarchy** and standard Linux desktops using **C++17**, **Qt6 Quick (QML)**, and **CMake**.

It gives you zero-anxiety backup health clarity, effortless file and version recovery, safe local & NAS source/schedule management, live deduplication & storage analytics, and filterable run diagnostics — without blocking startup behind a password wall.

![Kairn Overview (Dark Theme)](docs/screenshots/overview-dark.png)

## Screenshots

| Overview (Light Theme) | Snapshots & File Browser |
| :---: | :---: |
| ![Overview Light](docs/screenshots/overview-light.png) | ![Snapshots and Restore](docs/screenshots/snapshots.png) |
| *Tracks Omarchy light/dark palettes live with WCAG-safe contrast* | *Timeline, folder browser, file versions, diff, FUSE mount & Safe Restore* |

| Sources & Schedule | Storage Analytics |
| :---: | :---: |
| ![Sources and Schedule](docs/screenshots/sources-schedule.png) | ![Storage Analytics](docs/screenshots/storage-analytics.png) |
| *Local & NAS sources with dry-run estimates and systemd timer editor* | *Deduplication funnel, per-source footprint, and 30-run storage trend* |

| Activity & Live Diagnostics |
| :---: |
| ![Activity and Diagnostics](docs/screenshots/activity-diagnostics.png) |
| *Pinned live backup progress, run history, and filterable redacted logs* |

## Features

- **Overview**: Status hero with semantic health stripe, 4 KPI cards (Snapshots, Stored Footprint, Efficiency, Schedule & Maintenance), 3-state NAS/removable mount health (`Mounted` green, `Offline · Skipped Safely` calm neutral/blue, `Path Missing` red), and recent backup activity.
- **Snapshots & Safe Restore**: Master-detail snapshot timeline, directory browser with search and multi-select, file version history, text preview, diff against previous snapshot, FUSE mount/unmount, and a **Safe Restore Wizard** defaulting to an isolated folder (`~/Restores/<source>-<timestamp>`) with free-space pre-checks and gated atomic overwrite.
- **Sources & Schedule**: Manage local and network/NAS backup folders with dry-run size estimation (`kopia snapshot estimate`) before applying, sticky atomic diff bar, and systemd timer schedule editor (`OnCalendar`, `RandomizedDelaySec`, pause/resume).
- **Policies & Storage Analytics**: Scope-aware retention policy editor (Global or per-source overrides with prune-risk confirmation), ignore pattern presets, HiDPI native Qt charts (Deduplication & Compression Funnel, Per-Source Footprint, 30-Run Storage Trend), maintenance controls, and integrity verification.
- **Activity & Diagnostics**: Pinned live job progress card (with close confirmation while active), automatic failure classification banner (missing NAS subpath, network/S3 unreachable, repo lock, permissions, disk full), chronological run history, filterable monospace log viewer, and redacted diagnostic export.
- **Headless CLI**: Scriptable unprivileged queries requiring no display (`WAYLAND_DISPLAY`/`DISPLAY` unset):
  - `kairn status [--json]` — active profile, systemd timer/service, managed sources, live NAS mount health, and latest run
  - `kairn profiles [--json]` — discovered and saved backup profiles
  - `kairn runs [--json]` — recent backup runs parsed from `journald`

## Safety & Privilege Architecture

Kairn enforces security and data-safety boundaries in both its build graph and runtime protocol:

- **Two-Tier Zero-Prompt Startup**: System repositories (e.g., `/etc/kopia/repository.config` managed by `kopia-backup.timer`/`kopia-backup.service` and `/usr/local/bin/kopia-backup`) open immediately without root to display live schedule, NAS mount state, configured paths, and `journalctl` runs. Privileged repository operations unlock on demand via session-scoped Polkit authentication (`U`). User repositories (`~/.config/kopia/repository.config`) open unlocked automatically.
- **Linker-Enforced Core-Only Helper**:
  - `kairn_engine`: Static library linking **only** `Qt6::Core`, `Qt6::Network`, and `Qt6::DBus` (zero GUI libraries).
  - `kairn-helper`: Small JSON-RPC 2.0 broker linking **only** `kairn_engine` (zero `Qt6Gui`/`Qml`/`Quick`/Wayland/X11 dependencies), spawning absolute binaries without a shell, enforcing an allowlisted RPC schema, per-config `flock` concurrency locking, parent-death cleanup (`PR_SET_PDEATHSIG`), and automatic FUSE unmount on exit.
  - `kairn_ui` / `kairn`: Live-themed Qt6 Quick GUI and headless CLI.
- **Data Protection Guardrails**:
  - Non-destructive isolated restore default; in-place restore defaults to skip-existing, and overwrite requires explicit confirmation and forces `--write-files-atomically`.
  - Wrapper script edits span-replace only `LOCAL_PATHS`/`SYNOLOGY_PATHS`, validate with `bash -n`, preserve permissions/non-array bytes, back up `.bak`, and write atomically with rollback.
  - Schedule edits write validated systemd drop-ins (`systemd-analyze calendar` + `systemd-analyze verify`) without modifying base unit files.
  - `kopia snapshot verify` defaults to `--verify-files-percent=0` (metadata-only) and warns before incurring cloud egress downloads.
  - Diagnostic exports and failure logs automatically redact passwords, S3/IDrive keys, bearer tokens, and URL credentials.

## Omarchy & Generic Linux Support

- **On Omarchy**: Automatically tracks live theme switches (`~/.local/state/omarchy/current/theme/colors.toml`, light/dark mode, WCAG contrast adjustments for secondary text), Hyprland window corner rounding (`.socket2.sock`), shell text size (`~/.config/omarchy/shell.toml`), live language & RTL mirroring (`~/.config/omarchy/language` — English, Danish, Arabic), `xdg-desktop-portal` file pickers, and Polkit context hints (`omarchy-shell -q omarchy.polkit expect`).
- **On Standard Linux**: Degrades cleanly with a dark fallback palette, system `QLocale`, standard Polkit (`pkexec`), and standard `qt6-base`/`qt6-declarative`/`qt6-svg` runtime dependencies.

## Keyboard Shortcuts

| Shortcut | Action |
| --- | --- |
| `1` – `5` | Switch views (Overview, Snapshots, Sources, Policies, Activity) |
| `B` / `Space` | Start backup (on Overview) |
| `U` | Unlock or lock system repository |
| `R` | Refresh status and snapshots |
| `/` | Focus file or log filter |
| `V` | Toggle file version history (on Snapshots) |
| `Ctrl+Shift+R` | Open Safe Restore Wizard |
| `Ctrl+P` | Open Profile Switcher |
| `?` / `F1` | Show or hide Keyboard Shortcuts overlay |
| `Esc` | Close dialog / safe cancel |
| `Q` / `Ctrl+Q` | Quit Kairn |

Single-key shortcuts pause automatically while typing in text inputs or when a modal dialog is open.

## Building & Testing

Dependencies: `cmake`, a C++17 compiler, `qt6-base`, `qt6-declarative`, `qt6-svg`, and `kopia` (for integration tests and live repo access).

```bash
./bin/build
./bin/test        # Runs kairn_unit_tests, kairn_integration_tests, kairn_ui_tests (offscreen) + qmllint
./bin/test -V     # Verbose test output
```

All tests are hermetic (using temporary local Kopia repositories in `QTemporaryDir`) and never touch `/etc/kopia`, system systemd units, `/usr/local/bin/kopia-backup`, or remote cloud storage.

### Demo Mode

Preview all screens and edge states without connecting to a real repository:

```bash
./build/kairn --demo
./build/kairn --demo --page=0 --demo-state=nas-offline
./build/kairn --demo --page=3 --subtab=2
```

## Installation

### Local User Install (`~/.local`)

```bash
./bin/build
cmake --install build --prefix ~/.local
update-desktop-database ~/.local/share/applications 2>/dev/null || true
```

This installs:
- `~/.local/bin/kairn`
- `~/.local/lib/kairn/kairn-helper`
- `~/.local/share/applications/kairn.desktop`
- `~/.local/share/icons/hicolor/scalable/apps/kairn.svg`

### Optional System Polkit Install (for Unlocking Root/System Repositories)

The Polkit policy (`share/org.kairn.helper.policy`) authorizes `pkexec` strictly for `/usr/lib/kairn/kairn-helper` using `auth_admin_keep` (session-scoped unlock). To enable one-click Polkit unlocking for root-owned system repositories such as `/etc/kopia/repository.config`:

```bash
sudo install -Dm755 build/kairn-helper /usr/lib/kairn/kairn-helper
sudo install -Dm644 share/org.kairn.helper.policy /usr/share/polkit-1/actions/org.kairn.helper.policy
```

(Or install the entire package to `/usr` via `sudo cmake --install build --prefix /usr`.)

## License

MIT — see [LICENSE](LICENSE).
