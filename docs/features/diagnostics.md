[All features](../README.md) · [Desktop overview](../desktop.md)

# Diagnostics and recovery

**Diagnostics.** Open Control Center → Diagnostics or run `build/private/build/neonbox-qt diagnostics` for JSON. Refresh checks service ownership, D-Bus activation, login components and audio sockets. Check libraries runs `native/check-libraries` on the installation. Copy report includes scan results. A detected policy or service does not guarantee that a password or privileged action will succeed.

## Shell or login failure

The session starts a separate supervisor for the panel, background, toolbars and tray. It restarts the shell after a failure without replaying login actions. Repeated failures back off from 250 ms to 30 seconds. The supervisor exits with the compositor. A compositor failure still ends the Wayland session.

After running the session installer, choose **NeonBox Recovery** from the login screen or run `native/session --recovery` from a separate authenticated seat. This starts a minimal compositor configuration and Diagnostics. Super+R opens tools and Super+Shift+Esc logs out. The recovery session skips the normal panel, user autostart, display restoration and automatic locking. Log out before leaving the computer unattended. The last startup failure is recorded under `~/.local/state/neonbox/last-failure`. A normal login uses the existing session restoration preference after a crash.

## Session requirements

The session uses the current user bus and can start `dbus-run-session` if necessary. It creates a temporary private runtime directory when one is missing. libseat selects the backend automatically. Use `NEONBOX_SEAT_BACKEND=seatd` to select an available seatd service explicitly. Suspend and lock notifications use login1, provided by systemd-logind or elogind. Without login1 the user can still lock with a configured locker, blank displays and use the desktop. Autostart lists session D-Bus names when systemd user units are unavailable.

## Implementation and verification

Source files include [native/doctor](../../native/doctor), [native/session](../../native/session), [src/settings/diagnostics.inc](../../src/settings/diagnostics.inc).

Related checks include [test-doctor](../../tests/test-doctor), [test-renderer](../../tests/test-renderer), [test-recovery](../../tests/test-recovery). See the [test guide](../../tests/README.md) for dependencies and scope.
