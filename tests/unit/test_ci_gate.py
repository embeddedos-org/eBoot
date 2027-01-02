"""The CI workflow must expose one job that summarises all the others.

`required_status_checks` is null on this repository's `master`. Branch protection can only
require a check by name, and the names this workflow produces are not usable
for that directly: `release` is skipped on every pull request, so requiring it would leave
every pull request waiting for a status that never arrives.

So `ci-gate` exists to be the one name to require. These tests keep it honest
-- specifically, they fail if someone adds a job to the workflow and does not
wire it into the gate, which would otherwise silently create a job that the
required check does not cover.
"""

import re

import json
import subprocess

import yaml
import pytest
from pathlib import Path


WORKFLOWS_DIR = Path(__file__).resolve().parents[2] / ".github" / "workflows"
WORKFLOW = WORKFLOWS_DIR / "ci.yml"

#: Every workflow that produces a pull-request status, and the display name a
#: maintainer must require for it. `CI Gate` covers ci.yml and nothing else --
#: cross-workflow `needs` is not something GitHub offers -- so the required
#: set is this mapping, not one name. checks.txt on a PR head here lists 26
#: checks across five runs; ci.yml produces five of them.
#:
#: A workflow may sit in NO_GATE only with a reason about the workflow itself.
REQUIRED_CHECKS = {
    "ci.yml": "CI Gate",
    # Entered when linked-issue.yml moved from `pull_request_target`
    # (blocked by default in public repositories since 2026-12-02, so
    # every run ended in startup_failure with zero jobs) to
    # `pull_request`, which is the first trigger this scan can see. The
    # policy decides whether a pull request names the issue it closes,
    # which is the kind of answer a merge should depend on, so it is
    # gated rather than excused. Listing it here does not enforce it:
    # this table is what a maintainer types into branch protection, and
    # master has no required status checks today
    # (embeddedos-org/eos#448). linked-issue.yml is now part of
    # pr-policy.yml, unchanged.
    "pr-policy.yml": "Linked Issue Gate",
}

NO_GATE = {
    "codeql.yml":
        "already reports a single stable name, `CodeQL`, which should be "
        "required directly rather than wrapped in a gate",
    # Was book-build.yml's entry; docs.yml also holds the Pages deploy and
    # the promo video, which never run on a pull request.
    "docs.yml":
        "builds documentation; a docs failure should not block a code merge",
}

# The org allows a fixed set of workflow files (governance/workflows.json in
# embeddedos-org/.github), so jobs that used to be separate pull-request
# workflows now live in ci.yml. `CI Gate` covered ci.yml's own jobs before the
# merge and still covers exactly those; these jobs stay outside it, each for
# the reason its workflow was outside it before.
_BUILD_YML = (
    "was build.yml: produces `Host Build & Tests` and the cross-compile legs "
    "under stable names that can be required directly; wrapping them adds a "
    "layer without adding coverage")
_SIMULATION_TEST_YML = (
    "was simulation-test.yml, which `CI Gate` never covered; its own "
    "`Simulation Gate` job aggregates the simulation jobs (and iterates "
    "toJSON(needs), see test_no_aggregating_gate_ignores_part_of_its_needs)")
OUTSIDE_THE_GATE = {
    "test-host": _BUILD_YML,
    "build-build-arm": _BUILD_YML,
    "lint": _BUILD_YML,
    "build-r5": _BUILD_YML,
    "simulate": _SIMULATION_TEST_YML,
    "cross-platform": _SIMULATION_TEST_YML,
    "sanity-gate": _SIMULATION_TEST_YML,
    "notify-dependents":
        "was cross-repo-dispatch.yml: runs on pushes to master only, so on a "
        "pull request it is skipped, and the gate fails on a skipped job",
    "workflow-guard":
        "the org's workflow-allowlist check; it reports under its own name "
        "and is skipped on pull_request_review runs, which is exactly the "
        "run that starts the gate after an approval -- inside the gate it "
        "would fail every approved pull request",
}

#: The CI/CD approval gate. On a pull request, every job in these files except
#: the review-stage ones waits for an approving review.
APPROVAL_JOB = "approval"
GATED_FILES = ("ci.yml", "codeql.yml", "docs.yml")
REVIEW_STAGE_JOBS = {"workflow-guard"}


def _load(path):
    return yaml.safe_load(path.read_text(encoding="utf-8"))


