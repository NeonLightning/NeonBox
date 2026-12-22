# Fluxbox menus, input and commands

## Detachable menus and Fluxbox styles

Drag a desktop menu or submenu by its title with the left mouse button. Release to keep it open. Drag again to move it, or right-click its title to close it. A detached submenu remains usable after closing its parent. The regular desktop menu is still available. Reloading the menu, changing styles or ending the session closes the detached copies. Window-specific context menus stay attached to the window.

**Theme Maker → Details** controls marker shape and side, item padding, normal and highlighted alignment, disabled text, window title alignment, button spacing, toolbar spacing and component borders. The marker image overrides its shape. Clear it under Images to use a glyph. **Fonts and heights** has a separate selected item font. **Toolbar** includes pressed arrows and the empty task area. Launch directly with `build/neonbox-qt maker --details`. Existing Fluxbox styles can use `menu.bullet`, `menu.bullet.position`, `menu.submenu.pixmap`, `menu.frame.disableColor`, `menu.hilite.font`, `.justify`, `.bevelWidth`, component borderWidth/borderColor, `toolbar.button.pressed` and `toolbar.iconbar.empty`.

A desktop menu can have a [begin] title, nested submenus, disabled [nop] labels, escaped delimiters, trailing icon names or paths in angle brackets, and [encoding] / [endencoding] sections. Use [include] to insert a file or a directory in filename order. Include depth and file count are bounded. The bare [restart] command relaunches the supervised NeonBox shell in the running session. Use `[restart] (Replace NeonBox…) {neonbox}` to request a confirmed compositor replacement.

## Keyboard shortcuts

