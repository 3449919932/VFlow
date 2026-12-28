#!/usr/bin/env bash
# VFlow 6.4.4: host-side pure-C geometry tests (no UIKit/Theos required)
set -euo pipefail
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
"$CC" -std=c11 -Wall -Wextra -Werror -O0 -g tests/test_geometry.c -o /tmp/vflow_geometry_test -lm
/tmp/vflow_geometry_test
