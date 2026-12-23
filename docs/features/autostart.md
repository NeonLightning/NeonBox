[All features](../README.md) · [Desktop overview](../desktop.md)

# Autostart

Eligible XDG applications start automatically at login. A user file overrides a system file with the same name. Hidden, disabled, unavailable and desktop-excluded entries are skipped. Uncheck an entry and save to opt out in NeonBox. Restarting the panel does not run login applications again.

Open **NeonBox Autostart** or run `neonbox-autostart`. The list refreshes on open and on **Refresh**. It reads the XDG configuration search path, the NeonBox session launcher and startup programs, the optional `~/.config/neonbox/autostart` script, and systemd user units where available. User login dependencies and other active or enabled units are grouped separately. A service can be installed or active without being launched by this session. Session and service rows are informational. The script is listed as one source because its commands can depend on shell logic.

**Add from menu** uses the application menu hierarchy. **Add command** accepts an executable name or path. Either choice supports a name, separate switches and a starting folder. Quotes group arguments containing spaces. Shell expansion and pipes require an explicit shell command such as `/bin/sh` with switches `-c 'your command'`. Leaving the folder empty keeps the desktop application's default or uses your home directory for commands. Changes are saved for the next login. Existing desktop files and user service definitions stay untouched.

For a simple test, choose **Add command**, enter `neonbox-clock` as the executable and `--windowed` as the switches. Choose an existing starting folder. Check the next login, then disable the test entry. If a program opens twice, check [session restoration](restore.md) as well as its startup entry.

## KWallet on demand

With KDE Wallet installed, applications can ask D-Bus to activate it. You can leave KWallet Manager out of Autostart. Login integration can unlock a wallet before an application asks for it. An unlocked wallet may allow access without a prompt.

When PAM supplies its KWallet login socket and the standard pam_kwallet_init entry is enabled, NeonBox runs that helper before restoring apps. It waits up to 2.5 seconds for the helper to finish. The wallet may still require interaction.

The private NeonBox portal selects KWallet for sandboxed apps when it is the only Secret backend and there is no explicit Secret preference. For a system broker, put `org.freedesktop.impl.portal.Secret=kwallet` under `[preferred]` in `~/.config/xdg-desktop-portal/neonbox-portals.conf` if needed. Preserve other entries. Log out and back in to reload portal preferences.

Chrome can choose a different password store outside Plasma. For a profile previously used with KWallet 6, fully exit Chrome and launch it with [`--password-store=kwallet6`](https://chromium.googlesource.com/chromium/src/+/HEAD/docs/linux/password_storage.md). Arch launchers that read `~/.config/chrome-flags.conf` also accept the flag on its own line. A different backend may have a different set of saved logins. NeonBox leaves browser profiles and flags alone.

## Implementation and verification

Source files include [src/session/autostart.cpp](../../src/session/autostart.cpp).

Related checks include [test-session](../../tests/test-session), [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
