#!/bin/sh
# Builds and runs the desktop tests of the pure core (no Quest toolchain needed).
set -e
cd "$(dirname "$0")/.."
g++ -std=c++20 -O1 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -Iinclude \
  tests/test_core.cpp src/core/*.cpp -o /tmp/c2_core_test -pthread
/tmp/c2_core_test
