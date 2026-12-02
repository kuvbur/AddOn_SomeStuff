# AGENTS.md — AddOn_SomeStuff

Repository-specific rules for both Codex and Hermes. Global agent behavior lives in the runtime's instructions (SOUL.md for Dixie Flatline). Current explicit user instructions take precedence; preserve honesty and user work. IDEA.md records task state, not authorization.

## 1. Project

- Archicad C++ Add-On, AC22–30 (`devKitLinks` 22–30; `AC_30` guard in `CommonFunction.hpp`), Windows + macOS.
- No default AC version. Resolve from task → build config → existing `#if` blocks → test files. If unresolved and material, ask before SDK-sensitive edits.
- Project C++ source search: `Sources/AddOn/` only, targeted, no unrestricted recursive disk/repo scans. This does not restrict inspection of target SDK headers, build/config files, tools, or resources needed for the task.
- Edit `Sources/AddOnResources/` only when required.

## 2. Workflow

Read AGENTS.md → IDEA.md → project memory/landmines → module card + discrepancies → targeted source inspection → resolve target AC version(s) → verify SDK/API → diagnose → issue before code edits → minimal change → format → LSP → build → runtime as applicable → diff/review → checkpoint if authorized → record state/knowledge → answer.

Check `git status` before touching files. Scale work to the task. Do not edit outside scope or discard user changes. Preserve existing naming, formatting, architecture and public interfaces; no unrelated refactoring. Russian comments for non-obvious intent only. No parallel Archicad API calls or new threading without verified compatibility and explicit approval.

Commits and Docs/ updates only on explicit owner request (§8.1, §10); a validated step is not permission to commit. No routine Docs/ updates during implementation; exceptions in §10.

## 3. Project Knowledge & Navigation

Use the memory and skills available in the current runtime. OpenViking in Hermes is subject to availability; it is unavailable in the documented Codex setup. Do not require unavailable tools, invent capabilities, or treat absence alone as a blocker.

Before non-trivial errors, unfamiliar symbols, `ACAPI_*` calls or architecture decisions:

- Read IDEA.md, relevant landmines and available project memory.
- Read `Docs/modules/<module>.md` if present and `Docs/DISCREPANCIES.md` before raw-source digging in a familiar area. Cards describe contracts, side effects, callers/callees. Their commit hash and source hashes indicate freshness; live source overrides stale documentation. Verify the specific detail being changed.
- Call-site questions: `Docs/_generated/callgraph.json` first. Full `pk/` slice; stale Roombook/Spec slice; elsewhere `[не проверено]` per `Docs/_progress.md`. A fresh relevant hit may replace a live query; check `meta.generated`, use clangd/targeted grep on doubt. A miss is not evidence of absence.
- Definitions/references: Clangd MCP → targeted source inspection. Inspect Git history when useful.
- Map/architecture: `Docs/REPOMAP.md`, `Docs/ARCHITECTURE.md`, module cards. See §10 for generation and freshness.

Store durable repository constraints and landmines in this file, active task state in IDEA.md, and other reusable engineering knowledge in available project memory. Record only material new findings, not routine edits/builds. Do not duplicate records unnecessarily.

## 4. SDK Verification & Landmines

Before touching any `ACAPI_*` call, use `lightrag` skill where available: target-version SDK lookup, signature, ownership, lifetime, transaction/undo, version differences and fallback procedure. Without the skill/tool, perform equivalent verification directly.

SDK contracts: target-version headers → official documentation → verified usage. Project behavior: live source/call sites → build/config → tests/runtime evidence → project docs. Local RAG chunks count as source evidence only when provenance, version and freshness match the claim. Synthesized answers and memory are not primary evidence. Never extrapolate API behavior from unrelated versions or systems. Mark unresolved material claims `not verified` with reason and what would resolve them.

