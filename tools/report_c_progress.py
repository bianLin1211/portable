#!/usr/bin/env python3
"""Generate an auditable C-workstream status report from C_MIGRATION_BACKLOG.md.

This reports acceptance work items, not runtime, line, branch, or API coverage.
Only the Python standard library is used.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections import OrderedDict
from pathlib import Path


EXPECTED_COUNTS = OrderedDict([
    ("R01", 4), ("R02", 6), ("R03", 6), ("R04", 5), ("R05", 6),
    ("R06", 6), ("R07", 5), ("R08", 7), ("R09", 6), ("R10", 6),
    ("R11", 5), ("R12", 6), ("R13", 5), ("R14", 6), ("R15", 4),
])
ITEM_RE = re.compile(r"^- \[([ x])\] `(R(\d\d)\.(\d+))` \*\*(.+?)\*\*(.*)$")
GROUP_RE = re.compile(r"^## (R\d\d) ([^\n]+)$")
FOOT_RE = re.compile(r"^\| R(\d\d) \| ([^|]+?) \| (\d+) \| (\d+) \|$")
TOTAL_RE = re.compile(r"^\| \*\*合计\*\* \| [^|]+ \| \*\*(\d+)\*\* \| \*\*(\d+)\*\* \|$")


class ReportError(Exception):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ReportError(message)


def parse_backlog(text: str) -> tuple[dict, list[dict]]:
    lines = text.splitlines()
    items: list[dict] = []
    groups_table: dict[str, tuple[str, int, int]] = {}
    totals_table = None
    headings = {}
    i = 0
    while i < len(lines):
        line = lines[i]
        m = GROUP_RE.match(line)
        if m:
            headings[m.group(1)] = (i + 1, m.group(2).strip())
        m = ITEM_RE.match(line)
        if m:
            # An item is one physical line; an indented continuation would
            # otherwise make the evidence excerpt incomplete.
            following = lines[i + 1] if i + 1 < len(lines) else ""
            require(not following.startswith("  "), f"indented continuation at line {i + 1}")
            state = m.group(1) == "x"
            evidence = m.group(6).strip()
            links = re.findall(r"\]\(([^)]+)\)", evidence)
            items.append({
                "id": m.group(2), "group": "R" + m.group(3),
                "ordinal": int(m.group(4)), "title": m.group(5).strip(),
                "completed": state, "evidence": evidence,
                "evidence_links": links, "line": i + 1,
            })
        m = FOOT_RE.match(line)
        if m:
            groups_table["R" + m.group(1)] = (m.group(2).strip(), int(m.group(3)), int(m.group(4)))
        m = TOTAL_RE.match(line)
        if m:
            require(totals_table is None, "duplicate total row")
            totals_table = (int(m.group(1)), int(m.group(2)))
        i += 1

    require(bool(items), "no checkbox items found")
    ids = [item["id"] for item in items]
    require(len(ids) == len(set(ids)), "duplicate item ID")
    expected_ids = [f"{group}.{n}" for group, count in EXPECTED_COUNTS.items() for n in range(1, count + 1)]
    require(ids == expected_ids, "item IDs/order do not match the declared 83-item denominator")
    require(set(headings) == set(EXPECTED_COUNTS), "group headings do not match expected groups")
    require(set(groups_table) == set(EXPECTED_COUNTS), "summary table groups do not match expected groups")
    require(totals_table is not None, "missing total row")

    report_groups = []
    computed_open = computed_done = 0
    for group, count in EXPECTED_COUNTS.items():
        local = [item for item in items if item["group"] == group]
        done = sum(item["completed"] for item in local)
        open_count = len(local) - done
        require(len(local) == count, f"{group}: expected denominator {count}, got {len(local)}")
        heading_line, heading = headings[group]
        table_name, table_open, table_done = groups_table[group]
        require((table_open, table_done) == (open_count, done), f"{group}: summary table differs from checkboxes")
        require(table_open + table_done == count, f"{group}: table does not sum to denominator")
        for item in local:
            require(item["title"] and item["evidence"], f"{item['id']}: missing title/status text")
            if item["completed"]:
                require("已验证" in item["evidence"], f"{item['id']}: checked without 已验证 evidence")
                for link in item["evidence_links"]:
                    if link.startswith("#") or "://" in link:
                        continue
                    target = link.split("#", 1)[0]
                    # Evidence links in the ledger are repository-root relative.
                    require((ROOT / target).exists(), f"{item['id']}: missing evidence link {target}")
                require(item["evidence"].startswith("**已验证") or " **已验证" in item["evidence"] or "已验证" in item["evidence"], f"{item['id']}: evidence marker")
        report_groups.append({
            "group": group, "name": table_name, "heading": heading, "denominator": count,
            "completed": done, "open": open_count,
            "parent_accepted": open_count == 0,
            "completed_ids": [item["id"] for item in local if item["completed"]],
        })
        computed_open += open_count
        computed_done += done
    require((computed_open, computed_done) == totals_table, "total row differs from checkboxes")
    result = {
        "schema": "vibra.c-progress-report.v1",
        "backlog_sha256": hashlib.sha256(text.encode("utf-8")).hexdigest(),
        "denominator": len(items), "completed": computed_done, "open": computed_open,
        "parents": len(report_groups), "parents_accepted": sum(g["parent_accepted"] for g in report_groups),
        "unit": "independent acceptance work items; not runtime/API/line coverage",
        "groups": report_groups,
        "items": items,
    }
    return result, items


def load_discoveries(path: Path, items: list[dict]) -> list[dict]:
    doc = json.loads(path.read_text(encoding="utf-8"))
    require(doc.get("schema") == "vibra.c-discovery-map.v1", "unknown discovery-map schema")
    entries = doc.get("discoveries")
    require(isinstance(entries, list) and entries, "discoveries must be a non-empty list")
    known = {item["id"]: item for item in items}
    seen = set()
    clean = []
    for entry in entries:
        require(isinstance(entry, dict), "discovery entry must be object")
        require(set(entry) == {"id", "finding", "target"}, "discovery fields must be id/finding/target")
        for key in entry:
            require(isinstance(entry[key], str) and entry[key].strip(), f"invalid discovery {key}")
        require(entry["id"] not in seen, f"duplicate discovery ID {entry['id']}")
        require(entry["target"] in known, f"unmapped discovery {entry['id']}: target {entry['target']} is not a backlog item")
        seen.add(entry["id"])
        clean.append({"id": entry["id"], "finding": entry["finding"], "target": entry["target"],
                      "target_status": "completed" if known[entry["target"]]["completed"] else "open"})
    return clean


def render_markdown(report: dict, discoveries: list[dict]) -> str:
    out = [
        "# C 组迁移验收进度报告（由脚本生成）", "",
        "> 唯一进度来源：仓库根 `C_MIGRATION_BACKLOG.md`。不要手工编辑本报告；在台账中勾选并提交证据后重新生成。", "",
        f"- 台账 SHA-256：`{report['backlog_sha256']}`。",
        f"- 验收工作项：**{report['completed']}/{report['denominator']} 已勾选，{report['open']} 未完成**。",
        f"- 父项整体验收：**{report['parents_accepted']}/{report['parents']}** 已完成。",
        "- **单位与限制：** 这里只统计 C 组独立验收工作项，不是运行时、代码行、分支或 API 覆盖率，也不代表完整 Vision SDK 的完成百分比。未勾选项是尚未取得足够验收证据的缺口；脚本不推断产品不支持它们。库源数、公开头数或测试通过数不进入分子。", "",
        "## 分组统计", "",
        "| 组 | 范围 | 已完成 | 未完成 | 分母 | 父项整体验收 |",
        "|---|---|---:|---:|---:|---|",
    ]
    for g in report["groups"]:
        out.append(f"| {g['group']} | {g['name']} | {g['completed']} | {g['open']} | {g['denominator']} | {'是' if g['parent_accepted'] else '否'} |")
    out += [f"| **合计** | **C 组** | **{report['completed']}** | **{report['open']}** | **{report['denominator']}** | **{report['parents_accepted']} 父项** |", "", "## 已完成项的验收证据", ""]
    for item in report["items"]:
        if item["completed"]:
            evidence = item["evidence"]
            out += [f"- **{item['id']} — {item['title']}**（台账第 {item['line']} 行）  ", f"  {evidence}"]
    out += ["", "## 未完成项与复核边界", "", "| 组 | 未完成 ID | 数量 |", "|---|---|---:|"]
    for g in report["groups"]:
        open_ids = [x["id"] for x in report["items"] if x["group"] == g["group"] and not x["completed"]]
        if open_ids:
            out.append(f"| {g['group']} | {', '.join(open_ids)} | {len(open_ids)} |")
    out += ["", "上表每个 ID 对应台账中的验收条件和当前候选/未开始状态。`R12.4` 只是候选；`R12.6` 的许可证、干净环境等缺口不得因为已有 ZIP 而勾选；实体硬件、完整 E2E 与兼容层等未完成项也不能由局部数值测试替代。", "", "## 新发现回填映射", ""]
    for d in discoveries:
        out.append(f"- `{d['id']}` → **{d['target']}**（{d['target_status']}）：{d['finding']}")
    out += ["", "新发现必须先在 C 台账中找到或新增验收项，再在 `portable/coverage/discovery_map.json` 中记录映射；未知目标会使命令失败。当前映射只追踪已知缺口，不把任何未完成项提升为已验证。", "", "## 一致性检查", "",
            "- 子项 ID 唯一且顺序与 15 组固定分母一致，合计 83。",
            "- 每组页脚表的未完成/完成数与复选框逐项计数一致。",
            "- 勾选项均含“已验证”证据字样；相对证据链接目标存在。",
            "- 重放：`python -X utf8 portable/tools/report_c_progress.py`；仅校验现有报告：追加 `--check`。", ""]
    return "\n".join(out).rstrip() + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--backlog", type=Path, default=ROOT / "C_MIGRATION_BACKLOG.md")
    parser.add_argument("--markdown", type=Path, default=ROOT / "C_COVERAGE_REPORT.md")
    parser.add_argument("--json", type=Path, default=ROOT / "C_COVERAGE_REPORT.json")
    parser.add_argument("--discoveries", type=Path, default=ROOT / "portable/coverage/discovery_map.json")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report, items = parse_backlog(args.backlog.read_text(encoding="utf-8"))
        discoveries = load_discoveries(args.discoveries, items)
        md = render_markdown(report, discoveries)
        doc = {"report": report, "discoveries": discoveries}
        js = json.dumps(doc, ensure_ascii=False, indent=2) + "\n"
        if args.check:
            require(args.markdown.read_text(encoding="utf-8") == md, "Markdown report is stale; regenerate it")
            require(args.json.read_text(encoding="utf-8") == js, "JSON report is stale; regenerate it")
            print(f"C_REPORT_OK completed={report['completed']} open={report['open']} denominator={report['denominator']} groups={len(report['groups'])} mapped_discoveries={len(discoveries)}")
        else:
            args.markdown.write_bytes(md.encode("utf-8"))
            args.json.write_bytes(js.encode("utf-8"))
            print(f"C_REPORT_WRITTEN completed={report['completed']} open={report['open']} denominator={report['denominator']} groups={len(report['groups'])} mapped_discoveries={len(discoveries)}")
        return 0
    except (OSError, ValueError, KeyError, json.JSONDecodeError, ReportError) as exc:
        print(f"C_REPORT_ERROR: {exc}", file=sys.stderr)
        return 1


ROOT = Path(__file__).resolve().parents[2]
if __name__ == "__main__":
    raise SystemExit(main())
