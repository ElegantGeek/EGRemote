#!/usr/bin/env python3
"""Static regression guard for panel worker-thread -> UI-thread heap ownership.

v1.0.2 had `if (!PostMessageW(...)) res.release();`, which freed the payload on
the *success* path and let the UI thread read freed memory (TOTP QR crash).
All heap messages from panel worker threads must go through postHeap(), which
transfers ownership only when PostMessageW returns non-zero. The shared helper
lives in PanelInternal.h and is used by PanelActions.cpp and PanelGuide.cpp.
"""
import pathlib
import re
import sys


def read(path: str) -> str:
    return pathlib.Path(path).read_text(encoding="utf-8")


def main() -> int:
    if len(sys.argv) < 4:
        print("usage: test_panel_ownership.py <PanelInternal.h> <PanelActions.cpp> <PanelGuide.cpp>")
        return 2
    header = read(sys.argv[1])
    actions = read(sys.argv[2])
    guide = read(sys.argv[3])
    sources = {"PanelInternal.h": header, "PanelActions.cpp": actions, "PanelGuide.cpp": guide}

    # The helper must exist and follow the correct ownership rule.
    helper = re.search(r"bool\s+postHeap\s*\([^)]*\)\s*\{(.*?)\n\}", header, re.S)
    if not helper:
        print("FAIL: postHeap helper not found in PanelInternal.h")
        return 1
    body = helper.group(1)
    if "if (!owner || !PostMessageW(" not in body and "if (PostMessageW(" not in body:
        print("FAIL: postHeap does not gate ownership release on PostMessageW success")
        return 1
    if "payload.release();" not in body:
        print("FAIL: postHeap must release the payload only when PostMessageW succeeds")
        return 1
    if re.search(r"if\s*\(\s*!\s*PostMessageW", body):
        print("FAIL: postHeap uses inverted PostMessageW condition")
        return 1
    # No inverted PostMessageW + release/delete pattern, and no raw heap posting, in panel sources.
    for name in ("PanelActions.cpp", "PanelGuide.cpp"):
        src = sources[name]
        if re.search(r"if\s*\(\s*!\s*PostMessageW[\s\S]{0,200}?(?:\.release\s*\(|delete\s+)", src):
            print(f"FAIL: inverted PostMessageW ownership transfer found in {name}")
            return 1
        if re.search(r"PostMessageW\s*\([^;]*vddInstallDone", src):
            print(f"FAIL: vddInstallDone posted directly instead of via postHeap in {name}")
            return 1
        if re.search(r"new\s+tv::vdd::InstallResult", src):
            print(f"FAIL: raw new tv::vdd::InstallResult found in {name}; use unique_ptr + postHeap")
            return 1

    # Every heap-posting worker site must use postHeap.
    for message in ("fetched", "directToggleStepDone", "directDone", "totpShowDone", "totpResetDone",
                    "totpVerifyDone"):
        if not re.search(r"postHeap\s*\([^;]*\b" + re.escape(message) + r"\b", actions, re.S):
            print(f"FAIL: heap message '{message}' does not use postHeap")
            return 1
    if not re.search(r"postHeap\s*\([^;]*\bvddInstallDone\b", guide, re.S):
        print("FAIL: PanelGuide.cpp vddInstallDone does not use postHeap")
        return 1
    if not re.search(r"PostMessageW\s*\(\s*notify\s*,\s*vddStageMsg", guide):
        print("FAIL: PanelGuide.cpp must post vddStageMsg to the main panel window")
        return 1

    # TaskDialog strings must be kept in named local wstrings, never passed as
    # T(...).c_str() temporaries (which dangle before TaskDialogIndirect reads them).
    if re.search(r"psz(?:MainInstruction|Content|WindowTitle)\s*=\s*T\s*\(", actions):
        print("FAIL: TaskDialog pointer assigned from temporary T(...).c_str()")
        return 1
    if re.search(r"TASKDIALOG_BUTTON[\s\S]{0,300}\{\s*\w+\s*,\s*T\s*\(", actions):
        print("FAIL: TaskDialog button points at temporary T(...).c_str()")
        return 1

    print("PASS: panel heap ownership, vdd message routing and TaskDialog lifetime guards")
    return 0


if __name__ == "__main__":
    sys.exit(main())
