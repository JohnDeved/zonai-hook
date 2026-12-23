# ZonaiHook agent instructions

Read [docs/contributing.md](docs/contributing.md) before changing code. That guide owns the build, source layout and style. This file defines when a change is ready to merge and ship.

## Start from the right source

- Verify GitHub `main` and start from that commit in an isolated branch or worktree. A local `main`, an installed binary and a scratch folder are not proof of what shipped.
- Reconcile existing work before rewriting it. Classify candidates as shipped, verified but unmerged, experimental or explicitly discarded. Never import discarded work, replace the current tree with a scratch snapshot, or overwrite unrelated edits.
- Use the model requested for this task. If the user asks for the latest model, verify what is current and available. Do not silently fall back or transfer a model choice from another task.

## Implement and review

- Keep diffs focused. Read the actual call sites and trace success, failure and cleanup before adding abstractions. Avoid duplicated paths, speculative fallbacks, dead code and broad formatting churn.
- Turn every reported bug into a regression test where practical. Show that it catches the original failure. Exercise the entry point players or mod authors use, not just a helper, and cover stale input, failure without partial changes, and reload/unload when applicable.
- Review the diff again after tests. Check ownership and lifecycle, stale state, failure handling and compatibility. Use an independent review for SDK ABI, rendering or loader changes when available. Do not add a per-frame script callback for work that belongs to a state-change event.
- Keep hand-written scripts in TypeScript with the repo's Oxc Standard configuration. Keep native code native. A new public gameplay API needs an actual runtime binding, generated types, documentation and an entry-point test in the same change. Document intentional native-only exceptions. A parity check of the current list does not detect a feature omitted from both sides.

## Verify, merge and ship

- Run `make scripts-check` for script and public SDK changes, `make test` for native changes, and relevant targeted checks from the contributing guide. Report exactly what passed, failed or was skipped and why. An offline test is not a live game test.
- Do not install, reload, restart or send input to a running game without the user's approval for that action. SDK/script reload and loader replacement are distinct. Prefer offline tests; protect saves, settings and other mods.
- When authorized to merge, verify the current remote base, review the final diff, rerun affected checks after integration, and verify the resulting commit on GitHub `main`. Do not force-push. If a change remains unmerged, state the blocker and who can resolve it.
- Treat **on main**, **built into the update**, **installed**, and **verified in-game** as separate states. For an update, build from the intended commit and verify the packaged runtime exposes the expected features. Record unavailable checks rather than claiming success.
