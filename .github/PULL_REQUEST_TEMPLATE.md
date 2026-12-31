<!-- Title: <type>(<scope>): <description>
     type: feat, fix, docs, style, refactor, test, build, ci, perf or chore -->

## Closing issue

<!-- Required. Use an issue in this repository; a link to another repository does not satisfy the linked-issue check. -->

Fixes #<same-repository issue number>

## Summary

<!-- What changed and why. -->

## Validation

<!-- List the commands you ran and their results, and what you did not run.
     cmake -B build -DEBLDR_BUILD_TESTS=ON && cmake --build build
     ctest --test-dir build --output-on-failure --no-tests=error
     python3 -m pytest tests/
     For a box that does not apply, leave it open and add "N/A: reason". -->

- [ ] Relevant tests, linters, and documentation checks pass.
- [ ] No secrets, credentials, internal hostnames, or production data are included.
- [ ] Repository-specific contribution guidance has been followed.
- [ ] User-facing or operational documentation is updated when behavior changes.

## Risk and rollout

<!-- Compatibility, flash or RAM size, boards affected, rollback. Write "None" only when nothing applies. -->