def _runs_on_pull_request(doc):
    # PyYAML parses a bare `on:` key as the boolean True.
    triggers = doc.get("on", doc.get(True, {}))
    if isinstance(triggers, (dict, list)):
        return "pull_request" in triggers
    return triggers == "pull_request"


def _pr_workflows():
    found = {}
    for path in sorted(WORKFLOWS_DIR.glob("*.yml")):
        doc = _load(path)
        if isinstance(doc, dict) and _runs_on_pull_request(doc):
            found[path.name] = doc
    assert found, f"no pull-request workflows found under {WORKFLOWS_DIR}"
    return found

# The name branch protection is pointed at. Changing it silently un-requires
# the check, so it is pinned here rather than merely read.
GATE_ID = "ci-gate"
GATE_NAME = "CI Gate"


@pytest.fixture(scope="module")
def workflow():
    assert WORKFLOW.is_file(), f"{WORKFLOW} does not exist"
    return yaml.safe_load(WORKFLOW.read_text(encoding="utf-8"))


@pytest.fixture(scope="module")
def jobs(workflow):
    return workflow["jobs"]


def _only_runs_on_tags(job):
    """Is this job gated to tag builds, and therefore skipped on every PR?"""
    condition = str(job.get("if", ""))
    return "refs/tags" in condition


def test_gate_job_exists(jobs):
    assert GATE_ID in jobs, (
        f"no {GATE_ID!r} job; branch protection has no single name to require"
    )


def test_gate_display_name_is_pinned(jobs):
    assert jobs[GATE_ID]["name"] == GATE_NAME, (
        "the gate's display name is what branch protection matches on; "
        "renaming it un-requires the check without failing anything"
    )


def test_gate_runs_even_when_an_earlier_job_fails(jobs):
    condition = str(jobs[GATE_ID].get("if", "")).strip()
    assert re.match(r"always\(\)(\s|$)", condition), (
        "the gate's `if:` must start with `always()`. Without it the gate is "
        "skipped when an earlier job fails, and a skipped required check never "
        "reports -- the pull request waits for a status that never arrives "
        "instead of showing a failure"
    )
    # always() is ANDed only with the approval gate and the events the
    # workflow's own jobs run on -- nothing that looks at a job result.
    assert not re.search(r"\b(success|failure|cancelled)\(\)|\.result\b", condition), (
        "the gate's `if:` must not depend on an earlier job's result"
    )


def test_gate_waits_for_approval(jobs):
    """On a pull request the gate runs only once CI/CD is approved; before
    that every job it needs is skipped, and always() would turn that into a
    red gate on every unreviewed pull request."""
    gate = jobs[GATE_ID]
    assert APPROVAL_JOB in gate.get("needs", [])
    assert "needs.approval.outputs.approved == 'true'" in str(gate.get("if", ""))


def test_gate_covers_every_job_that_runs_on_a_pull_request(jobs):
    expected = {
        name for name, job in jobs.items()
        if name != GATE_ID and not _only_runs_on_tags(job)
        and name not in OUTSIDE_THE_GATE
    }
    declared = set(jobs[GATE_ID].get("needs", []))

    missing = expected - declared
    assert not missing, (
        f"these jobs run on pull requests but the gate does not wait for them: "
        f"{sorted(missing)}. A job outside the gate is a job the required "
        f"check does not cover."
    )

    unknown = declared - set(jobs)
    assert not unknown, f"the gate needs jobs that do not exist: {sorted(unknown)}"


def test_jobs_left_out_of_the_gate_are_genuinely_tag_only(jobs):
    """Excluding a job from the gate must be justified, not just convenient."""
    declared = set(jobs[GATE_ID].get("needs", []))
    for name, job in jobs.items():
        if name == GATE_ID or name in declared or name in OUTSIDE_THE_GATE:
            continue
        assert _only_runs_on_tags(job), (
            f"job {name!r} is not in the gate and is not tag-only; either add "
            f"it to `needs`, give it an `if:` that explains why it cannot run "
            f"on a pull request, or list it in OUTSIDE_THE_GATE with the reason"
        )


def test_outside_the_gate_lists_only_real_jobs_outside_it(jobs):
    """A stale entry would excuse a job that no longer exists -- or one that
    has since joined the gate, which makes the reason false."""
    declared = set(jobs[GATE_ID].get("needs", []))
    assert not set(OUTSIDE_THE_GATE) - set(jobs), (
        f"OUTSIDE_THE_GATE names jobs ci.yml does not have: "
        f"{sorted(set(OUTSIDE_THE_GATE) - set(jobs))}")
    assert not set(OUTSIDE_THE_GATE) & declared, (
        f"these jobs are in the gate and also excused from it: "
        f"{sorted(set(OUTSIDE_THE_GATE) & declared)}")


