#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

apt_acotado() {
    local intento
    for intento in 1 2; do
        echo "apt-get $1 · intento $intento de 2"
        if sudo timeout -k 5s 45s apt-get -o Acquire::http::Timeout=15 -o Acquire::https::Timeout=15 \
            -o Acquire::Retries=0 -o DPkg::Lock::Timeout=15 -o APT::Update::Error-Mode=any "$@"; then
            return 0
        fi
    done
    return 1
}

apt_acotado update -q
apt_acotado install -qy "$@"
