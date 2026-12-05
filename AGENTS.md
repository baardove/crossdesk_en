# Agent Instructions (`baardove/crossdesk_en`)

This repository is the `baardove/crossdesk_en` English fork of CrossDesk. Every code, UI, configuration, or release update on this fork **must** follow the versioning and version-history rules below.

## Mandatory Fork Versioning & History Rules

### 1. Increment the Fork Version Build on Every Update
- Every committed update (feature, bug fix, UI change, or release/packaging build) **must** increment `BRANCH_VERSION` (format `-BOM-branch-X.Y`, producing `<base>-BOM-branch-X.Y`, e.g. `1.7.8-BOM-branch-0.5` -> `1.7.8-BOM-branch-0.6`).
- Run one of:
  - `python3 scripts/version.py bump branch` — increment the minor fork build (`-BOM-branch-X.(Y+1)`).
  - `python3 scripts/version.py bump branch major` — increment for a major fork milestone (`-BOM-branch-(X+1).0`).
  - `python3 scripts/version.py set branch 0.1` — reset when rebasing onto a new upstream base version (note: `scripts/version.py set client <X.Y.Z>` or `bump client ...` also resets `BRANCH_VERSION` to `-BOM-branch-0.1` automatically when the desktop base version changes).
- **Never** overwrite, decrement, or reuse a previous fork version build number.

### 2. Update Version History (`FORK_UPDATES.json`) on Every Update
- Prepend a new entry at the **top** of `"updates"` in `FORK_UPDATES.json` matching the newly incremented version:
  - `id`: `"fork-<base>-bom-<X>.<Y>"` (unique, e.g. `"fork-1.7.8-bom-0.6"`)
  - `version`: `"<base>-BOM-branch-<X>.<Y>"` (must match `python3 scripts/version.py show branch --field full`)
  - `title`: `"<base>-BOM-branch-<X>.<Y>: <Short Summary>"`
  - `date`: `"YYYY-MM-DD"`
  - `body`: Concise user-facing release notes summarizing the changes in this update, ending with `Releases: https://github.com/baardove/crossdesk_en/releases`.
- `FORK_UPDATES.json` powers the **Messages → English Fork** tab in the desktop client and is validated against `BRANCH_VERSION` by `python3 scripts/version.py check`.
- Keep `"updates"` strictly ordered from newest to oldest without skipping or duplicating versions.

### 3. Build & Packaging Coordination (`CROSSDESK_NO_BRANCH_BUMP`)
- Because `apps/desktop/xmake/rules/branch_version.lua` auto-increments `BRANCH_VERSION` on plain `xmake` builds, follow this exact workflow for each update:
  1. Bump `BRANCH_VERSION` **once** for the update (`python3 scripts/version.py bump branch`) and prepend the matching entry in `FORK_UPDATES.json`.
  2. Run iterative compile/test builds with `CROSSDESK_NO_BRANCH_BUMP=1`:
     ```sh
     CROSSDESK_NO_BRANCH_BUMP=1 xmake build crossdesk
     ```
     This ensures the compiled binary embeds the exact incremented version without skipping build numbers on compile retries.
  3. **Never** use `CROSSDESK_NO_BRANCH_BUMP=1` to skip incrementing the fork version for a new update.
- When packaging installers (`./apps/desktop/scripts/macos/pkg_arm64.sh`, `pkg_x64.sh`, `apps/desktop/scripts/linux/package_deb.sh`, `apps/desktop/scripts/windows/pkg_x64.ps1`), verify the output package filename and embedded version string match `python3 scripts/version.py show branch --field full`.

### 4. Mandatory Verification Before Finishing an Update
- Before committing or reporting an update complete, always run:
  ```sh
  python3 scripts/version.py check
  ```
  This verifies all upstream component versions (`desktop`, `android`, `ios`, `harmony`, `cli`, `mcp`, `pi`), validates `BRANCH_VERSION`, and enforces that the top entry in `FORK_UPDATES.json` matches the current full fork version in strictly descending order.
