"""Release orchestration in disposable repos; never publish or access the game."""

import hashlib
from pathlib import Path
import shutil
import subprocess

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "release.ps1"
SHELL = shutil.which("pwsh") or shutil.which("powershell")
pytestmark = pytest.mark.skipif(not SHELL, reason="needs PowerShell")
# Only catches a hang: PowerShell start-up and the Git calls are slow on a busy machine.
TIMEOUT = 300


def git(root, *args):
    return subprocess.run(["git", "-C", str(root), *args], check=True, capture_output=True, text=True).stdout.strip()


@pytest.fixture
def repo(tmp_path):
    root = tmp_path / "release fixture"
    (root / "scripts").mkdir(parents=True)
    shutil.copyfile(SCRIPT, root / "scripts/release.ps1")
    shutil.copyfile(SCRIPT.with_name("common.ps1"), root / "scripts/common.ps1")
    (root / "docs/release").mkdir(parents=True)
    (root / "docs/release/CHANGELOG.md").write_text(
        "# Changes\n\n## 1.0.0\n\nFirst release: café.\n### Fixes\n- A fix.\n\n## 0.9.0\nOld.\n", encoding="utf-8"
    )
    (root / ".gitignore").write_text("bin/\ndist/\n")
    (root / "build.ps1").write_text(
        "New-Item -ItemType Directory -Force bin/Release | Out-Null\n"
        "[IO.File]::WriteAllText((Join-Path $PWD 'bin/Release/dinput8.dll'), 'test DLL')\n"
        "$global:LASTEXITCODE = 0\n"
    )
    (root / "scripts/package.ps1").write_text(
        "New-Item -ItemType Directory -Force dist | Out-Null\n"
        "$hash = (git rev-parse --short HEAD).Trim()\n"
        "Compress-Archive bin/Release/dinput8.dll ('dist/rsxr-' + $hash + '.zip') -Force\n"
        "Compress-Archive bin/Release/dinput8.dll ('dist/rsxr-' + $hash + '-symbols.zip') -Force\n"
        "$global:LASTEXITCODE = 0\n"
    )
    # Substitute the expensive Python gates only; Git, notes, hashes and packaging are real.
    (root / "runner.ps1").write_text(
        "$ErrorActionPreference = 'Stop'\n"
        "function uv { if ($env:RSXR_TEST_GATE_FAIL) { $global:LASTEXITCODE = 9 } "
        "else { $global:LASTEXITCODE = 0 } }\n"
        "& ./scripts/release.ps1 @args\n"
    )
    git(root, "init")
    git(root, "add", ".")
    git(root, "-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-m", "fixture")
    return root


def run(root, *args, env=None):
    return subprocess.run(
        [SHELL, "-NoProfile", "-File", "runner.ps1", "-Version", "1.0.0", *args],
        cwd=root,
        capture_output=True,
        text=True,
        env=env,
        timeout=TIMEOUT,
    )


@pytest.mark.parametrize("args", [(), ("-DryRun",)])
def test_dry_run_prepares_artifacts_without_creating_tag(repo, args):
    result = run(repo, *args)
    assert result.returncode == 0, result.stdout + result.stderr
    assert git(repo, "tag") == ""
    assert "git tag" in result.stdout and "gh release create" in result.stdout
    notes = repo / "dist/release-notes-1.0.0.md"
    assert notes.read_text(encoding="utf-8-sig").strip() == "First release: café.\n### Fixes\n- A fix."
    for line in (repo / "dist/SHA256SUMS.txt").read_text().splitlines():
        digest, name = line.split("  ")
        target = repo / name if name.startswith("bin/") else repo / "dist" / name
        assert hashlib.sha256(target.read_bytes()).hexdigest() == digest.lower()
    sums = (repo / "dist/SHA256SUMS.txt").read_text().splitlines()
    assert [line.split("  ")[1] for line in sums] == [
        "rsxr-1.0.0.zip",
        "rsxr-1.0.0-symbols.zip",
        "bin/Release/dinput8.dll",
    ]
    # The release assets are named after the version, not after the commit the package script used.
    assert sorted(p.name for p in repo.glob("dist/*.zip")) == ["rsxr-1.0.0-symbols.zip", "rsxr-1.0.0.zip"]
    assert "rsxr-1.0.0-symbols.zip" in result.stdout
    assert "rsxr-1.0.0.zip" in result.stdout and "RS Extended Range 1.0.0" in result.stdout