**JS bridge.** Inline functions registered via `RegisterACAPIJavaScriptObject` (§9). Parse `JSFunction` arguments via `DynamicCast<JSValue>`; `DynamicCast<JSArray>` crashes Archicad (latent R1–R2 crash). JSON commands were removed (b7a996b); do not reintroduce them. Reply is a JSON string: nested `DG::JSObject`/`JSArray` passed to JS are silently lost; flatten the reply.

**HashTable iteration.** `CurrentPair` changed from pointers to references in AC28+. Iterator access remains `operator->`: `cIt->key` is correct for AC22–29; `cIt.key` is not valid iterator access (dot form is for range-for). Verify AC30 separately before relying on this pattern.

Other landmines: Archicad profiles (§6), shared `Helpers.cpp` (§8), resource IDs and `.apx` encoding (§11), docs location (§10), deliberate do-not-fix items (§12).

## 5. Formatting

After every `.cpp`/`.hpp`/`.h` edit, format changed lines only: `git clang-format` for tracked files or `clang-format -i --lines=<from>:<to> file`. New files may be formatted whole. Keep formatter output; no manual indentation/include fixes or whole-file formatting of existing files. Reverse unrelated formatting hunks (observed in `BrowserPalette.cpp`) without touching user changes.

## 6. Validation & Debug

**LSP:** inspect via Clangd; regenerate compile DB only if needed:

- Win: `python Tools\BuildAddOn.py -c config.json -v <version> --lsp`
- Mac: `python3 Tools/BuildAddOn.py -c config.json -v <version> --lsp`

**Build:** only when no Visual Studio MCP debug session is active:

- Win: `python Tools\BuildAddOn.py -c config.json -v <version>`
- Mac: `python3 Tools/BuildAddOn.py -c config.json -v <version>`

Claim `compiled` only after a successful post-change `BuildAddOn.py` build or `restart_archicad_for_test.ps1` build on the stated target platform/version. VS MCP `build_solution` debug-loop builds do not count as final validation.

**Runtime:** only when no VS MCP debug session is active.

- Win: run `Tools\restart_archicad_for_test.ps1` from repo root (`D:\SomeStuff_addon` in the documented setup). Final build + Archicad launch; runs `Tools/test_json_commands.py` (exit 70 on failure), but does not collect C++ test results.
- Mac: no equivalent runner documented; report and ask if runtime validation is required.
- Read C++ test/debug output (`DBprnt`/`DBtest`) via VS MCP `output_read`, Debug («Отладка») pane, not a results file.
- Claim `tested` only for actually executed and observed behavior. Report build, runtime, and test results independently, with version/platform and material missing checks. Build+load is not proof of test success.

**Live debug:** use `visualstudio-cpp-debugger` skill where available. Loading path, debugger/runner conflict and relink verification: its `archicad-somestuff.md` reference. If observed behavior confirms or contradicts a module card, record one line in IDEA.md Observations; update the card at the authorized docs stage (§10).

**Profiles:** never delete `%LOCALAPPDATA%\GRAPHISOFT\ARCHICAD__*`; temp directories may contain needed projects. Empty `MainWindowTitle` and silent port 19723 when Archicad fails to reach its window → report and ask the owner to handle cleanup.

**HTML:** after every `Interface_ru.html` edit run `powershell -File Tools/test_html.ps1` before claiming the interface tested.

## 7. Tests

`Sources/AddOn/tests/TestFunc.cpp/.hpp`, active under `TESTING`.

- Writing/fixing tests: production code is read-only. If a test exposes a production bug, stop that fix path, report file/function/cause; production fix is a separate task.
- Never modify `Test_file/*.pln` in a normal test task.
- Do not weaken tests to hide defects.

## 8. Git & GitHub

Inspect working tree, index and diff. Isolate intended changes; never stage unrelated user changes. Stop if isolation is unsafe. Do not stage `Build/` (including `Build/LspCompileCommands/`, `Build/DevKit/`) or `compile_commands.json`. `Reviews/` is gitignored, a local review tracker, BOM+LF; edit via Python `utf-8-sig`, not plain text write.

