#!/usr/bin/env bash
# VFlow 6.4.0: host-side pure-C state machine tests (no UIKit/Theos required)
set -euo pipefail
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
"$CC" -std=c11 -Wall -Wextra -Werror -O0 -g tests/test_state.c -o /tmp/vflow_state_test
/tmp/vflow_state_test
