#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# Wildfire Video Editor - Standalone macOS App Bundler & Portability Tool
# ==============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
python3 "${SCRIPT_DIR}/bundle_mac.py"
