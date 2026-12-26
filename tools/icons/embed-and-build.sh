#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Embeds SVG icons into staged .EXE files and rebuilds the disk image.

set -e

WORKTREE="/mnt/datos2/dos64/worktrees/m34-sapphire"
BUILD="$WORKTREE/build/uefi-debug"
STAGE="$BUILD/stage"
SDK_PROGS="$BUILD/sdk/programs"
ICONS_DIR="$WORKTREE/apps/icons"
MKICON="$WORKTREE/tools/icons/mkicon.py"
OBJCOPY="$BUILD/sdk/host/bin/llvm-objcopy"

# Ensure tools exist
OBJCOPY="/usr/bin/llvm-objcopy"
if [ ! -f "$OBJCOPY" ]; then
    OBJCOPY=$(env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin which llvm-objcopy 2>/dev/null || env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin which objcopy 2>/dev/null)
fi

echo "=== Copying built binaries to staging ==="

# Copy SAPPHIRE.EXE
cp "$SDK_PROGS/sapphire/SAPPHIRE.EXE" "$STAGE/DOS64/SAPPHIRE.EXE"
echo "  SAPPHIRE.EXE"

# Copy MAXVIEW.APP and MAXVIEW.EXE
cp "$SDK_PROGS/maxview/MAXVIEW.APP" "$STAGE/DOS64/SAPPHIRE/MAXVIEW.APP"
cp "$SDK_PROGS/maxview/MAXVIEW.EXE" "$STAGE/DOS64/MAXVIEW.EXE"
echo "  MAXVIEW.APP, MAXVIEW.EXE"

echo "=== Embedding icons into .EXE files ==="

# Apps that have icons and are staged in C:\DOS64
APPS_WITH_ICONS="format fdisk chkdsk scandisk label sys mirror unformat undelete \
    xcopy deltree replace attrib fc sort find more edit edlin debug help \
    mem mode sysinfo smartdrv subst join assign net ping ipconfig ftp telnet \
    wget server mixer gzip bzip2 zstd command"

for app in $APPS_WITH_ICONS; do
    upper=$(echo "$app" | tr '[:lower:]' '[:upper:]')
    exe="$STAGE/DOS64/${upper}.EXE"
    svg="$ICONS_DIR/${app}.svg"

    if [ ! -f "$exe" ]; then
        echo "  SKIP $upper.EXE (not staged)"
        continue
    fi

    if [ ! -f "$svg" ]; then
        echo "  SKIP $upper.EXE (no icon)"
        continue
    fi

    # Build the .icon section
    icon_bin="/tmp/${app}_icon.bin"
    env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin python3 "$MKICON" --output "$icon_bin" --svg "1=$svg" 2>/dev/null

    # Embed it into the .EXE
    env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin "$OBJCOPY" --add-section ".icon=$icon_bin" \
        --set-section-flags ".icon=readonly,data" \
        "$exe" 2>/dev/null

    echo "  $upper.EXE <- $app.svg"
    rm -f "$icon_bin"
done

# Also embed icons into the Sapphire apps
for app in sapphire maxview calc clock; do
    upper=$(echo "$app" | tr '[:lower:]' '[:upper:]')
    svg="$ICONS_DIR/${app}.svg"

    if [ ! -f "$svg" ]; then continue; fi

    case "$app" in
        sapphire)
            exe="$STAGE/DOS64/SAPPHIRE.EXE"
            ;;
        maxview)
            exe="$STAGE/DOS64/SAPPHIRE/MAXVIEW.APP"
            ;;
        calc)
            exe="$STAGE/DOS64/SAPPHIRE/CALC.ACC"
            ;;
        clock)
            exe="$STAGE/DOS64/SAPPHIRE/CLOCK.ACC"
            ;;
    esac

    if [ ! -f "$exe" ]; then
        echo "  SKIP $upper (not staged)"
        continue
    fi

    icon_bin="/tmp/${app}_icon.bin"
    env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin python3 "$MKICON" --output "$icon_bin" --svg "1=$svg" 2>/dev/null
    env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin "$OBJCOPY" --add-section ".icon=$icon_bin" \
        --set-section-flags ".icon=readonly,data" \
        "$exe" 2>/dev/null
    echo "  $upper <- $app.svg"
    rm -f "$icon_bin"
done

echo "=== Building disk image ==="
cd "$BUILD"
env -i HOME=/home/claunia PATH=/usr/bin:/bin:/usr/local/bin cmake --build . --target images 2>&1 | tail -5

echo "=== Done ==="
ls -la "$BUILD/images/" 2>/dev/null
