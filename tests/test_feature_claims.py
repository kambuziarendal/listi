"""Verify that package evidence supports each public release claim."""
from pathlib import Path
import runpy
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
DOCS = runpy.run_path(str(ROOT / 'ci/check-docs.py'))
PAGE = 'docs/feature-status.md'
REGISTER = 'docs/feature-evidence.tsv'


class CandidateClaims(unittest.TestCase):
    def test_relabeling_a_candidate_does_not_publish_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            (tree / 'docs').mkdir()
            (tree / REGISTER).write_bytes((ROOT / REGISTER).read_bytes())
            text = (ROOT / PAGE).read_text()
            checked = set()
            for row in text.splitlines():
                if '| candidate-tested |' not in row:
                    continue
                feature = row.split('|')[1].strip()
                checked.add(feature)
                (tree / PAGE).write_text(text.replace(row, row.replace('candidate-tested', 'released')))
                self.assertEqual(DOCS['release_claim_errors'](tree, {PAGE, REGISTER}),
                                 [f'{PAGE}: unsupported release claim for {feature}'])
            self.assertEqual(checked, {'recently-modified', 'find-file-by-name', 'linked-panels',
                                       'archive-folder-coverage', 'find-similar-delivery'})

    def test_release_needs_the_same_distributed_and_tested_package(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            (tree / 'docs').mkdir()
            (tree / PAGE).write_text('| Feature | Status |\n|---|---|\n| navigation | released |\n')
            header = (ROOT / REGISTER).read_text().splitlines()[0]
            for public, supported in [('a' * 64, True), ('b' * 64, False), ('', False)]:
                with self.subTest(public=public):
                    entry = ['navigation', 'released', 'ef301f0', 'a' * 64, public, 'Open folder']
                    (tree / REGISTER).write_text(header + '\n' + '\t'.join(entry) + '\n')
                    self.assertEqual(not DOCS['release_claim_errors'](tree, {PAGE, REGISTER}), supported)
