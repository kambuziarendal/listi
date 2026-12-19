#!/usr/bin/env python3
"""Check tracked Markdown destinations and the current public package link, offline."""

import csv
import hashlib
import argparse
import os
from pathlib import Path
import posixpath
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.parse import unquote, urlsplit


# Inline links (including images), and named reference destinations. Angle
# brackets allow spaces; bare destinations may contain balanced parentheses.
DESTINATION = r'(?:<([^>\n]+)>|((?:[^()<>\s]|\([^()\s]*\))+))'
LINK = re.compile(r'\]\(\s*' + DESTINATION + r'(?:\s+(?:"[^"]*"|\'[^\']*\'|\([^()]*\)))?\s*\)')
DEFINITION = re.compile(r'^ {0,3}\[[^\]]+\]:\s*' + DESTINATION, re.MULTILINE)
FENCE = re.compile(r'^ {0,3}(`{3,}|~{3,})')
HEADING = re.compile(r'^ {0,3}#{1,6}[ \t]+(.+?)(?:[ \t]+#+)?[ \t]*$')
EXPLICIT_ANCHOR = re.compile(r'<a\b[^>]*?\b(?:id|name)\s*=\s*["\']([^"\']+)["\']', re.I)


def markdown(source):
    """Keep source line positions but exclude fenced code and comments."""
    lines = []
    fence = ''
    for line in source.splitlines():
        marker = FENCE.match(line)
        if fence:
            if marker and marker[1].startswith(fence) and not line[marker.end():].strip():
                fence = ''
            lines.append('')
        elif marker:
            fence = marker[1]
            lines.append('')
        else:
            lines.append(line)
    return re.sub(r'<!--.*?-->', lambda m: '\n' * m[0].count('\n'), '\n'.join(lines), flags=re.S)


def anchors(text):
    result = set()
    for line in text.splitlines():
        heading = HEADING.match(line)
        if not heading:
            continue
        title = re.sub(r'\[([^]]+)\]\([^)]+\)', r'\1', heading[1])
        title = re.sub(r'<[^>]+>', '', title)
        base = re.sub(r'[^\w -]', '', title.lower()).replace(' ', '-')
        name = base
        index = 0
        while name in result:
            index += 1
            name = f'{base}-{index}'
        result.add(name)
    return result.union(EXPLICIT_ANCHOR.findall(text))


def destinations(text):
    text = re.sub(r'(?<!`)(`+)(?!`).*?(?<!`)\1(?!`)', lambda m: ' ' * len(m[0]), text)
    return [m[1] or m[2] for pattern in (LINK, DEFINITION) for m in pattern.finditer(text)]


def check_links(root, tracked, documents):
    contents = {name: markdown((root / name).read_text(encoding='utf-8')) for name in documents}
    targets = {name: anchors(text) for name, text in contents.items()}
    errors = []
    for name, text in contents.items():
        for url in destinations(text):
            parts = urlsplit(url)
            if parts.scheme or parts.netloc:
                continue
            target = name
            if parts.path:
                target = posixpath.normpath(posixpath.join(posixpath.dirname(name), unquote(parts.path)))
            if target not in tracked or not (root / target).exists():
                errors.append(f'{name}: missing target {url}')
            elif target in targets and parts.fragment and unquote(parts.fragment) not in targets[target]:
                errors.append(f'{name}: missing anchor {url}')
    return errors


def check_version(root):
    make = re.search(r'^VERSION\s*:?=\s*(\S+)\s*$', (root / 'Makefile').read_text(), re.M)
    info = (root / 'PackageInfo').read_text()
    version = re.search(r'^version\s+(\S+)\s*$', info, re.M)
    arch = re.search(r'^architecture\s+(\S+)\s*$', info, re.M)
    if not (make and version and arch and re.fullmatch(re.escape(make[1]) + r'-[1-9]\d*', version[1])):
        return ['PackageInfo version/architecture or Makefile VERSION is missing or inconsistent']
    # Test packages have their own revision; the download link still names the published build.
    published = re.search(r'^PUBLIC_PACKAGE_VERSION\s*:?=\s*(\S+)\s*$', (root / 'Makefile').read_text(), re.M)
    if published and not re.fullmatch(r'\d+(?:\.\d+){1,2}-[1-9]\d*', published[1]):
        return ['Invalid public package version in Makefile']
    public_version = published[1] if published else version[1]
    expected = (f'https://github.com/kambuziarendal/listi/releases/download/v{public_version}/'
                f'Listi-{public_version}-{arch[1]}.hpkg')
    urls = [u for u in destinations(markdown((root / 'README.md').read_text()))
            if urlsplit(u).path.endswith('.hpkg')]
    if not urls or any(u != expected for u in urls):
        return [f'README.md: expected the current HPKG link {expected}']
    return []


def receipt_identity(path):
    fields = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        cells = [cell.strip() for cell in line.strip().split('|')]
        if len(cells) != 4 or cells[0] or cells[-1]:
            continue
        label, value = cells[1:3]
        if label in ('Installed package SHA-256', 'Build source'):
            if label in fields:
                return None
            fields[label] = value
    digest = re.fullmatch(r'`([0-9a-f]{64})`', fields.get('Installed package SHA-256', ''))
    source = re.fullmatch(r'\[[^]]+\]\(https://github\.com/kambuziarendal/listi/tree/([0-9a-f]{40})\)(?:; .*)?',
                          fields.get('Build source', ''))
    return (digest[1], source[1]) if digest and source else None


