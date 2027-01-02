#!/bin/sh
# © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#
# Aestra for Linux: put this folder where your apps live and add Aestra to your app menu. No root, no sudo.
#
#   ./install.sh               install (or reinstall over an older Aestra) for you only
#   ./install.sh --uninstall   take it out again; your projects and settings stay where they are
#
# Where things go (only inside your home folder):
#   the app        ${XDG_DATA_HOME:-~/.local/share}/aestra-app/Aestra
#   the menu entry ${XDG_DATA_HOME:-~/.local/share}/applications/studio.aestra.Aestra.desktop
#   the icon       ${XDG_DATA_HOME:-~/.local/share}/icons/hicolor/256x256/apps/studio.aestra.Aestra.png
#   the .aes type  ${XDG_DATA_HOME:-~/.local/share}/mime/packages/studio.aestra.Aestra.xml (so .aes files open in Aestra)
#
# The app gets a folder of its own (aestra-app/Aestra) because Aestra updates itself by swapping that whole folder
# for a new one beside it (Aestra.new -> Aestra, the old one kept as Aestra.old until the next start). That needs a
# parent folder you can write to and that holds nothing else. Projects, settings and licences live in their own
# folders (~/.local/share/Aestra and ~/.local/share/AESTRA), which this script never touches.
set -eu

data_home=${XDG_DATA_HOME:-"$HOME/.local/share"}
root="$data_home/aestra-app"
app="$root/Aestra"
# A desktop entry cannot hold a line break or tab in Exec, so refuse such an install folder rather than write a broken menu entry.
nl='
'
tab=$(printf '\t'); cr=$(printf '\r')
case "$app" in
  *"$nl"*|*"$tab"*|*"$cr"*)
    echo "The install folder ($data_home) contains a line break or tab. Set XDG_DATA_HOME to a plain folder and try again." >&2
    exit 1 ;;
esac
desktop="$data_home/applications/studio.aestra.Aestra.desktop"
icon="$data_home/icons/hicolor/256x256/apps/studio.aestra.Aestra.png"
mime="$data_home/mime/packages/studio.aestra.Aestra.xml"

refresh_menus() {
  command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$data_home/applications" 2>/dev/null || true
  command -v update-mime-database >/dev/null 2>&1 && update-mime-database "$data_home/mime" 2>/dev/null || true
}

# AestraUpdater runs from a temporary copy with --app-dir naming the folder it updates. After it swaps a new version
# in, it keeps watching that version start and still owns Aestra.old as the way back, so nothing here may move or
# delete those folders until it has finished.
updater_busy() {
  for p in /proc/[0-9]*; do
    cmd=$(tr '\000' '\n' < "$p/cmdline" 2>/dev/null) || continue
    case "$(printf '%s\n' "$cmd" | head -n 1)" in */AestraUpdater) ;; *) continue ;; esac
    dir=$(printf '%s\n' "$cmd" | sed -n '/^--app-dir$/{n;p;q;}')
    [ -n "$dir" ] || continue
    [ "$dir" = "$app" ] && return 0
    [ -d "$app" ] && [ "$dir" = "$(cd "$app" && pwd -P)" ] && return 0
    # Mid-swap Aestra itself is missing, so compare through its parent, which is always there.
    [ "$dir" = "$(cd "$root" 2>/dev/null && pwd -P)/Aestra" ] && return 0
  done
  return 1
}
wait_for_updater() {
  updater_busy || return 0
  echo "Aestra is finishing an update. Waiting for it..." >&2
  i=0
  while [ "$i" -lt 120 ]; do
    sleep 1; i=$((i + 1))
    updater_busy || return 0
  done
  echo "Aestra's update is still running. Run install.sh again once Aestra has started." >&2
  exit 1
}

# Up to beta.2, the first export of a song that was never saved went into the app folder ($1). Move those to $2 before
# the folder is deleted, never over a file that is there.
keep_exports() {
  for file in "$1"/*.[wW][aA][vV] "$1"/*.[fF][lL][aA][cC] "$1"/*.[mM][pP]3; do
    [ -f "$file" ] || continue
    mkdir -p "$2"
    to="$2/${file##*/}"; n=2
    while [ -e "$to" ]; do to="$2/$n ${file##*/}"; n=$((n + 1)); done
    mv -- "$file" "$to" || { echo "Could not move $file, so it was left there and nothing was deleted." >&2; exit 1; }
    echo "Kept your export: $to"
  done
}
exports="$HOME/Documents/Aestra/Renders"

