"""Exercise the failure cases of the offline documentation gate."""
from pathlib import Path
import runpy
import tempfile
import unittest

checks = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'ci/check-docs.py'))


class DocumentationChecks(unittest.TestCase):
    def test_links_images_and_fragments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            page = 'Media guide.md'
            (root / page).write_text('# Albums\n## Albums\n<a id="previous-guide"></a>\n')
            (root / 'image.png').touch()
            index = root / 'README.md'
            index.write_text(
                '[albums](Media%20guide.md#albums-1)\n'
                '[old reference](<Media guide.md#previous-guide>)\n'
                '[cover]: image.png\n'
                '`[not a link](example)`\n'
                '~~~text\n[sample](not-checked)\n~~~\n'
            )
            tracked = {index.name, page, 'image.png'}
            docs = [index.name, page]
            self.assertEqual(checks['check_links'](root, tracked, docs), [])
            with index.open('a') as file:
                file.write('![missing](other.png)\n[typo](Media%20guide.md#album-1)\n')
            self.assertEqual(checks['check_links'](root, tracked, docs), [
                'README.md: missing target other.png',
                'README.md: missing anchor Media%20guide.md#album-1',
            ])
            (root / 'image.png').unlink()
            self.assertIn('README.md: missing target image.png', checks['check_links'](root, tracked, docs))

    def test_all_current_package_links_match_packageinfo_and_make(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            makefile = root / 'Makefile'
            makefile.write_text('VERSION := 1.0\n')
            (root / 'PackageInfo').write_text('version 1.0-2\narchitecture x86_64\n')
            readme = root / 'README.md'
            download = 'https://github.com/kambuziarendal/listi/releases/download/v1.0-2/Listi-1.0-2-x86_64.hpkg'
            readme.write_text(f'[Download]({download})')
            self.assertEqual(checks['check_version'](root), [])
            readme.write_text(f'[Download]({download}) and [another]({download.replace("v1.0-2", "v1.0-1")})')
            self.assertTrue(checks['check_version'](root))
            makefile.write_text('VERSION := 1.1\n')
            self.assertIn('Makefile', checks['check_version'](root)[0])


if __name__ == '__main__':
    unittest.main()
