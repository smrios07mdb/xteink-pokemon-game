"""Which pull requests the notes of an extras release list (scripts/extras/release_notes.py)."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts' / 'extras'))
from release_notes import release_notes  # noqa: E402

PULLS = [
    {'number': 7, 'title': 'fix: older', 'mergeCommit': {'oid': 'a'}},
    {'number': 9, 'title': 'feat: newest', 'mergeCommit': {'oid': 'c'}},
    {'number': 8, 'title': 'docs: middle', 'mergeCommit': {'oid': 'b'}},
    {'number': 6, 'title': 'no commit', 'mergeCommit': None},
]


class ReleaseNotesTest(unittest.TestCase):
    def test_lists_only_what_is_new_newest_first(self):
        self.assertEqual(
            release_notes(PULLS, {'b', 'c', 'unrelated'}, 'v2.1.0.1'),
            '## Merged since v2.1.0.1\n\n- feat: newest (#9)\n- docs: middle (#8)\n',
        )

    def test_first_release_and_empty_release(self):
        self.assertIn('- fix: older (#7)', release_notes(PULLS, {'a', 'b', 'c'}, ''))
        self.assertIn('first release', release_notes(PULLS, {'a'}, ''))
        self.assertIn('No pull requests.', release_notes(PULLS, set(), 'v2.1.0.1'))


if __name__ == '__main__':
    unittest.main()
