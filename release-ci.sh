#!/bin/bash
#
# release-ci.sh - the release build for CI: ./release-ci.sh <major> <minor>
#   e.g. ./release-ci.sh 1 07
#
# release.sh with the version on the command line (no prompt). The matrix
# and the file names are release.sh's.
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later

set -e
cd "$(dirname "$0")"
if [[ $# -lt 2 ]]; then
    echo "Usage: $0 <major> <minor>"
    exit 1
fi
exec ./release.sh "$((10#$1)).$(printf '%02d' $((10#$2)))"
