#!/usr/bin/env python3
"""Ensure dynamic keyboard theme role choices do not go through TC's token-pasting macro."""

from pathlib import Path


SOURCE = (Path(__file__).resolve().parents[1] / "kbinput.c").read_text(encoding="utf-8")


def test_tc_arguments_are_single_role_names() -> None:
    offset = 0
    while True:
        start = SOURCE.find("TC(", offset)
        if start < 0:
            break
        depth = 1
        end = start + 3
        while depth and end < len(SOURCE):
            if SOURCE[end] == "(":
                depth += 1
            elif SOURCE[end] == ")":
                depth -= 1
            end += 1
        assert depth == 0, "unclosed TC() invocation"
        argument = SOURCE[start + 3 : end - 1]
        assert "?" not in argument, f"TC() accepts only one role name, found: {argument}"
        offset = end


if __name__ == "__main__":
    test_tc_arguments_are_single_role_names()
    print("PASS keyboard theme roles use valid TC expressions")
