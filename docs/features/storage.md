[All features](../README.md) · [Desktop overview](../desktop.md)

# Disks and removable drives

**Disks** shows Linux disks and partitions with capacity, format, model, label, UUID and mount points when available. Open mounted folders with the default file manager. UDisks2 authorizes mounting eligible volumes, including an optional read-only mount. Unmount is limited to non-system volumes with one mount under /media, /run/media or /mnt. Use Storage for free space and Removable drives for safe ejection. Partition editing and formatting remain external.

For a USB disk with several partitions, compare the model and capacity before choosing the disk. Close files on all its volumes, unmount each partition, then request safe removal. If a folder cannot be opened, check the [default file manager](files.md).

**Removable drives** lists USB and removable media. Without UDisks2, NeonBox reads Linux block devices and mount points and can open mounted folders. Manual mount and unmount use user-authorized fstab entries under /media, /run/media or /mnt, or optional pmount and pumount. Install `udisks2` for automatic mounting and safe removal. The session provides its own authentication agent. Open the page from a local desktop login. Unmount every partition before using **Safely remove**. This action requires device support for eject or power off. Right-click the tray drive icon for the same page. Automatic mounting starts off and only applies to newly attached volumes. An optional second switch opens each successfully mounted folder.

## Implementation and verification

Source files include [src/devices/disks.inc](../../src/devices/disks.inc), [src/devices/drives.inc](../../src/devices/drives.inc), [src/devices/localmount.inc](../../src/devices/localmount.inc).

Related checks include [test-private](../../tests/test-private). See the [test guide](../../tests/README.md) for dependencies and scope.
