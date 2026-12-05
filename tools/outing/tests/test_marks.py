import tempfile
import unittest
from pathlib import Path

from outinglib import marks


class MarksTest(unittest.TestCase):
    def setUp(self):
        self._d = tempfile.TemporaryDirectory()
        self.addCleanup(self._d.cleanup)
        self.path = Path(self._d.name) / "marks.jsonl"

    def test_add_and_find(self):
        marks.add(self.path, "breaker on", 10)
        marks.add(self.path, "garmin on", 20)
        loaded = marks.load(self.path)
        self.assertEqual(marks.find(loaded, "last")["text"], "garmin on")
        self.assertEqual(marks.find(loaded, "BREAKER")["t"], 10)

    def test_find_missing(self):
        marks.add(self.path, "breaker on", 10)
        marks.add(self.path, "garmin on", 20)
        with self.assertRaises(LookupError) as cm:
            marks.find(marks.load(self.path), "cruise")
        self.assertIn("garmin on", str(cm.exception))

    def test_load_skips_bad_lines(self):
        self.path.write_text(
            '{"t": 1, "text": "ok"}\n{"t": 2, "te\n[1]\n{"t": 3}\n'
            '{"text": "x"}\n{"t": "a", "text": "x"}\n'
            '{"t": 4, "text": "also ok"}\n', encoding="utf-8")
        self.assertEqual([m["text"] for m in marks.load(self.path)],
                         ["ok", "also ok"])


if __name__ == "__main__":
    unittest.main()
