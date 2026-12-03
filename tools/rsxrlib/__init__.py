"""Modules shared by the tools in tools/. They are not run on their own.

Every command-line tool stays at tools/<name>.py. Running one as `uv run python tools/<name>.py` puts tools/ first on
sys.path, and tools/tests/conftest.py does the same for the tests, so `from rsxrlib import sitetable` works from both.
"""
