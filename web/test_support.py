"""Disposable workspaces usable by both the test runner and confined engine children."""
from __future__ import annotations

import shutil
import tempfile
import uuid
from contextlib import contextmanager
from pathlib import Path

BUILD = Path(__file__).resolve().parent.parent / "build"


def make_test_workspace(prefix: str = "histh-workspace-", parent: Path | None = None) -> Path:
    """Create a fresh directory using regular mkdir, not tempfile's private-mode DACL.

    On Windows tempfile.mkdtemp applies mode 0700 as a restrictive DACL. Under a
    confined test runner the child engine cannot traverse that DACL. A regular
    mkdir under the build directory inherits the accessible workspace ACL.
    """
    root = Path(parent) if parent is not None else BUILD
    root.mkdir(parents=True, exist_ok=True)
    workspace = root / (prefix + uuid.uuid4().hex[:12])
    workspace.mkdir()
    return workspace


@contextmanager
def test_workspace(prefix: str = "histh-workspace-", parent: Path | None = None):
    workspace = make_test_workspace(prefix, parent)
    try:
        yield workspace
    finally:
        shutil.rmtree(workspace, ignore_errors=True)
