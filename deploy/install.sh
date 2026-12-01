#!/bin/bash
set -euo pipefail

project_dir=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
binary=${1:-"$project_dir/build/newsbrief"}
root=${DESTDIR:-}
if [[ ! -x "$binary" ]]; then
    printf 'Build newsbrief first, or pass the executable path. Missing: %s\n' "$binary" >&2
    exit 1
fi
if [[ -n "$root" && "$root" != /* ]]; then
    echo 'DESTDIR must be an absolute path.' >&2
    exit 1
fi

config_owner=()
state_owner=()
if [[ -z "$root" ]]; then
    if (( EUID != 0 )); then
        echo 'Run the installer as root.' >&2
        exit 1
    fi
    getent group newsbrief >/dev/null || groupadd --system newsbrief
    id -u newsbrief >/dev/null 2>&1 ||
        useradd --system --gid newsbrief --no-create-home --shell /usr/sbin/nologin newsbrief
    config_owner=(-o root -g newsbrief)
    state_owner=(-o newsbrief -g newsbrief)
fi

config_dir="$root/etc/newsbrief"
install -d -m 0750 "${config_owner[@]}" "$config_dir"
install -d -m 0750 "${state_owner[@]}" "$root/var/lib/newsbrief"
mkdir -p -- "$root/usr/local/bin" "$root/etc/systemd/system"
install -d -m 0755 "$root/usr/local/libexec/newsbrief"
install -m 0755 "$binary" "$root/usr/local/libexec/newsbrief/newsbrief"
install -m 0755 "$project_dir/deploy/newsbrief-release" "$root/usr/local/bin/newsbrief"
install -m 0644 "$project_dir"/deploy/newsbrief-tick.{service,timer} "$root/etc/systemd/system/"
install -m 0644 "$project_dir/deploy/newsbrief-api.service" "$root/etc/systemd/system/"
install -m 0644 "$project_dir/topic.example.toml" "$config_dir/topic.example.toml"

local_config="$config_dir/topic.local.toml"
if [[ ! -e "$local_config" && ! -L "$local_config" ]]; then
    staged=$(mktemp "$config_dir/.topic.local.XXXXXX")
    trap 'rm -f -- "$staged"' EXIT
    install -m 0640 "${config_owner[@]}" "$config_dir/topic.example.toml" "$staged"
    if ln -T -- "$staged" "$local_config"; then
        printf 'Created %s\n' "$local_config"
    elif [[ ! -e "$local_config" && ! -L "$local_config" ]]; then
        exit 1
    fi
fi
