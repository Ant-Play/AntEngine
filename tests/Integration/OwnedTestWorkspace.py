"""A project-local test directory that can contain staged Windows executables."""
from contextlib import contextmanager
from pathlib import Path
import shutil
import time
import uuid


@contextmanager
def test_workspace(parent, prefix):
    root = Path(parent).resolve(strict=True)
    work = root / (prefix + uuid.uuid4().hex)
    work.mkdir()
    try:
        yield work
    finally:
        deadline = time.monotonic() + 4.0
        while True:
            if work.parent != root or work.resolve(strict=True) != work:
                raise RuntimeError(f"Test directory identity changed: {work}")
            try:
                shutil.rmtree(work)
                break
            except PermissionError as error:
                # The child has exited; Windows can briefly retain an executable image handle.
                if getattr(error, "winerror", None) not in (5, 32, 33) or time.monotonic() >= deadline:
                    raise
                time.sleep(.15)
