#!/usr/bin/env python3
"""Static regression guard for panel worker-thread -> UI-thread heap ownership.

v1.0.2 had `if (!PostMessageW(...)) res.release();`, which freed the payload on
the *success* path and let the UI thread read freed memory (TOTP QR crash).
All heap messages in PanelActions.cpp must go through postHeap(), which
transfers ownership only when PostMessageW returns non-zero.
"""
import pathlib
import re
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: test_panel_ownership.py <PanelActions.cpp>")
        return 2
    source = pathlib.Path(sys.argv[1]).read_text(encoding="utf-8")

    # The helper must exist and follow the correct ownership rule.
    helper = re.search(r"bool\s+postHeap\s*\([^)]*\)\s*\{(.*?)\n\}", source, re.S)
    if not helper:
        print("FAIL: postHeap helper not found in PanelActions.cpp")
        return 1
    body = helper.group(1)
    if "if (PostMessageW(" not in body or "payload.release();" not in body:
        print("FAIL: postHeap must release only when PostMessageW succeeds")
        return 1
    if re.search(r"if\s*\(\s*!\s*PostMessageW", body):
        print("FAIL: postHeap uses inverted PostMessageW condition")
        return 1

    # No inverted PostMessageW + release/delete pattern anywhere in the file.
    if re.search(r"if\s*\(\s*!\s*PostMessageW[\s\S]{0,200}?(?:\.release\s*\(|delete\s+)", source):
        print("FAIL: inverted PostMessageW ownership transfer found")
        return 1

    # Every heap-posting worker site must use postHeap.
    for message in ("fetched", "directToggleStepDone", "directDone", "totpShowDone", "totpResetDone", "totpVerifyDone"):
        if not re.search(r"postHeap\s*\([^;]*\b" + re.escape(message) + r"\b", source, re.S):
            print(f"FAIL: heap message '{message}' does not use postHeap")
            return 1

    # TaskDialog strings must be kept in named local wstrings, never passed as
    # T(...).c_str() temporaries (which dangle before TaskDialogIndirect reads them).
    if re.search(r"psz(?:MainInstruction|Content|WindowTitle)\s*=\s*T\s*\(", source):
        print("FAIL: TaskDialog pointer assigned from temporary T(...).c_str()")
        return 1
    if re.search(r"TASKDIALOG_BUTTON[\s\S]{0,300}\{\s*\w+\s*,\s*T\s*\(", source):
        print("FAIL: TaskDialog button points at temporary T(...).c_str()")
        return 1

    print("PASS: panel heap ownership and TaskDialog lifetime guards")
    return 0


if __name__ == "__main__":
    sys.exit(main())
