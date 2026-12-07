"""Check manifest integrity and local links in the integration package."""
import hashlib
import json
from pathlib import Path
import re
import sys
from urllib.parse import unquote


def main():
    root = Path(__file__).resolve().parent
    manifest = json.loads((root / 'manifest.json').read_text())
    errors = []
    for case in manifest['cases']:
        for name, digest in (('file', 'sha256'), ('expected', 'expected_sha256')):
            path = root / case[name]
            content = path.read_bytes() if path.is_file() else b''
            if name == 'expected':
                content = content.replace(b'\r\n', b'\n')
            if not path.is_file() or hashlib.sha256(content).hexdigest() != case[digest]:
                errors.append(f'{case["id"]}: invalid {name} digest')
    documents = list(root.glob('*.md')) + [root.parent.parent / 'firmware/BDQ_CAN_Payload_Contract.md']
    for document in documents:
        for link in re.findall(r'\]\(([^)]+)\)', document.read_text(encoding='utf-8')):
            if '://' in link or link.startswith('mailto:'):
                continue
            target, _, fragment = unquote(link).partition('#')
            path = (document.parent / target).resolve() if target else document
            if not path.exists():
                errors.append(f'{document.name}: missing {link}')
            elif fragment and path.suffix.lower() in ('.md', '.mdx'):
                headings = re.findall(r'^#+\s+(.+)$', path.read_text(encoding='utf-8'), re.MULTILINE)
                anchors = [re.sub(r'[^\w\- ]', '', heading.strip().lower()).replace(' ', '-') for heading in headings]
                if fragment not in anchors:
                    errors.append(f'{document.name}: missing anchor {link}')
    for error in errors:
        print(error)
    print(f'{len(manifest["cases"])} fixture pairs; {len(documents)} documents checked; {len(errors)} errors')
    return bool(errors)


if __name__ == '__main__':
    sys.exit(main())
