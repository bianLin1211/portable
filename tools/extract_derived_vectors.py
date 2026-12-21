#!/usr/bin/env python3
"""Freeze report-level golden vectors from original vendor result/M XML.

The input files are treated only as data. No application code needs to be
installed, and the generated TSV is sufficient for the portable C++ tests.
"""

import argparse
import re
import xml.etree.ElementTree as ET
from pathlib import Path


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument("now_result", type=Path)
    parser.add_argument("output", type=Path)
    return parser.parse_args()


def read_xml(path):
    text = path.read_text(encoding="utf-8-sig")
    # The vendor result file contains several top-level elements.
    text = re.sub(r"^\s*<\?xml[^>]*\?>", "", text, count=1)
    return ET.fromstring("<root>" + text + "</root>")


def main():
    args = parse_args()
    rows = []
    for result_dir in sorted(p for p in args.now_result.iterdir() if p.is_dir()):
        m_files = sorted(result_dir.glob("*_M.xml"))
        r_files = sorted(result_dir.glob("*_result.xml"))
        # Some now_result directories contain SDK output without a converted
        # report. Only sample pairs that have both native artifacts are used.
        if len(m_files) != 1 or len(r_files) != 1:
            continue
        source = ET.parse(m_files[0]).getroot()
        report = read_xml(r_files[0])
        m_items = list(source.find("M"))
        ft_items = list(source.find("FT"))
        fh_info_sections = source.findall("FH_info")
        if len(fh_info_sections) != 1:
            raise ValueError(f"unexpected FH_info entry count at {result_dir}")
        fh_info = fh_info_sections[0].find("item")
        if fh_info is None:
            raise ValueError(f"missing FH_info/item at {result_dir}")
        # The 49-item vendor M section is used, not the similarly named raw
        # F6/F9 entries later in the file. Verify field positions by title.
        titles = [item.findtext("title", "") for item in m_items]
        expected_factors = {
            3: "P7", 4: "P6", 5: "F5X", 6: "P19", 7: "P16", 8: "P17",
            9: "P8", 10: "P18", 11: "F6", 12: "F9", 16: "P26", 17: "P27",
        }
        for index, tag in expected_factors.items():
            if "(" + tag + ")" not in titles[index].replace(" ", ""):
                raise ValueError(f"unexpected factor at {result_dir}: {index} {titles[index]!r}")
        values = [item.findtext("M") for item in m_items]
        factors = [values[i] for i in range(3, 13)]
        pleasure_factors = [values[i] for i in (3, 4, 5, 7, 8, 9, 12, 16)]
        i1 = [item.findtext("I1") for item in ft_items]
        e1 = [item.findtext("E1") for item in ft_items]
        if not (len(i1) == len(e1) == 148 and all(i1) and all(e1)):
            raise ValueError(f"unexpected FT shape at {result_dir}")
        bf = report.find("BrainFatigue")
        sm = report.find("StateOfMind")
        pleasures = sm.findall("Pleasure")
        if len(pleasures) != 2:
            raise ValueError(f"unexpected pleasure entries at {result_dir}")
        change = report.find("IE_Change")
        if change is None:
            raise ValueError(f"missing IE_Change at {result_dir}")
        energy_curve = change.find("E_Curve")
        information_curve = change.find("I_Curve")
        correlation = report.find("IE_Correlation")
        if energy_curve is None or information_curve is None or correlation is None:
            raise ValueError(f"missing native I/E report section at {result_dir}")
        vitality = report.findall("Vitality")
        if len(vitality) != 1:
            raise ValueError(f"unexpected Vitality entries at {result_dir}")
        vitality_value = vitality[0].get("value")
        fields = (
            [result_dir.name, str(len(i1))]
            + i1 + e1 + factors + pleasure_factors + [values[17]]
            + [bf.findtext(tag) for tag in ("Information", "Energy", "Level")]
            + [pleasures[0].text, pleasures[1].text]
            + [energy_curve.get("min"), energy_curve.get("max"),
               information_curve.get("min"), information_curve.get("max"),
               correlation.findtext("average"), fh_info.findtext("M"),
               vitality_value]
        )
        if any(value is None for value in fields):
            raise ValueError(f"missing native field at {result_dir}")
        rows.append("\t".join(fields))
    if len(rows) != 4:
        raise ValueError(f"expected four report/M pairs, got {len(rows)}")
    header = ("sample n i1... e1... fatigue_factors... pleasure_factors... p27 "
              "info energy level pleasure stability e_min e_max i_min i_max "
              "ie_correlation_average fh_info_m vitality_value")
    args.output.write_text(header + "\n" + "\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {len(rows)} vectors to {args.output}")


if __name__ == "__main__":
    main()
