#!/usr/bin/env bash
# Register this installation in one XDG data directory, without changing mimeapps.list.
# Called by IFW with an explicit data directory; also usable for extracted packages.
set -euo pipefail

if [[ $# != 3 || ( "$1" != install && "$1" != uninstall ) || "$2" != /* || "$3" != /* ]]; then
    echo "Usage: $0 install|uninstall ABSOLUTE_INSTALL_ROOT ABSOLUTE_XDG_DATA_HOME" >&2
    exit 2
fi
action=$1
root=${2%/}
data=${3%/}
if [[ -z "$root" || -z "$data" || "$root" == *$'\n'* || "$root" == *$'\r'* || "$root" == *$'\t'* ]]; then
    echo "Invalid desktop registration path." >&2
    exit 2
fi

assets="$root/share/tonatiuhpp/desktop"
app="$root/bin/tonatiuhpp-gui"
icon="$assets/Tonatiuh.png"
mime="$assets/tonatiuhpp-mime.xml"
hash=$(printf '%s' "$root" | sha256sum)
id="org.cst-modelling-tools.tonatiuhpp-${hash%% *}"
entry="$data/applications/$id.desktop"
definition="$data/mime/packages/$id.xml"
icons="$data/icons/hicolor/256x256/mimetypes"
types=(application-x-tonatiuhpp-project application-x-tonatiuhpp-script)

# Escape Desktop Entry string values separately from Exec argument quoting.
desktop_value() {
    local value=$1
    value=${value//\\/\\\\}
    printf '%s' "$value"
}

desktop_exec() {
    local value=$1
    value=${value//%/%%}
    value=${value//\\/\\\\}
    value=${value//\"/\\\"}
    value=${value//\$/\\\$}
    value=${value//\`/\\\`}
    desktop_value "$value"
}

desktop_entry() {
    printf '%s\n' '[Desktop Entry]' 'Type=Application' 'Name=Tonatiuh++' \
        'Comment=Solar optical ray tracing' \
        "Exec=/usr/bin/env \"$(desktop_exec "$app")\" %f" \
        "Icon=$(desktop_value "$icon")" \
        'Terminal=false' 'Categories=Science;Physics;' \
        'MimeType=application/x-tonatiuhpp-project;application/x-tonatiuhpp-script;'
}

refresh() {
    if command -v update-mime-database >/dev/null && [[ -d "$data/mime" ]]; then
        update-mime-database "$data/mime" || echo "Warning: MIME cache refresh failed." >&2
    else
        echo "Warning: update-mime-database unavailable; desktop MIME discovery may be delayed." >&2
    fi
    if command -v update-desktop-database >/dev/null && [[ -d "$data/applications" ]]; then
        update-desktop-database "$data/applications" || echo "Warning: desktop cache refresh failed." >&2
    fi
    if [[ -d "$data/icons/hicolor" ]]; then
        touch "$data/icons/hicolor"
        if command -v gtk-update-icon-cache >/dev/null && [[ -f "$data/icons/hicolor/index.theme" ]]; then
            gtk-update-icon-cache -q "$data/icons/hicolor" || echo "Warning: icon cache refresh failed." >&2
        fi
    fi
}

if [[ "$action" == install ]]; then
    [[ -x "$app" && -f "$mime" && -f "$icon" ]] || {
        echo "Missing installed desktop assets under $root" >&2; exit 1;
    }
    mkdir -p "$data/applications" "$data/mime/packages" "$icons"
    # Do not replace a user-customized registration during an upgrade.
    if [[ -e "$entry" || -L "$entry" ]]; then
        if [[ -L "$entry" ]] || ! desktop_entry | cmp -s - "$entry"; then
            echo "Warning: retaining customized desktop entry: $entry" >&2
        fi
    else
        desktop_entry > "$entry"
    fi
    if [[ -e "$definition" || -L "$definition" ]]; then
        if [[ -L "$definition" ]] || ! cmp -s "$mime" "$definition"; then
            echo "Warning: retaining customized MIME definition: $definition" >&2
        fi
    else
        cp -- "$mime" "$definition"
    fi
    for type in "${types[@]}"; do
        # The MIME icon names are shared by all Tonatiuh++ installations.
        if [[ ! -e "$icons/$type.png" && ! -L "$icons/$type.png" ]]; then
            cp -- "$icon" "$icons/$type.png"
        fi
    done
else
    # IFW reverses this operation before extracting/removing the payload.
    # Preserve user-customized entries and other installations.
    if [[ -f "$entry" && ! -L "$entry" ]] && desktop_entry | cmp -s - "$entry"; then
        rm -- "$entry"
    fi
    if [[ -f "$definition" && ! -L "$definition" ]] && cmp -s "$mime" "$definition"; then
        rm -- "$definition"
    fi
    shopt -s nullglob
    remaining=("$data/mime/packages"/org.cst-modelling-tools.tonatiuhpp-*.xml)
    if [[ ${#remaining[@]} == 0 ]]; then
        for type in "${types[@]}"; do
            if [[ -f "$icons/$type.png" && ! -L "$icons/$type.png" ]] && cmp -s "$icon" "$icons/$type.png"; then
                rm -- "$icons/$type.png"
            fi
        done
    fi
fi
refresh
echo "Tonatiuh++ desktop registration: $action ($entry)"