# ---- the CI/CD approval gate ------------------------------------------------
#
# "Only Approved PR's should go for CICD": on a pull request, every CI/CD job
# waits for an approving review; only review-stage checks (pr-policy.yml and
# workflow-guard) run before it. A job reaches the gate either by needing
# `approval` and testing its output, or by needing another gated job.


def _needs(job):
    needs = job.get("needs", [])
    return [needs] if isinstance(needs, str) else list(needs)


def _gated(jobs, name, seen=()):
    job = jobs[name]
    cond = str(job.get("if", ""))
    if APPROVAL_JOB in _needs(job) and "needs.approval.outputs.approved == 'true'" in cond:
        return True
    # A job that tests always()/!cancelled() runs whatever its needs did, so
    # it must test the approval itself.
    if re.search(r"always\(\)|cancelled\(\)", cond):
        return False
    return any(n not in seen and _gated(jobs, n, seen + (name,)) for n in _needs(job))


@pytest.mark.parametrize("filename", GATED_FILES)
def test_every_ci_cd_job_waits_for_approval(filename):
    doc = _load(WORKFLOWS_DIR / filename)
    jobs = doc["jobs"]
    approval = jobs.get(APPROVAL_JOB)
    assert approval, f"{filename} has no {APPROVAL_JOB!r} job"
    assert approval.get("uses", "").startswith(
        "embeddedos-org/.github/.github/workflows/reusable-approval-gate.yml@")
    # A called workflow cannot exceed its caller's token; the gate reads reviews.
    assert approval.get("permissions") == {"contents": "read", "pull-requests": "read"}
    ungated = [name for name in jobs
               if name != APPROVAL_JOB and name not in REVIEW_STAGE_JOBS
               and not _gated(jobs, name)]
    assert not ungated, (
        f"{filename}: these jobs do not wait for an approving review on a pull "
        f"request: {ungated}")


@pytest.mark.parametrize("filename", GATED_FILES)
def test_an_approving_review_starts_the_gated_jobs(filename):
    on = _load(WORKFLOWS_DIR / filename)
    on = on.get("on", on.get(True))
    assert on.get("pull_request_review") == {"types": ["submitted"]}, (
        f"{filename}: without pull_request_review the approval itself starts "
        f"nothing, and an approved pull request waits for its next push")


def test_workflow_guard_runs_on_every_event():
    """The guard runs on every event, reviews included, and never waits for approval.

    An approving review cancels the in-progress pull_request run, so a guard
    that skipped review events would end up 'cancelled' instead of reporting.
    """
    jobs = _load(WORKFLOW)["jobs"]
    guard = jobs["workflow-guard"]
    assert guard["uses"].startswith(
        "embeddedos-org/.github/.github/workflows/reusable-workflow-guard.yml@")
    assert "if" not in guard
    assert "needs" not in guard


def test_every_pull_request_workflow_is_accounted_for():
    """A new workflow must be gated or explicitly excused, not silently added.

    `CI Gate` summarises ci.yml only. Requiring that one name -- which is what
    this PR's description asked a maintainer to do -- leaves every other
    workflow's checks unrequired, and the rot-guard above cannot see them
    either. This is the test that notices.
    """
    unaccounted = [
        name for name in _pr_workflows()
        if name not in REQUIRED_CHECKS and name not in NO_GATE
    ]
    assert not unaccounted, (
        f"these workflows produce pull-request checks but are neither gated "
        f"nor excused: {sorted(unaccounted)}. Add a gate job and list it in "
        f"REQUIRED_CHECKS, or add it to NO_GATE with the reason."
    )


def test_gated_workflows_really_have_their_gate():
    workflows = _pr_workflows()
    for filename, display in REQUIRED_CHECKS.items():
        assert filename in workflows, (
            f"{filename} is in REQUIRED_CHECKS but produces no pull-request "
            f"checks; the required set names a check that never reports"
        )
        jobs = workflows[filename]["jobs"]
        assert [j for j in jobs.values() if j.get("name") == display], (
            f"{filename} has no job displaying as {display!r}, so branch "
            f"protection would wait for a status that never arrives"
        )