Never autonomously stash/reset user work, run `git checkout .`, `git clean`, amend, rebase/rewrite history, force-push, bypass hooks (`--no-verify`) or delete unrelated files. Push, merge and branch switching only on explicit request. Roll back only agent-owned changes (revert own commits, reverse own hunks in mixed files) when they introduce regressions or remain unvalidated after two failed recovery attempts; never discard user edits.

**Branching:** `master` is the trunk and working branch. Do not create branches (owner ban), including per-module branches. Existing `roombook_refactor`, `spec_refactor`, `gh-pages` are legacy, not templates. No autonomous branch switching. `Helpers.cpp` is shared by ~29 files: one task at a time under lock, no parallel edits. If Codex and Hermes edits overlap, stop before modifying or committing conflicting hunks; do not assume ownership from the file path alone.

### 8.1 Checkpoints

Explicit owner commit request required, even for validated steps. Complete required Docs/ updates first (§10). Commit only validated, intended changes with explicit paths; never checkpoint broken/unverified work. Do not build further changes on a known broken state.

```text
[step-ref] short description
Refs: IDEA.md step <n>
Refs: #N
```

`Refs: #N` for code changes only. Do not add `Co-Authored-By`, `Generated with`, or other tool/model attribution to commits, issues or PRs unless requested.

### 8.2 Issues

- Each code wish/bug (found or fixed) → GitHub issue in `kuvbur/AddOn_SomeStuff` before code changes. Use `gh` CLI and `addon-somestuff-issues` skill where available. Deduplicate first; comment on existing issue instead. Backlink in IDEA.md, `Refs: #N` in commit.
- Documentation/instruction-only changes need no issue unless accompanying code changes that do.
- Before closing an issue, run `Tools\restart_archicad_for_test.ps1` even after live debugging, and read actual C++ test output (§6). If required validation cannot run, leave the issue open and report why.
- Windows: `gh.exe` expected on PATH (known install `C:\Program Files\GitHub CLI\gh.exe`). On API failure despite working CLI, check `HTTP_PROXY`/`HTTPS_PROXY`/`NO_PROXY` before assuming auth failure; no re-login/credential replacement until network access is verified.

## 9. BrowserPalette / HTML

`Sources/AddOn/dialogs/BrowserPalette.cpp/.hpp` loads `Sources/AddOnResources/RFIX/HTML/Interface_ru.html` from disk. Bridge: §4.

Follow `Sources/AddOnResources/RFIX/HTML/ТЗ интерфейс.md` for HTML changes; validation per §6. `html_to_hpp.py`/`HTML_Pages.hpp` are absent; HTML-in-HPP is out of scope.

## 10. Documentation & Task State

### 10.1 IDEA.md

Read before non-trivial work; re-read before writing if potentially changed. Resume the active task only if the current request continues it; otherwise park the previous task with its state and open a new one. Define Scope, target AC version(s), and Plan before implementation. No out-of-scope work without a separate task.

Markers: `[ ]` pending, `[/]` in progress, `[x]` completed and validated. For code changes keep `Docs/ update before checkpoint` pending until the owner commands the commit and the required docs update succeeds.

Before ending, update current state, last completed step, next action, last checkpoint. Archive completed tasks in `## Archive` or `IDEA_ARCHIVE.md`; keep active state concise, not a tool transcript. Task-specific pitfalls stay in IDEA.md; durable landmines belong in AGENTS.md.

```markdown
# Current Task

## Task

## Scope

## Status <!-- IN_PROGRESS / WAITING_FOR_TEST / BLOCKED -->

## Last Completed

## Next Step

## Last Checkpoint

## Plan

## Observations

## Pitfalls

## Decisions

## Archive
```

### 10.2 Docs/

