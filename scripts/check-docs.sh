#!/usr/bin/env bash
# Fast documentation/structure validation (CI + local).
set -euo pipefail
cd "$(dirname "$0")/.."

fail=0
for f in README.md CONTRIBUTING.md LICENSE \
         docs/repository-evaluation.md docs/architecture.md \
         docs/bootflow.md docs/memory-map.md docs/isa-support.md \
         docs/development-log.md docs/development-roadmap.md; do
  if [ ! -s "$f" ]; then echo "MISSING/EMPTY: $f"; fail=1; fi
done

grep -q "awaiting approval" docs/development-roadmap.md || true
grep -qi "RVA23" docs/isa-support.md || { echo "isa-support.md lacks RVA23"; fail=1; }
grep -q "0x8000_0000" docs/memory-map.md || { echo "memory-map.md lacks DRAM base"; fail=1; }
grep -q "not.*compliance\|no compliance claim\|never.*compliance" docs/isa-support.md -i \
  || { echo "isa-support.md lacks the compliance disclaimer"; fail=1; }
grep -q "placeholder" browser/public/index.html \
  || { echo "browser/public/index.html dummy console missing placeholder marker"; fail=1; }

if [ "$fail" -ne 0 ]; then echo "check-docs: FAILED"; exit 1; fi
echo "check-docs: OK"