def test_no_aggregating_gate_ignores_part_of_its_needs():
    """A gate that summarises N jobs must fail on any of them.

    `Simulation Gate` declared needs: [simulate, cross-platform] and tested
    only needs.simulate.result before printing "All simulation checks passed",
    so a red or skipped cross-platform leg -- three OS legs -- passed it. That
    is the same fail-open shape ci.yml's gate was written to remove, in a job
    whose name a maintainer would plausibly require.
    """
    offenders = []
    for filename, doc in _pr_workflows().items():
        for job_id, job in doc["jobs"].items():
            needs = job.get("needs")
            if not isinstance(needs, list) or len(needs) < 2:
                continue
            script = "\n".join(str(s.get("run", "")) for s in job.get("steps", []))
            if "needs" not in script:
                continue

            # Only jobs that *adjudicate*. A job that writes a step summary
            # and never claims a verdict -- docs.yml's `summary`, once
            # book-build.yml's -- is reporting, not gating, and holding it to
            # this rule would be noise. The tell is that it either fails the run or asserts that
            # everything passed.
            gates = "exit 1" in script or re.search(
                r"(all .*(check|test|job)s? .*(passed|succeeded))", script, re.I)
            if not gates:
                continue
            # A gate that names its dependencies one at a time can fall out of
            # step with `needs`; one that iterates toJSON(needs) cannot.
            iterates = "toJSON(needs)" in str(job.get("steps", ""))
            if iterates:
                continue
            # Printing a result is not testing it. Simulation Gate echoed
            # needs.cross-platform.result and then branched on
            # needs.simulate.result alone, so a check that merely greps for
            # the name would have passed it. Only a line that *compares* the
            # result counts.
            compared = set()
            for line in script.splitlines():
                if "!=" not in line and "==" not in line:
                    continue
                for n in needs:
                    if f"needs.{n}.result" in line:
                        compared.add(n)
            unchecked = [n for n in needs if n not in compared]
            if unchecked:
                offenders.append(
                    f"{filename}:{job_id} declares needs {needs} but never "
                    f"tests {unchecked}"
                )
    assert not offenders, (
        "an aggregating gate must fail on any non-success among its "
        "dependencies:\n  " + "\n  ".join(offenders)
    )


# ---- the rule itself, executed rather than pattern-matched -------------------
#
# This test used to grep the gate's `run:` text for `!= "success"` and
# `exit 1`. That is a string match on an implementation, not a check of
# behaviour: it passes for those tokens sitting in a comment or an unreachable
# branch, and fails for a correct rewrite that expresses the same rule
# differently. The rule now lives in .github/scripts/ci-gate-check.sh and is
# run here against real inputs, so the fork experiment that first demonstrated
# it does not have to be repeated by hand.

GATE_SCRIPT = Path(__file__).resolve().parents[2] / ".github" / "scripts" / "ci-gate-check.sh"


def _run_gate(payload):
    return subprocess.run(
        ["bash", str(GATE_SCRIPT)], input=payload,
        capture_output=True, text=True,
    ).returncode


def test_gate_script_exists():
    assert GATE_SCRIPT.is_file(), f"{GATE_SCRIPT} is missing"


@pytest.mark.parametrize("results,expected", [
    ({"a": {"result": "success"}}, 0),
    ({"a": {"result": "success"}, "b": {"result": "success"}}, 0),
    ({"a": {"result": "failure"}}, 1),
    ({"a": {"result": "skipped"}}, 1),
    ({"a": {"result": "cancelled"}}, 1),
    ({"a": {"result": "success"}, "b": {"result": "skipped"}}, 1),
])
def test_gate_script_accepts_only_all_success(results, expected):
    assert _run_gate(json.dumps(results)) == expected


@pytest.mark.parametrize("payload", ["", "null"])
def test_gate_script_refuses_an_empty_context(payload):
    """No results is not the same as no failures."""
    assert _run_gate(payload) == 1


def test_every_gate_invokes_the_shared_script():
    """One rule in one place, so the tests above cover every gate."""
    for workflow, display in REQUIRED_CHECKS.items():
        doc = yaml.safe_load((WORKFLOWS_DIR / workflow).read_text(encoding="utf-8"))
        job = next(j for j in doc["jobs"].values()
                   if j.get("name") == display)
        if not job.get("needs"):
            continue
        script = "\n".join(str(st.get("run", "")) for st in job.get("steps", []))
        assert "ci-gate-check.sh" in script, (
            f"{workflow}: {display!r} does not call "
            f".github/scripts/ci-gate-check.sh, so its behaviour is not "
            f"covered by the tests above."
        )