Open **Settings → Shortcuts** or run `build/neonbox-qt settings keys`. Enter a combination such as `Mod4 e`, select **Exec**, enter `dolphin`, and click **Add**. **Apply changes** also accepts a filled shortcut row directly. Use [Built-ins](features/input.md#desktop-shortcuts) to reassign or disable the desktop defaults. You can also edit or remove lines directly. **Import Fluxbox keys** previews supported lines and reports skipped lines. **Apply changes** saves the editable file at `~/.config/neonbox/keys` and reloads the compositor. Files under `~/.fluxbox` stay untouched. If you edit the file externally, run `build/neonbox-qt generate && build/neonbox-qt refresh` inside the session.

```text
Mod1 F2 :Exec fbrun
Mod4 e :Exec dolphin
Mod4 space :RootMenu
Control Mod1 Right :NextWorkspace
Mod4 Shift 2 :SendToWorkspace 2
Mod4 2 :Workspace 2
Mod4 Tab :NextTab
```

Use Shift, Control, Mod1 (Alt), Mod3, Mod4 (Super), Mod5 or None with one named XKB key. Later entries override earlier ones, including the defaults. The built-in Run shortcut is Alt+F2. A plain `Exec fbrun` invokes NeonBox Run. Other Exec commands run through the shell when triggered. Review imported commands before applying them. The action chooser lists available window, menu, group and workspace commands. Multi-digit XKB keycodes (8–767) bind the physical position on the current device. Single digits are named keys. Check imported codes on your own keyboard. The importer does not install the programs named in commands.

Use a filter after **NextWindow**, **PrevWindow**, **NextGroup**, **PrevGroup**, **GoToWindow**, **Activate**, **Focus**, **Attach** or an arrangement command. Conditions in parentheses must all match. Window numbers are one-based and negative numbers count from the end. The optional `{groups static}` flags select one window per tab group and order by window ID. Filters use case-insensitive regular expressions. Include `(workspace=[current])` to limit the search to your workspace. Attach keeps existing groups intact and combines compatible floating windows on the same screen, workspace and layer.

```text
Mod4 j :NextWindow {groups static} (class=org.kde.(kate|konsole)) (minimized=no)
Mod4 k :GoToWindow 2 {static} (workspace=[current])
Mod4 a :Attach (class=org.kde.konsole)
Mod4 h :ArrangeWindowsHorizontal (title!=Settings)
Mod4 Right :NextWorkspace 2
Mod4 Shift Right :TakeToNextWorkspace 2
Mod4 t :SetLayer Top
Mod4 m :MacroCmd {ResizeTo 65% 75%} {MoveTo 0 0 Center}
```

Workspace stepping, sending and taking accept positive offsets. Next and Prev wrap, Left and Right stop at the boundary. **SetHead** uses a one-based connector-name order. **SendToNextHead** and **SendToPrevHead** accept offsets. Other commands include **RaiseLayer**, **LowerLayer**, **ShadeOn**, **ShadeOff**, **ResizeHorizontal**, **ResizeVertical**, **SetAlpha** and **Deiconify** with Last, All, LastWorkspace or AllWorkspace and an optional Current, Origin or OriginQuiet destination. SetAlpha accepts focused and unfocused values, signed deltas or no arguments to reset. Values are clamped to 1–255. MoveTo accepts a corner, edge or Center anchor and * for a coordinate to keep.

Key chains and named modes use named keys. Escape returns to the default mode. These examples open two applications in sequence from a shortcut, then define a separate mode.

```text
Mod4 x None t :MacroCmd {Exec konsole} {Exec dolphin}
Mod4 b :KeyMode build
build: None v :Exec kate
```

**Shortcuts → Input devices** lists the installed XKB layouts. Choose a primary layout, an optional second layout and a switch combination. Set repeat rate to zero to disable key repeat. Enable pointer customization for speed, acceleration profile, natural scrolling and button swapping. These controls depend on libinput device capabilities.

Keyboard bindings support cycling actions, delayed actions and conditional commands. Delay uses microseconds and restarts each time the binding is triggered. The default delay is 200000 microseconds. Conditions match the active window. The final alternative is optional. Keyboard commands can nest MacroCmd, ToggleCmd, Delay and If or Cond. Each toggle remembers its own position. Multiple match terms must all match. Use `!=` to exclude matches, `(workspace=[current])` for the current desktop or `(head=[mouse])` for the pointer’s monitor. Other terms include `workspacename`, `output`, `layer`, `minimized`, `shaded` and `stuck`.

```text
Mod4 F6 :ToggleCmd {Exec konsole} {Exec dolphin}
Mod4 F7 :Delay {Exec fbrun} 500000
Mod4 F8 :If {Matches (class=org.kde.kate)} {Shade} {Raise}
Mod4 F9 :If {Matches (workspace=[current]) (title!=Other)} {MacroCmd {Raise} {Delay {Shade} 300000}}
```

The Mouse buttons and Desktop menu editors use `~/.config/neonbox/mouse` and `~/.config/neonbox/menu`. Try `OnDesktop Mouse5 :NextWorkspace`. Custom menu entries precede the generated application folders. Supported tags include `[submenu]`, `[exec]`, `[end]`, `[separator]`, `[include]`, `[style]`, `[stylesdir]`, `[stylesmenu]`, `[wallpapers]`, `[workspaces]` and supported window commands such as `[maximize]`. Review included files before using them. Fluxbox configuration support is partial. See the upstream [menu syntax](https://manpages.debian.org/trixie/fluxbox/fluxbox-menu.5.en.html) and [window matching syntax](https://manpages.debian.org/trixie/fluxbox/fluxbox-apps.5.en.html) for comparison.

Use `Move 40 -20`, `MoveRight 30`, `MoveTo 120 80`, `Resize 40 20` or `ResizeTo 900 600` for pixel-based changes. Mouse6 and Mouse7 are horizontal scrolling, and Mouse8 and Mouse9 are side buttons. Mouse import shows the accepted bindings and skipped lines before appending. Desktop menu import resolves relative includes against the source folder. Toolbar styling also recognizes ParentRelative backgrounds, Bevel2 insets and left/right justification.

**Shortcuts → Applications** starts with the system menu. Create and rename categories, drag folders or apps to reorder them, or remove a category to promote its children. The desktop, Run, Autostart and Quicklinks share the same nested folders and order. Quicklinks can also preview edits before you click Apply. Empty categories are hidden outside the editor. After customization, newly installed entries appear under New applications. System layout resets the tree. The NeonBox tools and Arrange windows remain below the separator.

**Windows → Alt+Tab** offers thumbnails, a text list or no overlay. Choose the thumbnail width, limit switching to one monitor, include other workspaces, skip minimized windows or turn on outlines and temporary raising. Hold Alt and press Tab to cycle, use Shift to reverse, release Alt to switch or press Esc to cancel.

**Windows → Window rules** lets you click inside a complete rule and choose **Edit rule**. Set application and title patterns, placement, layer, focus, visibility and opacity. Use pixel or percentage pairs for size and position. **Update rule** changes the draft. Ctrl+Z undoes the edit and **Apply changes** saves it. Complex match lines and identifiers managed by Remember stay read-only in the form. You can still edit the raw text.

**Recovery.** The panel supervisor restarts a failed panel in place. Losing the Wayland compositor ends the session. Sign in again normally. With **Reopen previous applications** enabled, an interrupted login can fall back to the last nonempty snapshot if shutdown produced an empty window list. A clean logout clears that fallback. Your manually saved session stays separate. Recovery does not restore unsaved document contents.

**Session → Session restoration** starts empty by default. Choose **Reopen previous applications** for automatic tracking, or **Save open apps** to keep a fixed set of installed applications and their NeonBox window groups. Apply the login choice. The session files under `~/.local/state/neonbox/` contain desktop IDs, tab order, selected tabs, screen identity, position within the usable area, size, workspace and window state. They omit titles, command lines and document contents. NeonBox requests a window for each saved instance and matches repeated applications in launch order. The panel waits up to 15 seconds for matching windows. A tab group needs at least two available windows on the same workspace. Applications manage their own documents and internal tabs. Apps that refuse a second window, apps without a resolvable desktop entry and NeonBox utilities may be missing on restore.

**Windows → Window menu** changes the title-bar context menu and the Window controls submenu. Each toolbar has its own independent task menu.

**Session → Desktop configuration** exports a settings ZIP. Select any combination of personal desktop and toolkit themes, wallpaper images and saved sessions to make a portable backup. The wallpaper option reads the default and per-monitor images plus supported image files in every selected rotation folder. Connect the source drives before export. Subfolders follow each monitor’s recursion setting. Portable exports allow 20,000 files up to 128 MiB each and 2 GiB in total. Symbolic links are skipped. Applications, fonts and system-wide libraries stay on the source system.

Restore only trusted archives. They can contain startup commands and shortcuts. Settings-only backups remain supported. A restore preserves the running session files and keeps the previous configuration next to the restored one. Matching personal theme and session files are backed up as hidden siblings before replacement. Pictures go into a fresh directory under `~/.local/share/neonbox/wallpapers/`. The original drives can stay disconnected on the destination. If automatic session restoration is enabled, the imported previous session is reserved for the next login.

## Fluxbox command compatibility

The shortcuts, mouse and desktop menu files share a command parser. The root menu includes settings shortcuts under `[config]` and workspace controls under `[workspaces]`. Open another menu with `CustomMenu path`, list matching windows with `ClientMenu pattern` and close open menus with `HideMenus`. Custom menus are compiled when configuration is generated. Use Refresh menu after editing external files. Menu Manager imports window menu tags into the saved layout. Subsequent edits to the source file require another import.

```text
OnToolbar Mouse4 :PrevWorkspace
OnDesktop Click1 :ClientMenu (workspace=[current])
OnTab Mouse1 :ActivateTab
OnTitlebar Mouse2 :StartTabbing
OnWindow Mod1 Move3 :StartResizing NearestEdge
ChangeWorkspace :Exec notify-send "Workspace changed"
Mod4 m :CustomMenu ~/.fluxbox/tools
Mod4 g :KeyMode group Control Escape
group: None s :ForEach {ShadeOn} {And {Matches (class=.*konsole)} {Not Matches (minimized=yes)}}
Mod4 i :If {Some Matches (class=.*kate)} {Focus (class=.*kate)} {Exec kate}
Mod4 r :CommandDialog
```

`MouseN` acts on press, `ClickN` on click and `MoveN` on drag. A configured desktop click or drag overrides the stock press on the same button. KeyMode accepts a return chord. Escape always leaves a mode. Conditions accept Matches, Not, Some, Every, And, Or and Xor. Only one Some or Every is allowed per condition path. ForEach and Map take a command and an optional condition. They snapshot matching windows before running the action. Use window actions for per-window effects. Desktop commands remain global.

Workspace changes made with AddWorkspace, RemoveLastWorkspace, SetWorkspaceName and SetWorkspaceNameDialog persist in Settings. SetStyle takes a style path. ReloadStyle regenerates the active style. BindKey validates and appends a shortcut. SetEnv and Export change the compositor environment for future child processes. CloseAllWindows sends close requests. Quit and Reconfig are aliases for Exit and Reconfigure.

SetResourceValue and SetResourceValueDialog accept workspacewarping, autoraise, opaquemove, tabs.intitlebar, focusmodel, tab.placement, tab.width, edgeresistancethreshold and workspaces. The prefix `session.screen0.` is optional. Unsupported resources are rejected. Review imported commands before use, especially Exec, BindKey and environment changes.

### Window controls and live configuration

**Window decorations.** Choose a preset in the window rule editor or bind `SetDecor`. Tiny shows a title and minimize button. Tool shows only the title. A numeric mask combines the following values. Buttons also need to be present in your titlebar layout.

| Value | Component |
| --- | --- |
| 1 | Titlebar |
| 2 | Bottom resize handle and corner grips |
| 4 | Theme border |
| 8, 16, 32 | Minimize, maximize, close |
| 64, 128, 256 | Window menu or icon, sticky, shade |
| 512 | Allow tabs |

For example, `SetDecor 33` keeps the title and close button. `SetDecor Normal` restores the standard theme. NeonBox accepts the Fluxbox enabled bit (1024) without changing focus behavior.

**Window filters.** A bare property such as `(class)` means `(class=[current])`. Other bare expressions match the application class. Use `(appid=.*run)` for an application ID, `(layer=8)` or `(layer=Normal)` for normal stacking, and `floating`, `tiled`, `decorated` or `visible` with yes or no. Visible means mapped, unminimized and on the current workspace or sticky. Covered windows can still match. Group cycling checks individual tabs before counting a matching group once. Explicitly include `(focushidden=yes)` to select focus-hidden clients.

**Toolbar resources.** Use `toolbar` for the first configured bar. NeonBox also accepts `toolbar2`, `toolbar3` and so on for existing bars in configuration order. Set `widthPercent` (1–100), `height` (0–150, zero follows the theme), `visible`, `autoHide` or `placement`. Placement combines the edge and alignment, such as TopCenter or LeftBottom. Changes persist immediately.

**Keyboard commands.** `SetTitle` accepts up to 511 UTF-8 bytes. Omit the text to return to the application title. `SaveRc` regenerates compositor files from saved NeonBox settings. `Restart` also relaunches the panel and desktop backgrounds without replaying login programs or closing windows.

**Focus.** Set `focusModel` to ClickToFocus, MouseFocus (alias SloppyFocus) or StrictMouseFocus. Strict mode also updates focus when a different window appears beneath a stationary pointer.

```text
Mod4 F1 :If {Matches (floating=yes) (decorated=yes)} {SetDecor Tiny}
Mod4 F2 :SetResourceValue session.screen0.toolbar.widthPercent 75
Mod4 F3 :SetTitle Reference
Mod4 F4 :SetTitle
Mod4 F5 :SaveRc
Mod4 F6 :Restart
Mod4 F7 :SetResourceValue focusModel StrictMouseFocus
```

### Replacing the compositor

Use ordinary `Restart` for a shell refresh. To run a newly installed NeonBox compositor in the same session, choose **Restart shell or compositor…** in Menu Manager and enter `neonbox` in the value field. You can also bind `ReplaceCompositor` or `Restart neonbox`, or run `neonbox-qt replace-compositor`.

**Save your work before confirming.** The supervisor keeps the Wayland listening socket open across the change. Reconnect-capable clients can establish a new connection and retain their own unsaved state. Other clients, including XWayland programs, can close. Positions, groups, selections, screen sharing and input grabs may be lost. No applications are relaunched from session restore or autostart during this operation. Use a regular logout to change to another desktop.

The normal direct login starts the supervisor. Set `NEONBOX_HANDOVER=0` before login to disable it. Headless sessions require `native/session --replaceable`. Sessions using the previous launcher need a fresh login first. Only an explicit request while unlocked triggers replacement. A crash, logout or signal ends the session. Use a fresh authenticated login for recovery.

### Resize grips and per-window focus

In **Theme Maker → Fonts and heights**, set **Resize handle** to 1–32 pixels to show it on regular windows. Zero hides the default handle. An explicit handle mask uses four pixels when no height is configured. Drag either end diagonally or the middle vertically. Set the active and inactive colors for the handle and grips. Fluxbox style keys are `window.handleWidth` (fallback `handleWidth`), `window.handle.focus.color`, `window.handle.unfocus.color`, `window.grip.focus.color` and `window.grip.unfocus.color`.

Under **Appearance and focus** in the rule editor, set **Focus on pointer entry** and **Focus on click** independently. Leave both unset to inherit the session policy. These settings leave explicit activation and Alt+Tab available. A rule for a monitor window might look like this.

```text
[app] (appid=org.example.Monitor)
  [MouseFocus] {no}
  [ClickFocus] {no}
  [FocusNewWindow] {no}
[end]
```

### XWayland property filters

In an [XWayland-enabled build](building.md), use `(@WM_CLASS=NBProbe)`, `(@_NET_WM_PID=1234)` or `(@_NET_WM_WINDOW_TYPE=_NET_WM_WINDOW_TYPE_DIALOG)`. Property names are case sensitive. Matching reads the first NUL-delimited string, first 32-bit number or first atom name. Missing properties, values over 4096 bytes and native Wayland windows do not match. Rules read properties at evaluation time. Later changes do not trigger an automatic reapplication of launch rules.

**Borderless fullscreen.** Native Wayland applications that open or resize a floating window without a NeonBox frame to the exact logical size of its monitor automatically cover the toolbar on that monitor. Returning to a smaller size or toggling fullscreen restores the window. Ordinary maximized windows keep their toolbar space.

In the window rule editor or inspector, open **Behavior → Borderless fullscreen**. Use **Include maximized windows** for games that maximize instead of requesting fullscreen. This also covers framed maximized windows matching that rule. Use **Disabled** for desktop applications that draw their own title bars and happen to match the display size. Reopen the application after saving. The corresponding apps entries are `[BorderlessFullscreen] {auto}`, `{force}` and `{off}`. An explicit `[Fullscreen] {no}` rule disables detection. Applications can still request native fullscreen. Run `./tests/test-borderless` after a private build with PyQt6 to check both displays in an isolated session.

Window rules support a match limit such as `[app] (class=.*kate) {1}`, a pattern on `[group]`, one-based `[Head]` in connector order, Hidden, FocusNewWindow, Minimized, Tab, and horizontal or vertical maximization with `horz` or `vert`. Named outputs remain the stable choice for hotplug. The inspector can edit these properties. Complex match lines stay in the text editor.

**Wayland differences** A native client supplies an application ID. Role and separate WM_CLASS values are available from XWayland when set. Screen is 0, and Head selects an individual display. Urgent uses the X11 hint or a pending native activation request. Use `[current]` for the focused window's property, except Workspace and WorkspaceName which compare the current desktop. SetDecor and Deco understand Normal, None, Border, Tab, Tiny, Tool and numeric masks. The compositor maps them to available titlebar, border, tab and button controls. The resize grips are native Wayland decorations. X property matching requires the optional XWayland build.

## External tab placement

The 12 [Fluxbox placement names](https://manpages.debian.org/bookworm/fluxbox/fluxbox.1.en.html) combine an edge with an alignment. For example, RightBottom places tabs down the right side aligned at the bottom. BottomRight places them along the bottom aligned to the right. Set a finite width to see alignment on long edges. Embedded tabs retain the selected external placement for the next switch.

```text
Mod4 F7 :SetResourceValue session.screen0.tab.placement RightBottom
Mod4 F8 :SetResourceValue session.screen0.tab.width 128
Mod4 F9 :SetResourceValue session.screen0.tabs.intitlebar false
Mod4 F10 :SetResourceValue session.screen0.tabs.intitlebar true
```

## What compatibility means

NeonBox runs its own Wayland session. It reads selected Fluxbox configuration formats and maps commands to compositor actions. Check these differences when importing a setup.

| Area | Current behavior |
| --- | --- |
| Resources and focus | Only the resources listed above are accepted. ClickToFocus, MouseFocus, SloppyFocus and StrictMouseFocus map to the three policies in Settings → Windows. |
| Window identity | Native Wayland rules can use the application ID and title. X11 class, instance and role information is only available when supplied by an XWayland client. Screen is 0. Use Head or Output for individual monitors. |
| Restart | Bare Restart reloads configuration and relaunches the shell while keeping applications connected. Restart neonbox launches a fresh NeonBox compositor. Arbitrary window manager paths are unsupported. |
| Decorations and Slit | NeonBox approximates decoration masks. The dedicated Slit is [planned](../ROADMAP.md). Legacy embedded X11 dockapps and exact X11 event-mask behavior remain unsupported. |

Compare the upstream [Fluxbox resource reference](https://manpages.debian.org/bookworm/fluxbox/fluxbox.1.en.html) and [command reference](https://manpages.debian.org/bookworm/fluxbox/fluxbox-keys.5.en.html). For a specific configuration, review skipped lines in the shortcut importer and run `./tests/run syntax fluxbox` with the source-test prerequisites.
