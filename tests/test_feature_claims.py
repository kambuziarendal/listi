"""Verify that package evidence supports each public release claim."""
from pathlib import Path
import hashlib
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

    def test_distributed_test_binds_bytes_and_source_to_receipt(self):
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            tracked = {REGISTER}
            (tree / 'docs').mkdir()
            rows = []
            for key in ('a', 'b'):
                artifact = f'testing/packages/{key}.hpkg'
                receipt = f'testing/evidence/{key}.md'
                for path in (artifact, receipt):
                    (tree / path).parent.mkdir(parents=True, exist_ok=True)
                    tracked.add(path)
                data = key.encode()
                digest = hashlib.sha256(data).hexdigest()
                source = key * 40
                (tree / artifact).write_bytes(data)
                (tree / receipt).write_text(
                    f'| Installed package SHA-256 | `{digest}` |\n'
                    f'| Build source | [commit](https://github.com/kambuziarendal/listi/tree/{source}) |\n')
                rows.append([key, 'distributed-test', source, digest, '', 'Opened file', artifact, receipt])

            header = (ROOT / REGISTER).read_text().splitlines()[0]
            check = DOCS['distributed_test_errors']

            def errors(row):
                (tree / REGISTER).write_text(header + '\n' + '\t'.join(row) + '\n')
                return check(tree, tracked)

            first, second = rows
            self.assertEqual(errors(first), [])
            self.assertEqual(errors(second), [])
            for field in (2, 7):  # Wrong source commit or other valid receipt; HPKG stays correct.
                changed = first.copy()
                changed[field] = second[field]
                self.assertIn('does not match testing/evidence/', errors(changed)[0])
            changed[2] = second[2]  # Source now matches the wrong receipt, but not its digest.
            self.assertTrue(errors(changed))
            self.assertEqual(errors(first), [])
            self.assertTrue(check(tree, tracked - {first[7]}))
            (tree / first[6]).write_bytes(b'different')
            self.assertIn('tested digest does not match', errors(first)[0])
            # The original six-column private ledger needs no downloadable files.
            private = (ROOT / REGISTER).read_text().splitlines()[1]
            (tree / REGISTER).write_text('\t'.join(header.split('\t')[:6]) + '\n' + private)
            self.assertEqual(check(tree, {REGISTER}), [])
