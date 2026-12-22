[All features](../README.md) · [Desktop overview](../desktop.md)

# Wallpapers

In **Settings → Wallpaper**, edit the default or select a monitor and clear **Use default wallpaper**. Choose **Random from folders**. Click **Add folder…** once for each location, including folders on separate mounted drives. The list is saved together. You can include subfolders, and unavailable drives are skipped until the next scan. Set **Change every** to **Login only** or 1–1440 minutes. **Shuffle preview** samples the collection. **Apply changes** starts a separate random choice on each monitor. Fill, fit, stretch and original sizing all work with rotation. The first color fills uncovered space. With no readable images, NeonBox keeps the last image or shows the first color at startup. Folder scans and decoding run through Qt Concurrent from Qt Base.

**Fit** keeps the whole picture visible. **Fill** crops to cover the screen. **Stretch** changes its aspect ratio to match the monitor. **Original** keeps the image at its native size.

## Launcher examples

Run each example separately after installing the user launchers. Replace the example file with a readable image.

```sh
neonbox-setbg "$HOME/Pictures/forest.png" fit
neonbox-setroot '#073725'
neonbox-setroot '#073725' '#111111' vertical
```

Horizontal and diagonal gradients are also available.

## Implementation and verification

Source files include [src/settings/settings.cpp](../../src/settings/settings.cpp), [src/shell/panel.cpp](../../src/shell/panel.cpp).

Related checks include [test-standalone](../../tests/test-standalone). See the [test guide](../../tests/README.md) for dependencies and scope.
