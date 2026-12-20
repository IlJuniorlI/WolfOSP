#!/bin/sh
# A click on a demo on wolfosp.com plays it in this folder's WolfOSP
# (README-WolfOSP.txt, "Demos from wolfosp.com"), for you only:
#   ./wolfosp-demo-links.sh           puts wolfosp-demo.desktop in place
#   ./wolfosp-demo-links.sh remove    takes it away again
game=$(cd "$(dirname "$0")" && pwd)/WolfOSP.x86
apps=${XDG_DATA_HOME:-$HOME/.local/share}/applications
file=$apps/wolfosp-demo.desktop
link=x-scheme-handler/wolfosp

# the path as a .desktop file has it: \ before " ` $ and \, every \ twice, %%
exec="\"$(printf '%s' "$game" | sed -e 's/["`$\\]/\\&/g' -e 's/\\/\\\\/g' -e 's/%/%%/g')\" --demo-link %u"
case $game in
*%*) exec="nice -n 0 $exec" ;;	# GLib looks for the program with the %% still in it
*[[:space:]\"\'\\\<\>\~\|\&\;\$\*\?\#\(\)\`]*) ;;
*) exec="$game --demo-link %u" ;;	# xdg-open, without a desktop's own opener, knows no quotes
esac

say() {
	printf '%s\n' "$1"
}

refresh() {
	command -v update-desktop-database > /dev/null && update-desktop-database "$apps"
}

case $1 in
'')
	[ -x "$game" ] || { say "$game isn't there: unzip the whole WolfOSP zip." >&2; exit 1; }
	mkdir -p "$apps" && cat > "$file" <<-EOF || exit 1
		[Desktop Entry]
		Type=Application
		Name=WolfOSP
		Comment=Plays demos from wolfosp.com
		Exec=$exec
		MimeType=$link;
		NoDisplay=true
		Terminal=false
	EOF
	refresh
	if ! xdg-mime default wolfosp-demo.desktop $link; then
		say "xdg-mime (xdg-utils) is needed too: install it and run this again." >&2
		exit 1
	fi
	say "Demos from wolfosp.com now play in $game"
	;;
remove)
	if [ ! -e "$file" ]; then
		say "Nothing to take away."
	elif ! grep -qxF "Exec=$exec" "$file"; then
		say "$file is of a WolfOSP in another folder: run its own script. If that folder is gone, run this one without \"remove\" first." >&2
		exit 1
	else
		rm -f "$file" || exit 1
		for list in "${XDG_CONFIG_HOME:-$HOME/.config}/mimeapps.list" "$apps/mimeapps.list"; do
			[ ! -f "$list" ] || sed -i --follow-symlinks "\\|^$link=wolfosp-demo.desktop;*\$|d" "$list"
		done
		refresh
		say "Demos from wolfosp.com no longer play in $game"
	fi
	;;
*)
	say "usage: $0 [remove]" >&2
	exit 1
	;;
esac
