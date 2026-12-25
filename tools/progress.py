#!/usr/bin/env python3
"""Print completion percentages from docs/tasks.md.

[x] done = 1, [~] partial = 0.5, [!] blocked = 0, [ ] pending = 0.
Module % = score / items. Phase % = all its items pooled. Overall % = mean of phases.
"""
import pathlib, re

SCORE = {"x": 1.0, "~": 0.5, "!": 0.0, " ": 0.0}
phases, phase, module = {}, None, None
for line in (pathlib.Path(__file__).parent.parent / "docs" / "tasks.md").read_text().splitlines():
    if line.startswith("## Phase"):
        phase = line[3:]
        phases[phase] = {}
    elif line.startswith("## "):
        phase = None
    elif line.startswith("### "):
        module = line[4:]
    elif phase and (m := re.match(r"- \[([x~! ])\] ", line)):
        phases[phase].setdefault(module, []).append(m.group(1))


def row(name, marks):
    counts = " | ".join(str(marks.count(k)) for k in "x~ !")
    return f"| {name} | {counts} | {100 * sum(map(SCORE.get, marks)) / len(marks):.1f}% |"


print("| Module / phase | Done | Partial | Pending | Blocked | Complete |\n|---|---|---|---|---|---|")
percents = []
for name, modules in phases.items():
    marks = [k for items in modules.values() for k in items]
    if len(modules) > 1:
        for module_name, items in modules.items():
            print(row(module_name, items))
    print(row(f"**{name}**", marks))
    percents.append(100 * sum(map(SCORE.get, marks)) / len(marks))
print(f"\n**Overall project: {sum(percents) / len(percents):.1f}%**")