def test_release_notes_have_absolute_links_and_no_wrapped_lines(repo):
    """The release page has no folder for relative links and shows every line break."""
    (repo / "docs/release/CHANGELOG.md").write_text(
        "# Changes\n\n## 1.0.0 - 2026-12-22\n\nOne text\nover two lines.\n\n### Added\n\n"
        "- **First:** see [the\n  format](NATIVE-FORMAT.md#shared), [guide](../DEVELOPMENT.md)\n  and [readme](../../README.md).\n"
        "- Second, [here](#100), [site](https://example.com/a).\n    1. Nested\n       item with `[a](b.md)`.\n\n"
        "```ini\n[neck]\nkey=1 ; [a](b.md)\n```\n\n| a | b |\n|---|---|\n| 1 | [c](INSTALL.md) |\n\n## 0.9.0\nOld.\n",
        encoding="utf-8",
    )
    git(repo, "add", ".")
    git(repo, "-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-m", "notes")
    result = run(repo, "-DryRun")
    assert result.returncode == 0, result.stdout + result.stderr
    base = "https://github.com/SomeeName/rs-extended-range/blob/v1.0.0/"
    assert (repo / "dist/release-notes-1.0.0.md").read_text(encoding="utf-8") == (
        "One text over two lines.\n\n### Added\n\n"
        f"- **First:** see [the format]({base}docs/release/NATIVE-FORMAT.md#shared), [guide]({base}docs/DEVELOPMENT.md) "
        f"and [readme]({base}README.md).\n"
        f"- Second, [here]({base}docs/release/CHANGELOG.md#100), [site](https://example.com/a).\n"
        "    1. Nested item with `[a](b.md)`.\n\n"
        "```ini\n[neck]\nkey=1 ; [a](b.md)\n```\n\n"
        f"| a | b |\n|---|---|\n| 1 | [c]({base}docs/release/INSTALL.md) |\n"
    )


@pytest.mark.parametrize("reason", ["dirty", "tag", "notes", "gate"])
def test_preflight_and_gate_failures_do_not_prepare_release(repo, reason, monkeypatch):
    if reason == "dirty":
        (repo / "untracked.txt").write_text("dirty")
    elif reason == "tag":
        git(repo, "tag", "v1.0.0")
    elif reason == "notes":
        (repo / "docs/release/CHANGELOG.md").write_text("## 1.0.1\nWrong version.\n")
        git(repo, "add", ".")
        git(repo, "-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-m", "other notes")
    else:
        monkeypatch.setenv("RSXR_TEST_GATE_FAIL", "1")
    result = run(repo, "-DryRun")
    assert result.returncode != 0
    message = {
        "dirty": "Working tree must be clean",
        "tag": "already exists",
        "notes": "changelog section",
        "gate": "uv failed",
    }[reason]
    assert message in result.stdout + result.stderr
    assert not (repo / "dist/SHA256SUMS.txt").exists()
    assert not list(repo.glob("dist/*.zip"))


def test_publish_and_dry_run_cannot_be_combined(repo):
    result = run(repo, "-DryRun", "-Publish")
    assert result.returncode != 0
    assert git(repo, "tag") == ""
    assert not (repo / "dist").exists()


@pytest.mark.parametrize("tagged", ["none", "head"])
def test_ci_mode_accepts_tag_at_head_and_skips_sitecheck(repo, tagged):
    if tagged == "head":
        git(repo, "tag", "v1.0.0")
    result = run(repo, "-CI")
    assert result.returncode == 0, result.stdout + result.stderr
    assert "sitecheck.py skipped" in result.stdout
    assert sorted(p.name for p in repo.glob("dist/*.zip")) == ["rsxr-1.0.0-symbols.zip", "rsxr-1.0.0.zip"]
    assert (repo / "dist/release-notes-1.0.0.md").exists()


def test_ci_mode_rejects_tag_at_another_commit(repo):
    git(repo, "tag", "v1.0.0")
    (repo / "README.md").write_text("later\n")
    git(repo, "add", ".")
    git(repo, "-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-m", "later")
    result = run(repo, "-CI")
    assert result.returncode != 0
    assert "not at" in result.stdout + result.stderr
    assert not list(repo.glob("dist/*.zip"))


def test_ci_mode_and_publish_cannot_be_combined(repo):
    result = run(repo, "-CI", "-Publish")
    assert result.returncode != 0
    assert not (repo / "dist").exists()