def distributed_test_errors(root, tracked):
    ledger = 'docs/feature-evidence.tsv'
    if ledger not in tracked:
        return []
    errors = []
    digests = {}
    identities = {}
    with (root / ledger).open(encoding='utf-8', newline='') as stream:
        for row in csv.DictReader(stream, delimiter='\t'):
            artifact = row.get('artifact') or ''
            receipt = row.get('receipt') or ''
            if row['status'] != 'distributed-test' and not (artifact or receipt):
                continue
            if (row['status'] != 'distributed-test' or not row['feature'] or not row['user_path']
                    or row['public_hpkg_sha256'] or not re.fullmatch(r'[0-9a-f]{40}', row['source_revision'] or '')
                    or not re.fullmatch(r'testing/packages/[^/]+\.hpkg', artifact)
                    or not re.fullmatch(r'testing/evidence/[^/]+\.md', receipt)
                    or any(p not in tracked or not (root / p).is_file() for p in (artifact, receipt))):
                errors.append(f'{ledger}: incomplete distributed-test record for {row["feature"]}')
                continue
            if artifact not in digests:
                digests[artifact] = hashlib.sha256((root / artifact).read_bytes()).hexdigest()
            if digests[artifact] != row['tested_hpkg_sha256']:
                errors.append(f'{ledger}: {row["feature"]}: tested digest does not match {artifact}')
            if receipt not in identities:
                identities[receipt] = receipt_identity(root / receipt)
            if identities[receipt] != (row['tested_hpkg_sha256'], row['source_revision']):
                errors.append(f'{ledger}: {row["feature"]}: package digest or source does not match {receipt}')
    return errors


def release_claim_errors(root, tracked):
    page = 'docs/feature-status.md'
    ledger = 'docs/feature-evidence.tsv'
    if page not in tracked:
        return []
    claims = set()
    in_table = False
    for line in markdown((root / page).read_text(encoding='utf-8')).splitlines():
        if '|' not in line:
            in_table = False
            continue
        cells = [value.strip() for value in line.strip().strip('|').split('|')]
        if cells == ['Feature', 'Status']:
            in_table = True
        elif in_table and len(cells) == 2 and cells[1].casefold() == 'released':
            claims.add(cells[0])
    if claims and ledger in tracked and (root / ledger).is_file():
        with (root / ledger).open(encoding='utf-8', newline='') as stream:
            for entry in csv.DictReader(stream, delimiter='\t'):
                tested = (entry.get('tested_hpkg_sha256') or '').lower()
                public = (entry.get('public_hpkg_sha256') or '').lower()
                if (entry.get('status') == 'released' and tested == public
                        and re.fullmatch('[0-9a-f]{64}', tested)
                        and all((entry.get(key) or '').strip() for key in ('source_revision', 'user_path'))):
                    claims.discard(entry.get('feature'))
    return [f'{page}: unsupported release claim for {feature}' for feature in sorted(claims)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    args = parser.parse_args()
    root = args.root.resolve()
    raw = subprocess.check_output(['git', '-C', root, 'ls-files', '-z'])
    files = {os.fsdecode(name) for name in raw.split(b'\0') if name}
    documents = sorted(f for f in files if f.endswith('.md')
                       and not f.startswith(('src/vendor/', 'tests/fixtures/')))
    tracked = files.union(str(p) for f in files for p in Path(f).parents)
    errors = check_links(root, tracked, documents) + check_version(root)
    errors.extend(release_claim_errors(root, files))
    errors.extend(distributed_test_errors(root, files))
    if not errors:
        # The source can have a valid link to a file that packaging forgot.
        # Use the same staging step as the real HPKG; no Haiku tools required.
        with TemporaryDirectory() as directory:
            stage = Path(directory)
            subprocess.run(['sh', 'packaging/stage-docs.sh', stage], cwd=root, check=True)
            packaged = [f for f in documents if '/' not in f or f.startswith('docs/')]
            errors += check_links(stage, tracked, packaged)
            info = (root / 'PackageInfo').read_text()
            # The quick start installs the distributed test, not an unreleased source build.
            arch = re.search(r'^architecture\s+(\S+)', info, re.M)[1]
            test_page = (root / 'testing/README.md').read_text()
            advertised = re.findall(r'`pkgman install \./(Listi-\d+(?:\.\d+){1,2}-[1-9]\d*-' +
                                    re.escape(arch) + r'\.hpkg)`', test_page)
            if (len(advertised) != 1 or 'testing/packages/' + advertised[0] not in files
                    or '/testing/packages/' + advertised[0] + ')' not in test_page):
                errors.append('Expected one tracked test package in testing/README.md')
                advertised = ['invalid']
            expected = f'pkgman install ./{advertised[0]}'
            commands = re.findall(r'`(pkgman install \./Listi-[^`]+\.hpkg)`',
                                  (stage / 'README.md').read_text())
            if commands != [expected]:
                errors.append(f'Packaged README.md: expected the install command {expected}')
            requires = re.search(r'^requires\s*\{([^}]*)\}', info, re.M)
            if not requires or 'lib:libarchive >= 13' not in map(str.strip, requires[1].splitlines()):
                errors.append('PackageInfo: requires must declare lib:libarchive >= 13')
    for error in errors:
        print(error, file=sys.stderr)
    if not errors:
        print(f'PASS: {len(documents)} tracked Markdown files, offline package links and public HPKG version')
    return int(bool(errors))


if __name__ == '__main__':
    sys.exit(main())
