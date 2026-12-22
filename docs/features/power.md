[All features](../README.md) · [Desktop overview](../desktop.md)

# Power, locking and authentication

Configure inactivity actions in **Settings → Session**. Start by testing **Super+L** and unlocking from a local session. Screen blanking by itself leaves the session unlocked.

**Power management.** In **Settings → Session**, set separate inactivity timers for locking, turning off displays and suspending. Zero disables a timer. Apply changes to update the running session. The supervisor listens for Wayland idle and resume events on every seat. It uses output power management to wake displays it turned off and leaves the configured monitor layout alone. The implementation uses the ext-idle-notify and wlr-output-power-management protocol definitions in `native/`.

**Suspend.** Automatic suspend requests use login1 and respect system authorization. With **Lock before suspend** selected, NeonBox waits for locker readiness before requesting automatic suspend. For sleep initiated elsewhere it requests a delay from login1. The system limits this delay and can suspend even if the locker fails. On resume NeonBox requests a new delay. Headless sessions skip system sleep actions.

**Locking.** The private session exposes the bundled locker when it finds a nonempty system policy for swaylock. The build and installer leave system authentication untouched. On machines without a policy, install the distribution's swaylock package and sign in again. The upstream sample is available for administrators in `build/private/native/swaylock.pam`. Automatic locking and lock before sleep are opt-in under **Settings → Session**.

## Authorization

**System** reads host and time settings from systemd over D-Bus. Each Apply button asks for confirmation and uses the system authorization policy. **Hardware & network** links to installed device tools. Hover over unavailable tools for their executable names.

When the Polkit authority is running or activatable, NeonBox looks for its own agent and then installed GNOME, KDE, LXQt and MATE agents. The built-in agent is optional. Use `NEONBOX_POLKIT=OFF` to omit it. Lock actions check for a readable system swaylock PAM policy with an auth rule or include and an installed or bundled swaylock executable.

## Implementation and verification

Source files include [src/session/power.cpp](../../src/session/power.cpp), [src/session/polkit.cpp](../../src/session/polkit.cpp), [src/common/auth.h](../../src/common/auth.h).

Related checks include [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