- `Docs/ARCHITECTURE.md` — modules, layers, Mermaid dependencies.
- `Docs/REPOMAP.md` — generated repo map and stats.
- `Docs/modules/<module>.md` — module cards; full "Вызывает"/"Вызывается из" template only for `pk/`, elsewhere `[не проверено]`.
- `Docs/DISCREPANCIES.md` — comment/code mismatches; no fixes without confirmation.
- `Docs/_generated/symbols.json`, `callgraph.json` — deterministic clangd data; `source_hashes.json` — source SHA-256 for freshness.
- `Docs/_progress.md` — sole resume source for documentation work.
- `Docs/tools/UPDATE_PROCEDURE.md` — read before doc updates; `_generated/` collected via clangd MCP `textDocument/documentSymbol` per file (§2 of that procedure).
- `Tools/check_docs.py` — path, coordinate (COORD), hash freshness and `Состояние кода: <hash>` lag checks; `--update` rewrites hashes, `--strict` treats STALE as error.

**Update only on explicit owner commit command**, not after intermediate edits, builds or reviews. `Docs/` is read-only during work except:

- Comment/code mismatch that would otherwise be lost: record in IDEA.md or `DISCREPANCIES.md`.
- A changed contract that already misleads the next module-card reader: correct the affected card as part of the step and report the exception.

Before authorized code checkpoint: code built/verified → collect symbols/callgraph → update affected module cards, discrepancies and architecture/repomap if structure changed → update `_progress.md` → `python Tools/check_docs.py --update` → clean `python Tools/check_docs.py` report → diff → one commit containing code and docs.

No line numbers in module cards; reference symbols. Coordinates belong only in `Docs/_generated/symbols.json`.

Docs lag is acceptable while the pending IDEA.md item exists. Report materially stale affected cards, not a routine documentation status line. Do not present stale docs as current.

**Docs location:** no separate documentation branch. Docs travel with code checkpoints on `master`. If missing, inspect content/history (`git log --oneline -1 master -- Docs/`), not other branches.

## 11. Resource String IDs (`AddOn.grc.in`)

Resource ID = ordinal position in `'STR#'` block, not `/* [ N ] */` comment (`cl /E` strips comments), so comment numbers can drift from real IDs (block `32501` once had comment `[ 93]` = ID 91). Always recount after `.grc` edits.

Verify ID → text against preprocessed `.grc.i` after a relevant build; reuse an existing build only if current for the resource and target. Example for AC25, block 32501:

```bash
python - <<'PY'
import re
s = open(r'Build/SomeStuff/25/ResourceObjects/AddOn.grc.i', encoding='utf-8').read()
i = s.find(' 32501 '); j = s.find('{', i); k = s.find('\n}', j)
rows = re.findall(r'"((?:[^"\\]|\\.)*)"', s[j:k])
for cid in (90, 91, 92): print(cid, repr(rows[cid-1][:40]))
PY
```

Use the actual target build path, block and affected IDs. Row index N-1 = ID N. RU blocks: `32000/32500/32501`; ENG: `33000/33500/33501`. `.apx` text is UTF-8, not UTF-16 (`utf-16-le` search gives false negatives).

## 12. Known — do not fix without explicit request

- `Dimensions.cpp` — `pen_original`.
- Roombook — recreation of finish elements.
- `Sync.cpp` — cumulative `epm`.

If diagnosis leads here, stop that fix path and report the deliberate exclusion.

## 13. Internal Final Check & Output

Silently check intended diff, user changes preserved, target version/platform, SDK evidence, formatting/LSP/build/runtime as applicable, issue linkage, IDEA.md state and pending/authorized docs updates. Record durable findings where applicable. Do not mark an unperformed or inconclusive check successful.

Report results, evidence, validation and material remaining issues. If asked why something happened, inspect actual logs, git metadata, config or hooks; a plausible explanation is not evidence. No routine memory/skill/tool/checkpoint inventories, empty sections or compliance reports. Mention internal operations only when requested, relevant to the deliverable or materially limiting the result.
