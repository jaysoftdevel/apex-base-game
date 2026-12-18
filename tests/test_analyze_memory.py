from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import analyze_memory as analyzer


class MemoryTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.file = self.root / "ApexRelay-FPS-1" / "memory.csv"
        self.file.parent.mkdir()
        self.header = "time_ms,process_rss_mib,process_peak_rss_mib,ram_used_mib,ram_total_mib,process_private_commit_mib\n"

    def test_interrupted(self):
        self.file.write_text(self.header + "0,12,22,400,500,\n500,16,22,420,500,\n1000,1,1,1,1,1")
        self.assertEqual(analyzer.resolve(self.root), self.file)
        rows, skipped = analyzer.load(self.file)
        self.assertEqual(skipped, 1)
        self.assertEqual(rows[1]["ram_available_mib"], 80)
        report = "\n".join(analyzer.report(rows, skipped))
        self.assertIn("+4.0", report)
        self.assertNotIn("Private commit", report)
        self.assertIn("22.0 MiB", report)

    def test_nan_and_duplicate(self):
        self.file.write_text(self.header + "0,10,10,1,2,12\n0,99,99,1,2,99\n500,nan,,1,2,13\n")
        rows, skipped = analyzer.load(self.file)
        self.assertEqual(skipped, 1)
        self.assertIsNone(rows[1]["process_rss_mib"])
        self.assertIn("+1.0", "\n".join(analyzer.report(rows, skipped)))

    def test_ambiguous_and_empty(self):
        self.file.write_text(self.header)
        other = self.root / "ApexRelay-FPS-2"
        other.mkdir()
        (other / "memory.csv").touch()
        with self.assertRaises(ValueError):
            analyzer.resolve(self.root)
        with self.assertRaises(ValueError):
            analyzer.load(self.file)


if __name__ == "__main__":
    unittest.main()
