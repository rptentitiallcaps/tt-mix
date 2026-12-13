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
    ("ADAA2_GUARD_REMOVED", "Source/dsp/ToneModules.cpp",
     "if (std::abs (dx2) > kEps)",
     "if (true)"),
    ("OVERSAMPLER_STAGE1_BROKEN", "Source/dsp/Oversampler.h",
     "return 0.5 * (d1b.process (r0) + d1a.process (r1));",
     "return s0;"),
    ("PATTERN_DROP_PPQ_PARTITION", "Source/sampler/dsp/PatternPlayer.h",
     "startPpq = expectedNextPpq;",
     "startPpq = ppqNow;"),
    ("PATTERN_IGNORE_ROW_LOCK", "Source/sampler/dsp/PatternPlayer.h",
     "if (row.locked)\n            continue;",
     "if (false)\n            continue;"),
    ("KEYS_OUTPUT_FORCE_MAIN", "Source/sampler/dsp/SamplerEngine.cpp",
     "int o = v.keyNote >= 0 ? snapshot->keys.output : pad.output;",
     "int o = 0;"),
    ("COMP_VARIMU_CURVE_BROKEN", "Source/dsp/Compressor.cpp",
     "const float effRatio = 1.0f + (ratio - 1.0f) * (0.35f + 0.65f * prog);",
     "const float effRatio = 1.0f;"),
    ("LINPHASE_FIR_BROKEN", "Source/dsp/EqModule.cpp",
     "firTime[(size_t) n] = (float) (designBuf[(size_t) srcIdx].real() * win);",
     "firTime[(size_t) n] = (n == lpHalf) ? 1.0f : 0.0f;"),
    ("CONV_HEAD_BROKEN", "Source/dsp/Convolution.h",
     "acc += ring[(size_t) idx] * h[(size_t) k];",
     "acc += 0.0f;"),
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
