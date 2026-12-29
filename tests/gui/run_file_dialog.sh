#!/bin/sh
# runs a compiled gui_file_dialog with a stand-in for zenity: run_file_dialog.sh ./gui_file_dialog
set -eu
prog=$(realpath "$1")
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
cat > "$dir/zenity" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" >> "$ZENITY_LOG"
[ -z "${ZENITY_CANCEL:-}" ] || exit 1
echo "/data/set/one.csv"
for a in "$@"; do [ "$a" != --multiple ] || echo "/data/set/two words.dat"; done
EOF
chmod +x "$dir/zenity"
ZENITY_LOG="$dir/log" PATH="$dir:$PATH" "$prog"
