#!/usr/bin/env bash
# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "${REPO_ROOT}"

source tools/envsetup.sh
./hab sync . --target macos-demo

cmake -S markdown/example/macos -B markdown/example/macos/build -G Ninja
cmake --build markdown/example/macos/build --target serval_markdown_macos_demo
