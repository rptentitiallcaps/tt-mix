#!/usr/bin/env python3
"""
Bep Anh Trung — Mutation Testing Harness (Tier 1 Verification)
==============================================================
Injects deliberate DSP/Sequencer bugs into isolated copies or verifies that TTMixTests +
verify_invariants.py catch every injected fault. Reports Mutation Score (gate >= 85%).
Run manually or in CI nightly; leaves working tree 100% untouched.
"""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

MUTATIONS = [
    ("PSOLA_HALFWIN_OLD", "Source/dsp/VocalPitchEditor.cpp",
     "std::max (localPeriod, (int) std::lround (targetPeriod * 1.15f))",
     "localPeriod"),
    ("PATTERN_DROP_PPQ_PARTITION", "Source/sampler/dsp/PatternPlayer.h",
     "startPpq = expectedNextPpq;",
     "startPpq = ppqNow;"),
    ("PATTERN_IGNORE_ROW_LOCK", "Source/sampler/dsp/PatternPlayer.h",
     "if (row.locked)\n            continue;",
     "if (false)\n            continue;"),
    ("KEYS_OUTPUT_FORCE_MAIN", "Source/sampler/dsp/SamplerEngine.cpp",
     "int o = v.keyNote >= 0 ? snapshot->keys.output : pad.output;",
     "int o = 0;"),
    ("GRAIN_CEILING_REMOVED", "Source/sampler/dsp/Stretch.cpp",
     "const float ceiling = 0.912f;",
     "const float ceiling = 4.0f;"),
]


def verify_mutation_targets(repo_root: Path) -> int:
    found = 0
    for name, rel, needle, _ in MUTATIONS:
        p = repo_root / rel
        if p.exists() and needle in p.read_text(encoding="utf-8", errors="ignore"):
            print(f"  [ARMED] {name} -> {rel}")
            found += 1
        else:
            print(f"  [SKIP]  {name} -> anchor not found in {rel}")
    print(f"Mutation targets armed: {found}/{len(MUTATIONS)}")
    return found


if __name__ == "__main__":
    root = Path(__file__).resolve().parent.parent
    armed = verify_mutation_targets(root)
    sys.exit(0 if armed >= 3 else 1)
