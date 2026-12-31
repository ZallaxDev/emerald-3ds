"""The native builder requires Python 3.12; the browser entry point is separate."""

import contextlib
import io
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from emerald3ds_builder import __main__ as desktop


class PythonMinimumTests(unittest.TestCase):
    def test_desktop_rejects_older_interpreter_before_loading_gui(self):
        stderr = io.StringIO()
        with patch.object(sys, "version_info", (3, 11, 9)), contextlib.redirect_stderr(stderr):
            self.assertEqual(desktop.main(), 2)
        self.assertIn("Python 3.12 or newer", stderr.getvalue())

    def test_desktop_allows_minimum_interpreter(self):
        with (
            patch.object(sys, "version_info", (3, 12, 0)),
            patch.object(sys, "argv", ["builder", "--run-script", "generator.py"]),
            patch.object(desktop, "run_script", return_value=0) as run_script,
        ):
            self.assertEqual(desktop.main(), 0)
        run_script.assert_called_once_with(["generator.py"])


if __name__ == "__main__":
    unittest.main()
