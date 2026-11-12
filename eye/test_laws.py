import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

EYE = Path(__file__).with_name("eye.py")
FIXTURES = Path(__file__).with_name("fixtures")
OPPOSITE = {"brighter": "darker", "darker": "brighter", "warmer": "cooler", "cooler": "warmer", "revealed": "covered", "covered": "revealed", "moved": "moved", "hue": "hue"}


def changes(a: Path, b: Path) -> set[tuple[str, str, str]]:
    with tempfile.TemporaryDirectory() as out:
        subprocess.run([sys.executable, "-I", str(EYE), "diff", "--out", out, str(a), str(b)], check=True, capture_output=True)
        report = json.loads((Path(out) / "report.json").read_text(encoding="utf-8"))
    return {(change["who"], change["in"], change["how"]) for change in report["changes"]}


class DiffLaws(unittest.TestCase):
    def test_a_frame_against_itself_reads_no_change(self) -> None:
        for case in sorted(FIXTURES.iterdir()):
            with self.subTest(case=case.name):
                self.assertEqual(changes(case / "A", case / "A"), set())

    def test_the_diff_backwards_reads_every_change_the_other_way(self) -> None:
        for case in sorted(FIXTURES.iterdir()):
            with self.subTest(case=case.name):
                forward = changes(case / "A", case / "B")
                backward = changes(case / "B", case / "A")
                self.assertTrue(forward)
                self.assertEqual({(who, buffer, OPPOSITE[how]) for who, buffer, how in forward}, backward)


if __name__ == "__main__":
    unittest.main()
