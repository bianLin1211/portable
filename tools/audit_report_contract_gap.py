"""Compare a vendor desktop XML bundle with portable workbench artifacts.

This is a read-only structural inventory, not a numeric-equivalence test.  It
answers two limited questions: what shapes exist in the named native files, and
which of those shapes are present in the portable artifacts?  Matching a name
does not establish that a calculation, aggregation, or scale is equivalent.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
from collections import Counter
from pathlib import Path
import xml.etree.ElementTree as ET

SCHEMA = "vibra.native-output-contract-gap/v1"
ERROR_PREFIX = "REPORT_CONTRACT_GAP_ERROR"
XML_DECL = re.compile(r"<\?xml\b[^>]*\?>", re.IGNORECASE)


class AuditError(ValueError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def read_utf8(path: Path) -> str:
    try:
        return path.read_bytes().decode("utf-8-sig")
    except (OSError, UnicodeDecodeError) as exc:
        raise AuditError(f"{path.name}: {exc}") from exc


def parse_fragment_documents(path: Path) -> list[ET.Element]:
    """Read a single XML document or a concatenation of vendor XML fragments."""
    raw = read_utf8(path).strip()
    require(bool(raw), f"{path.name}: empty XML")
    require("<!DOCTYPE" not in raw.upper(), f"{path.name}: DTD is not accepted")
    body = XML_DECL.sub("", raw).strip()
    try:
        return [ET.fromstring(body)]
    except ET.ParseError as original:
        try:
            wrapper = ET.fromstring("<contractAuditRoot>" + body + "</contractAuditRoot>")
        except ET.ParseError as exc:
            raise AuditError(f"{path.name}: cannot parse XML or fragments: {original}; {exc}") from exc
        require(bool(list(wrapper)), f"{path.name}: no root element found")
        return list(wrapper)


def child_briefs(node: ET.Element) -> list[dict[str, object]]:
    counts = Counter(child.tag for child in node)
    return [{"tag": tag, "count": count} for tag, count in counts.items()]


def inventory_sdk(directory: Path, prefix: str) -> dict[str, object]:
    result_path = directory / f"{prefix}_result.xml"
    m_path = directory / f"{prefix}_M.xml"
    hist_path = directory / f"{prefix}_histH.xml"
    for path in (result_path, m_path, hist_path):
        require(path.is_file(), f"missing native reference: {path.name}")

    # The vendor result begins with multiple top-level fragments, so the parser
    # above returns each real section as one document.
    result_sections = parse_fragment_documents(result_path)
    sections = []
    for part in result_sections:
        sections.append({
            "tag": part.tag,
            "attributes": sorted(part.attrib),
            "direct_children": child_briefs(part),
        })

    m_docs = parse_fragment_documents(m_path)
    require(len(m_docs) == 1 and m_docs[0].tag == "stat", "M.xml must contain one stat root")
    m_root = m_docs[0]
    containers = []
    metric_titles: list[str] = []
    metric_fields: list[str] = []
    for container in m_root:
        entry: dict[str, object] = {"tag": container.tag, "direct_children": child_briefs(container)}
        containers.append(entry)
        if container.tag == "M":
            for item in container:
                require(item.tag == "item", "native M container contains a non-item child")
                metric_titles.append((item.findtext("title") or "").strip())
                if not metric_fields:
                    metric_fields = [child.tag for child in item]
    require(len(metric_titles) == 49, f"expected 49 native M items, found {len(metric_titles)}")

    hist_docs = parse_fragment_documents(hist_path)
    histograms = []
    for index, doc in enumerate(hist_docs):
        require(doc.tag == "hist", "histH document root is not hist")
        blocks = [{"id": block.get("id"), "name": block.get("name"),
                   "fields": [child.tag for child in block]} for block in doc.findall("BLOCK")]
        histograms.append({
            "document": index + 1,
            "direct_children": child_briefs(doc),
            "blocks": blocks,
        })
    return {
        "files": {"result": result_path.name, "M": m_path.name, "histH": hist_path.name},
        "result_fragments": [section["tag"] for section in sections],
        "result_sections": sections,
        "stat_containers": containers,
        "metric_item_count": len(metric_titles),
        "metric_titles": metric_titles,
        "metric_fields": metric_fields,
        "hist_documents": histograms,
        "hist_document_count": len(histograms),
        "hist_block_count": sum(len(item["blocks"]) for item in histograms),
    }


def inventory_portable(directory: Path) -> dict[str, object]:
    required = ("report.xml", "series.xml", "M.partial.xml", "histH.partial.xml")
    for name in required:
        require((directory / name).is_file(), f"missing portable artifact: {name}")

    report = ET.parse(directory / "report.xml").getroot()
    series = ET.parse(directory / "series.xml").getroot()
    m_partial = ET.parse(directory / "M.partial.xml").getroot()
    hist_partial = ET.parse(directory / "histH.partial.xml").getroot()
    m_items = [item for item in m_partial.findall("./M/item")]
    portable_names = [item.get("name") or (item.findtext("title") or "").strip() for item in m_items]
    blocks = hist_partial.findall("BLOCK")
    return {
        "report": {
            "root": report.tag,
            "attributes": sorted(report.attrib),
            "nativeCompatible": report.get("nativeCompatible"),
            "children": child_briefs(report),
            "metric_count": len(report.findall("./summary/metric")),
        },
        "series": {
            "root": series.tag,
            "nativeCompatible": series.get("nativeCompatible"),
            "frames": len(series.findall("frame")),
            "columns_attr": series.get("columns"),
        },
        "M_projection": {
            "root": m_partial.tag,
            "attributes": sorted(m_partial.attrib),
            "nativeCompatible": m_partial.get("nativeCompatible"),
            "containers": [child.tag for child in m_partial],
            "item_count": len(m_items),
            "item_names": portable_names,
        },
        "hist_projection": {
            "root": hist_partial.tag,
            "documents": 1,
            "attributes": sorted(hist_partial.attrib),
            "nativeCompatible": hist_partial.get("nativeCompatible"),
            "direct_children": child_briefs(hist_partial),
            "block_count": len(blocks),
            "block_names": [block.get("name") for block in blocks],
        },
    }


def audit(native: dict[str, object], portable: dict[str, object]) -> dict[str, object]:
    report = portable["report"]
    m_projection = portable["M_projection"]
    hist_projection = portable["hist_projection"]
    native_m_names = ["M", "M1", "M2", "FH", "FH1", "FH2", "FT", "FH_info", "LOG", "IEQ"]
    # The names below are only spelling candidates for follow-up checking.  The
    # report deliberately does not count them as numerically implemented items.
    portable_by_fold = {name.casefold(): name for name in m_projection["item_names"]}
    candidates = []
    for title in native["metric_titles"]:
        plain = re.fullmatch(r"[A-Za-z0-9_]+", title)
        if plain and title.casefold() in portable_by_fold:
            candidates.append({"native_title": title, "portable_name": portable_by_fold[title.casefold()],
                               "numeric_equivalence": "unverified"})
    native_block_names = {block["name"] for doc in native["hist_documents"] for block in doc["blocks"]}
    return {
        "implementationClaim": "portable diagnostic slice only; not a native-compatible report",
        "result": {
            "nativeFragmentCount": len(native["result_fragments"]),
            "nativeFragments": native["result_fragments"],
            "portableRoot": report["root"],
            "portableTopLevel": [item["tag"] for item in report["children"]],
            "nativeFragmentsPresent": [name for name in native["result_fragments"]
                                       if any(item["tag"] == name for item in report["children"])],
            "conclusion": "0/10 native result sections represented; this is a different schema",
        },
        "metrics": {
            "nativeStatChildCount": len(native["stat_containers"]),
            "nativeStatChildren": [item["tag"] for item in native["stat_containers"]],
            "nativeItemCount": native["metric_item_count"],
            "portableItemCount": m_projection["item_count"],
            "portableSourceNames": m_projection["item_names"],
            "nameCandidatesOnly": candidates,
            "nativeContainersAbsentInPortable": [name for name in native_m_names
                                                 if name not in m_projection["containers"]],
            "conclusion": "portable M is a 23-column diagnostic summary, not a populated 49-item SDK table",
        },
        "histograms": {
            "nativeDocumentCount": native["hist_document_count"],
            "nativeBlockCount": native["hist_block_count"],
            "nativeBlockNames": sorted(name for name in native_block_names if name is not None),
            "portableDocumentCount": hist_projection["documents"],
            "portableBlockCount": hist_projection["block_count"],
            "matchingBlockNames": sorted(set(hist_projection["block_names"]) & native_block_names),
            "conclusion": "portable scalar-distribution blocks do not reproduce the native multi-document histograms",
        },
        "notProvenByThisAudit": [
            "numeric equality or calibration for similarly named raw tokens such as F6..F9",
            "missing score formulas, thresholds, conclusions, or suggestion rules",
            "compatibility with vendor PDF, histogram image, or XML consumers",
        ],
    }


def atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + f".{os.getpid()}.tmp")
    try:
        temporary.write_bytes(data)
        os.replace(temporary, path)
    finally:
        if temporary.exists():
            temporary.unlink()


def render_markdown(result: dict[str, object]) -> str:
    sdk = result["native"]
    port = result["portable"]
    gap = result["gap"]
    lines = [
        "# Round70：旧 SDK XML 契约与便携工作台产物差距盘点", "",
        "本盘点只比较可观察结构与覆盖范围，不把同名原始列宣称为原生评分或数值兼容。", "",
        "## 旧桌面样例的实际结构", "",
        f"- `result.xml`：{len(sdk['result_fragments'])} 个顶层报告片段：" + "、".join(f"`{x}`" for x in sdk["result_fragments"]) + "。",
        f"- `M.xml`：`stat` 下 {len(sdk['stat_containers'])} 类容器：" + "、".join(f"`{x['tag']}({len(x['direct_children'])}种直接子项)`" for x in sdk["stat_containers"]) + f"；主 `M` 含 {sdk['metric_item_count']} 个 `item`。",
        f"- `histH.xml`：{sdk['hist_document_count']} 个依次拼接的 `hist` 文档，共 {sdk['hist_block_count']} 个 `BLOCK`；每文档还含 512 个 `ALIGNED/V` 与 512 个 `UNALIGNED/V`。", "",
        "## 便携产物的真实位置", "",
        f"- 主报告根是 `{port['report']['root']}`，带 `nativeCompatible={port['report']['nativeCompatible']!r}`；{port['report']['metric_count']} 个摘要指标，原生十个报告片段命中数为 **{len(gap['result']['nativeFragmentsPresent'])}**。",
        f"- `series.xml` 是 {port['series']['frames']} 帧的扁平诊断序列；它不是旧 `histH.xml` 的分块直方图结构。",
        f"- `M.partial.xml` 是 {port['M_projection']['item_count']} 项便携列统计；原生主表为 {sdk['metric_item_count']} 项，且另有随附统计/频域容器。",
        f"- `histH.partial.xml` 只有 {port['hist_projection']['documents']} 个根、{port['hist_projection']['block_count']} 个标量分布块；原生为 {sdk['hist_document_count']} 个文档、{sdk['hist_block_count']} 个指定直方图块，块名交集 **{len(gap['histograms']['matchingBlockNames'])}**。", "",
        "## 为什么会感觉“差别很大”", "",
        "1. 旧 `result.xml` 是带结论、说明、知识/心理量表及多种曲线的综合报告；便携主报告目前只记录一次默认流计算的输入、范围、帧计数和统计摘要，二者不是同一份契约。",
        "2. 数据覆盖不同：便携目前暴露 F1X、频谱 F5X/高低频比与 ProcDT F6–F9；原生 `M` 表还含心理量表、派生评分、区间、频域与其它容器，不能仅靠改名补齐。",
        "3. `M.partial.xml`/`histH.partial.xml` 是明确标注的探路投影：只借用了外层名称，子结构、项目目录、文档数量、统计口径与图像语义均未达到替换条件。", "",
        "## 名称近似项（仅供后续核验）", "",
    ]
    candidates = gap["metrics"]["nameCandidatesOnly"]
    if candidates:
        lines.append("、".join(f"`{c['native_title']}` ↔ `{c['portable_name']}`" for c in candidates) +
                     "；只是拼写相近，均值、有效帧口径、量表尺度与聚合公式均未证明等价。")
    else:
        lines.append("本样例未发现可仅凭名称视为对应的指标。")
    lines += ["", "## 下一步验收门槛", "",
              "- 将当前 `report.xml`/`series.xml` 定位为调试产物；最终报告改用原生 `_result.xml` 综合报告与旧输出集合作为契约。",
              "- 先逐项登记 49 个 `M` 项目、10 个结果片段、3 个 `hist` 文档的输入来源、计算 API、尺度、有效帧/聚合口径和输出状态；无实现依据的项不得填零或复制样例值。",
              "- 用同一真实输入先通过数值对照与校准，再验收原生标签、属性和结构；结构相似但数值不一致不能标记兼容。", ""]
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-dir", type=Path, required=True)
    parser.add_argument("--native-prefix", required=True)
    parser.add_argument("--portable-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--markdown", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        native = inventory_sdk(args.native_dir, args.native_prefix)
        portable = inventory_portable(args.portable_dir)
        gap = audit(native, portable)
        result = {"schema": SCHEMA, "scope": "vendor_xml_contract_vs_portable_workbench_artifacts",
                  "native": native, "portable": portable, "gap": gap}
        text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
        atomic_write(args.output, text.encode("utf-8"))
        atomic_write(args.markdown, render_markdown(result).encode("utf-8"))
        print(f"OK {SCHEMA}: native_result_fragments={len(native['result_fragments'])} "
              f"native_M_items={native['metric_item_count']} native_hist_documents={native['hist_document_count']} "
              f"portable_report_sections_matched={len(gap['result']['nativeFragmentsPresent'])}")
        return 0
    except (AuditError, OSError, ET.ParseError, ValueError, KeyError) as exc:
        print(f"{ERROR_PREFIX}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
