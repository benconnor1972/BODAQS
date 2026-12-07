"""Run an external reader against literal expectations; no BODAQS imports."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys


def differences(expected, actual, location='$'):
    """Objects are subsets; arrays have exact length and order."""
    if isinstance(expected, dict):
        if not isinstance(actual, dict):
            return [f'{location}: expected object']
        result = []
        for key, value in expected.items():
            if key not in actual:
                result.append(f'{location}.{key}: missing')
            else:
                result.extend(differences(value, actual[key], f'{location}.{key}'))
        return result
    if isinstance(expected, list):
        if not isinstance(actual, list) or len(expected) != len(actual):
            return [f'{location}: array length/type mismatch']
        return [error for i, (left, right) in enumerate(zip(expected, actual))
                for error in differences(left, right, f'{location}[{i}]')]
    if type(expected) is not type(actual) or expected != actual:
        return [f'{location}: expected {expected!r}, got {actual!r}']
    return []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', type=Path,
                        default=Path(__file__).with_name('manifest.json'))
    parser.add_argument('--capabilities', default='core,local,can,recovery')
    parser.add_argument('adapter', nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.adapter[1:] if args.adapter[:1] == ['--'] else args.adapter
    if not command:
        parser.error('provide -- reader-command [arguments]; file path is appended')
    manifest = json.loads(args.manifest.read_text(encoding='utf-8'))
    capabilities = set(args.capabilities.split(','))
    available = {case['capability'] for case in manifest['cases']}
    if capabilities - available:
        parser.error(f'unknown/unexercised capabilities: {sorted(capabilities - available)}')
    failed = selected = 0
    for case in manifest['cases']:
        if case['capability'] not in capabilities:
            print(f"SKIP {case['id']}: undeclared capability {case['capability']}")
            continue
        selected += 1
        source = args.manifest.parent / case['file']
        expected_path = args.manifest.parent / case['expected']
        try:
            for path, key in ((source, 'sha256'), (expected_path, 'expected_sha256')):
                content = path.read_bytes()
                if key == 'expected_sha256':
                    content = content.replace(b'\r\n', b'\n')
                if key in case and hashlib.sha256(content).hexdigest() != case[key]:
                    raise ValueError(f'{path.name}: manifest digest mismatch')
            process = subprocess.run([*command, str(source.resolve())],
                                     capture_output=True, text=True, timeout=30)
            if process.returncode:
                raise ValueError(f'adapter exit {process.returncode}: {process.stderr.strip()}')
            actual = json.loads(process.stdout)
            expected = json.loads(expected_path.read_text(encoding='utf-8'))
            errors = differences(expected, actual)
        except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
            errors = [str(exc)]
        if errors:
            failed += 1
            print(f"FAIL {case['id']}: {'; '.join(errors[:8])}")
        else:
            print(f"PASS {case['id']} [{case['capability']}]")
    print(f'{selected - failed}/{selected} selected cases passed; '
          f'capabilities={",".join(sorted(capabilities))}; timing reconstruction untested')
    return 1 if failed or not selected else 0


if __name__ == '__main__':
    sys.exit(main())
