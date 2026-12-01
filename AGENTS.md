# Dionite project instructions

## Work priority

- Keep working through `docs/IMPLEMENTATION-PLAN.md` with code, content and bug
  fixes. Do not stop after a documentation-only or partial step.
- Finish the plan end to end before treating the project as delivered.

## Testing rule

- **Do not run tests, builds, lint, sanitizers, benchmarks, smoke tests,
  compile checks or any other verification until every code task in
  `docs/IMPLEMENTATION-PLAN.md` is completed 100% end to end.**
- Do not stop coding in order to run a gate.
- Only run the full verification suite at the very end, after all coding work is
  complete, unless the user explicitly asks for testing sooner.
- A request for testing overrides this rule only for that explicit request.
