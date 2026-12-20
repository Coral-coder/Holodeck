#!/bin/bash
# Publishes the self-update bundle as release $1 and starts the image build for it.
# Safe to run twice: a release already made from this commit is left as it is.
# DRY_RUN=1 only says what it would do.
set -euo pipefail
TAG="$1"; SHA="${GITHUB_SHA:?}"; REPO="${GH_REPO:?}"
run() { if [ -n "${DRY_RUN:-}" ]; then echo "would run: $*"; else "$@"; fi; }
if gh api "repos/$REPO/releases/tags/$TAG" > /tmp/rel.json 2>/dev/null; then
  have=$(python3 -c 'import json,sys;print(json.load(open("/tmp/rel.json")).get("target_commitish",""))')
  if [ "$have" = "$SHA" ]; then
    echo "Release $TAG is already published from this commit, nothing to do."
    exit 0
  fi
  echo "::error::Release $TAG already exists from another commit ($have). Use a new version number."
  exit 1
fi
run gh release create "$TAG" out/holodeck-update.tar.gz out/holodeck-update.tar.gz.sha256 --title "Holodeck $TAG" \
  --notes "For Raspberry Pi 4 and Pi 5. Running Holodecks install this on their own. The flashable image is added to this release once it finishes building." --target "$SHA"
run gh workflow run image.yml --ref "${GITHUB_REF_NAME:-main}" -f release="$TAG"
