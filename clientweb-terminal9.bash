# ClientWeb integration for Terminal9's interactive Bash panes.
[[ ${BASH_VERSION-} ]] || return 0

_terminal9_clientweb_plugin_source=${BASH_SOURCE[0]}
_terminal9_clientweb_plugin_dir=${_terminal9_clientweb_plugin_source%/*}
[[ $_terminal9_clientweb_plugin_dir == "$_terminal9_clientweb_plugin_source" ]] &&
    _terminal9_clientweb_plugin_dir=.
_terminal9_clientweb_plugin_dir=$(
    cd -- "$_terminal9_clientweb_plugin_dir" 2>/dev/null && pwd -P
)
[[ -n $_terminal9_clientweb_plugin_dir ]] ||
    _terminal9_clientweb_plugin_dir=$HOME/CascadeProjects/clientweb_terminal9_plugin
unset _terminal9_clientweb_plugin_source

_terminal9_clientweb_resolve_root() {
    if [[ -n ${CLIENTWEB_PLUGIN_ROOT:-} ]]; then
        printf '%s\n' "$CLIENTWEB_PLUGIN_ROOT"
    elif [[ -n ${CLIENTWEB_LAUNCHER:-} ]]; then
        printf '%s\n' "${CLIENTWEB_LAUNCHER%/*}"
    elif [[ -x $_terminal9_clientweb_plugin_dir/clientweb ]]; then
        printf '%s\n' "$_terminal9_clientweb_plugin_dir"
    elif [[ -x $HOME/CascadeProjects/clientweb_terminal9_plugin/clientweb ]]; then
        printf '%s\n' "$HOME/CascadeProjects/clientweb_terminal9_plugin"
    elif [[ -x $HOME/CascadeProjects/clientweb-1.0/clientweb ]]; then
        printf '%s\n' "$HOME/CascadeProjects/clientweb-1.0"
    fi
}

_terminal9_clientweb_resolve_launcher() {
    if [[ -n ${CLIENTWEB_LAUNCHER:-} ]]; then
        printf '%s\n' "$CLIENTWEB_LAUNCHER"
    else
        local root
        root=$(_terminal9_clientweb_resolve_root)
        [[ -n $root ]] && printf '%s\n' "$root/clientweb"
    fi
}

_terminal9_clientweb_check_launcher() {
    local launcher
    launcher=$(_terminal9_clientweb_resolve_launcher)
    if [[ -z $launcher || ! -x $launcher ]]; then
        printf 'ClientWeb: launcher not found; set CLIENTWEB_LAUNCHER or CLIENTWEB_PLUGIN_ROOT.\n' >&2
        return 127
    fi
    printf '%s\n' "$launcher"
}

_terminal9_clientweb_resolve_terminal9() {
    if [[ ${TERMINAL9_NATIVE_PLUGIN_SUPPORTED:-} == 1 &&
            -n ${TERMINAL9_BIN:-} && -x $TERMINAL9_BIN ]]; then
        # Prefer the running native-capable host over a stale user override.
        printf '%s\n' "$TERMINAL9_BIN"
    elif [[ -x $HOME/CascadeProjects/terminal9-2.8.7/terminal9 ]]; then
        printf '%s\n' "$HOME/CascadeProjects/terminal9-2.8.7/terminal9"
    elif [[ -x $HOME/CascadeProjects/terminal9-2.8.6/terminal9 ]]; then
        printf '%s\n' "$HOME/CascadeProjects/terminal9-2.8.6/terminal9"
    elif [[ -x $HOME/CascadeProjects/terminal9-2.8.5/terminal9 ]]; then
        printf '%s\n' "$HOME/CascadeProjects/terminal9-2.8.5/terminal9"
    elif [[ -n ${TERMINAL9_BINARY:-} && -x $TERMINAL9_BINARY ]]; then
        printf '%s\n' "$TERMINAL9_BINARY"
    elif [[ -n ${TERMINAL9_PANE_SOCKET:-} ]]; then
        return 0
    fi
}

clientweb_gui() {
    local launcher
    launcher=$(_terminal9_clientweb_check_launcher) || return
    "$launcher" "$@"
}

# Explicit text mode remains available; graphical embedding is the default.
clientweb_here() {
    local launcher
    launcher=$(_terminal9_clientweb_check_launcher) || return
    "$launcher" --text "$@"
}

_terminal9_clientweb_open_native_window() {
    local target=${1-}
    local private_mode=${2:-0}
    local search=${3:-0}
    local launcher root module helper terminal9_bin native_plugin_dir
    local installed_module installed_helper
    launcher=$(_terminal9_clientweb_check_launcher) || return
    root=$(_terminal9_clientweb_resolve_root)
    if [[ -z $root ]]; then
        printf 'ClientWeb: plugin root not found; set CLIENTWEB_PLUGIN_ROOT.\n' >&2
        return 127
    fi

    if [[ $search == 1 ]]; then
        target=$(python3 -c \
            'import sys, urllib.parse; print("https://duckduckgo.com/?" + urllib.parse.urlencode({"q": sys.argv[1]}))' \
            "$target") || return
    elif [[ -n $target ]]; then
        target=$("$launcher" --normalize-target "$target") || return
    else
        target=about:blank
    fi

    module=$root/clientweb-native.so
    helper=$root/cef-browser-helper.bin
    if [[ ! -f $module || ! -x $helper ||
          $root/Makefile -nt $module || $root/Makefile -nt $helper ||
          $root/clientweb-app.cpp -nt $module ||
          $root/cef/cef_browser_helper.cpp -nt $helper ]]; then
        if ! make -C "$root" clientweb-native-plugin; then
            printf 'ClientWeb: could not build the native Chromium plugin.\n' >&2
            return 1
        fi
    fi
    native_plugin_dir=${XDG_CONFIG_HOME:-$HOME/.config}/terminal9/plugins
    installed_module=$native_plugin_dir/clientweb-native.so
    installed_helper=$native_plugin_dir/cef-browser-helper.bin
    if [[ ! -f $installed_module || $module -nt $installed_module ]]; then
        if ! install -Dm755 "$module" "$installed_module"; then
            printf 'ClientWeb: could not install the native plugin to %s.\n' \
                "$native_plugin_dir" >&2
            return 1
        fi
    fi
    if [[ ! -x $installed_helper || $helper -nt $installed_helper ]]; then
        if ! install -Dm755 "$helper" "$installed_helper"; then
            printf 'ClientWeb: could not install the CEF helper to %s.\n' \
                "$native_plugin_dir" >&2
            return 1
        fi
    fi

    terminal9_bin=$(_terminal9_clientweb_resolve_terminal9)
    if [[ -z $terminal9_bin ]]; then
        printf 'ClientWeb: native plugins require Terminal9 2.8.5 or newer. Set TERMINAL9_BINARY to its executable.\n' >&2
        return 127
    fi

    TERMINAL9_WINDOW_PLUGIN=clientweb \
        TERMINAL9_NATIVE_PLUGIN_DIR="$native_plugin_dir" \
        CLIENTWEB_INITIAL_URL="$target" \
        CLIENTWEB_INITIAL_PRIVATE="$private_mode" \
        "$terminal9_bin"
}

clientweb_window() {
    _terminal9_clientweb_open_native_window "${*}" 0 0
}

clientweb() {
    if [[ $# -eq 0 ]]; then
        clientweb_window
        return
    fi
    case $1 in
        --gui)
            shift
            clientweb_gui "$@"
            ;;
        --text)
            shift
            clientweb_here "$@"
            ;;
        --private)
            shift
            if [[ $# -eq 0 ]]; then
                printf 'Usage: clientweb --private <address or search terms>\n' >&2
                return 2
            fi
            _terminal9_clientweb_open_native_window "$*" 1 0
            ;;
        --search)
            shift
            if [[ $# -eq 0 ]]; then
                printf 'Usage: clientweb --search <search terms>\n' >&2
                return 2
            fi
            _terminal9_clientweb_open_native_window "$*" 0 1
            ;;
        --dump|hash|help|--help|-h|--version|--normalize-target|--history-list|--history-clear|--history-get|--history-delete|--bookmark-add|--close|--back|--forward|--private-mode-on|--private-mode-off|--hide|--unhide)
            local launcher
            launcher=$(_terminal9_clientweb_check_launcher) || return
            "$launcher" "$@"
            ;;
        -*)
            local launcher
            launcher=$(_terminal9_clientweb_check_launcher) || return
            "$launcher" "$@"
            ;;
        *)
            clientweb_window "$*"
            ;;
    esac
}

hashfile() {
    if [[ $# -eq 0 ]]; then
        printf 'Usage: hashfile [--algorithm TYPE] FILE...\n' >&2
        return 2
    fi
    local launcher
    launcher=$(_terminal9_clientweb_check_launcher) || return
    "$launcher" hash "$@"
}

url() {
    if [[ $# -eq 0 ]]; then
        printf 'Usage: url [private] <address or search terms>\n' >&2
        return 2
    fi
    if [[ $1 == private ]]; then
        shift
        if [[ $# -eq 0 ]]; then
            printf 'Usage: url private <address or search terms>\n' >&2
            return 2
        fi
        _terminal9_clientweb_open_native_window "$*" 1 0
    else
        clientweb_window "$*"
    fi
}
