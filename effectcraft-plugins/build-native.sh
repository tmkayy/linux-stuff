#!/bin/bash
# Compile src/*.c to one native helper program (needs gcc).
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
mkdir -p helpers
gcc -O3 -march=native -ffp-contract=off -fno-math-errno -fopenmp -Wall -Wextra -Wno-unused-parameter \
	-o helpers/effectcraft-helper-looks src/*.c
echo "built helpers/effectcraft-helper-looks"
