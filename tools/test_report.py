"""Print a failed Gradle unit test run as GitHub annotations.

The workflow can only read the run page from the build sandbox, so the JVM
test report has to reach it as annotations: Gradle otherwise prints nothing
but the path of an HTML report nobody can open from there.

Usage: tools/test_report.py [results directory]
"""

import sys
import xml.etree.ElementTree as ElementTree
from pathlib import Path

DEFAULT = Path("app/build/test-results/testDebugUnitTest")
LIMIT = 600


def failures(directory):
    for path in sorted(directory.glob("*.xml")):
        try:
            root = ElementTree.parse(path).getroot()
        except ElementTree.ParseError:
            continue
        for case in root.iter("testcase"):
            for node in list(case.findall("failure")) + list(case.findall("error")):
                text = " ".join(
                    ((node.get("message") or "") + " " + (node.text or "")).split()
                )
                yield case.get("name") or "?", text[:LIMIT]


def main():
    directory = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT
    found = list(failures(directory))
    for name, text in found:
        print(f"::error title=Unit test {name}::{text.replace('%', '%25')}")
    if not found:
        print(f"No failed unit tests under {directory}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