if [ "${1:-}" = "--uninstall" ]; then
  wait_for_updater
  keep_exports "$app" "$exports"
  keep_exports "$app.old" "$exports"
  rm -rf -- "$app" "$app.new" "$app.old"
  rmdir -- "$root" 2>/dev/null || true
  rm -f -- "$desktop" "$icon" "$mime"
  refresh_menus
  echo "Aestra is uninstalled. Your projects and settings were not touched."
  exit 0
fi
if [ -n "${1:-}" ]; then
  echo "usage: ./install.sh [--uninstall]" >&2
  exit 2
fi

# Physical paths, so a symlinked folder is copied as files and cannot pass as a different folder.
here=$(cd "$(dirname "$0")" && pwd -P)
if [ ! -x "$here/Aestra" ]; then
  echo "install.sh must stay in the Aestra folder, next to the Aestra program." >&2
  exit 1
fi
app_real=$app
[ -d "$app" ] && app_real=$(cd "$app" && pwd -P)
if [ "$here" = "$app_real" ]; then
  echo "Aestra is already installed here. To update it, run install.sh from a newly downloaded folder." >&2
  exit 1
fi

wait_for_updater
mkdir -p "$root" "$(dirname "$desktop")" "$(dirname "$icon")" "$(dirname "$mime")"
# Aestra updates itself by staging Aestra.new beside the app and keeping the old copy as Aestra.old until the next
# start. Never race it: stop while an update is staged, and put an interrupted swap back before going on.
if [ -e "$app.new" ]; then
  # An update that stopped between its two renames leaves Aestra.old and Aestra.new with no Aestra. Put the backup
  # back so the menu starts Aestra again, and leave the stage for Aestra to finish.
  if [ ! -e "$app" ] && [ -d "$app.old" ]; then
    mv -- "$app.old" "$app"
    echo "Put back the previous Aestra, which an interrupted update had left aside." >&2
  fi
  echo "Aestra has an update staged to install. Open Aestra once to finish it, then run install.sh again, or run ./install.sh --uninstall first." >&2
  exit 1
fi
if [ ! -d "$app" ] && [ -d "$app.old" ]; then
  mv -- "$app.old" "$app"
fi
# Before anything is copied, so a failure here changes nothing and install.sh can be run again.
keep_exports "$app" "$exports"
keep_exports "$app.old" "$exports"
# Copy into a fresh folder first, then swap, so a failed copy never leaves half an Aestra behind.
rm -rf -- "$app.new"
cp -R -- "$here" "$app.new" || { rm -rf -- "$app.new"; echo "Copying Aestra failed, so nothing was changed." >&2; exit 1; }
rm -rf -- "$app.old"
[ -d "$app" ] && mv -- "$app" "$app.old"
mv -- "$app.new" "$app"
rm -rf -- "$app.old"

cp -- "$app/aestra-256.png" "$icon"
cp -- "$app/aestra-project.xml" "$mime"
# Exec is a quoted argument in a desktop entry: escape " ` $ \ inside the quotes, then double every backslash for
# the string value, then write a literal % as %%, so an install path with any of these still launches.
exec_path=$(printf '%s' "$app/Aestra" | sed -e 's/[\\"`$]/\\&/g' -e 's/\\/\\\\/g' -e 's/%/%%/g')
cat > "$desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Aestra
GenericName=Digital Audio Workstation
Comment=Make music
Exec="$exec_path" %f
Path=$app
Icon=studio.aestra.Aestra
Terminal=false
Categories=AudioVideo;Audio;Music;Midi;
MimeType=application/x-aestra-project;
Keywords=DAW;music;beats;producer;
DESKTOP
chmod 644 "$desktop"
refresh_menus

echo "Aestra is installed in $app and is in your app menu."
echo "To start it from a terminal: \"$app/Aestra\""
