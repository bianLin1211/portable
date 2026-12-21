"""Stdlib-only contract checks for audit_report_contract_gap.py."""
from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

import audit_report_contract_gap as audit

HERE = Path(__file__).resolve().parent


class ContractGapTests(unittest.TestCase):
    def test_native_fragments_and_portable_differences(self):
        with tempfile.TemporaryDirectory(prefix=".contract-gap-test-", dir=HERE) as td:
            root = Path(td)
            native, portable = root / "native", root / "portable"
            native.mkdir(); portable.mkdir()
            prefix = "sample"
            (native / f"{prefix}_result.xml").write_text(
                '<?xml version="1.0"?><UserInfo><name>x</name></UserInfo>'
                '<ExaminationResult class_id="1"><Suggest>s</Suggest></ExaminationResult>', encoding="utf-8")
            items = "".join(f"<item><title>F{i}</title><M>{i}</M><S>0</S></item>" for i in range(7))
            items += "".join(f"<item><title>T{i}</title><M>{i}</M><S>0</S></item>" for i in range(42))
            (native / f"{prefix}_M.xml").write_text(
                f'<stat><M>{items}</M><FH><item><a/></item></FH><LOG/></stat>', encoding="utf-8")
            hist = '<hist><BLOCK id="1" name="H_N"><cFPS>1</cFPS></BLOCK><ALIGNED><V h="0">1</V></ALIGNED></hist>'
            (native / f"{prefix}_histH.xml").write_text(
                '<?xml version="1.0"?>' + hist + '<?xml version="1.0"?><hist><BLOCK id="1" name="H_F"/></hist>',
                encoding="utf-8")
            (portable / "report.xml").write_text(
                '<vibraPortableReport nativeCompatible="false"><engine/><summary><metric name="f6"/></summary></vibraPortableReport>',
                encoding="utf-8")
            (portable / "series.xml").write_text(
                '<vibraPortableSeries frames="1"><frame index="0"/></vibraPortableSeries>', encoding="utf-8")
            (portable / "M.partial.xml").write_text(
                '<stat nativeCompatible="false"><M><item name="f6"><title>f6</title></item><item name="x"><title>x</title></item></M></stat>',
                encoding="utf-8")
            (portable / "histH.partial.xml").write_text(
                '<hist nativeCompatible="false"><VER>x</VER><BLOCK id="1" name="f6"/></hist>', encoding="utf-8")
            sdk = audit.inventory_sdk(native, prefix)
            observed = audit.inventory_portable(portable)
            gap = audit.audit(sdk, observed)
            self.assertEqual(sdk["result_fragments"], ["UserInfo", "ExaminationResult"])
            self.assertEqual(sdk["metric_item_count"], 49)
            self.assertEqual(sdk["stat_containers"], [
                {"tag": "M", "direct_children": [{"tag": "item", "count": 49}]},
                {"tag": "FH", "direct_children": [{"tag": "item", "count": 1}]},
                {"tag": "LOG", "direct_children": []}])
            self.assertEqual(sdk["hist_document_count"], 2)
            self.assertEqual(sdk["hist_block_count"], 2)
            self.assertEqual(observed["report"]["nativeCompatible"], "false")
            self.assertEqual(observed["series"]["frames"], 1)
            self.assertEqual(gap["result"]["nativeFragmentsPresent"], [])
            self.assertEqual(gap["metrics"]["nameCandidatesOnly"], [
                {"native_title": "F6", "portable_name": "f6", "numeric_equivalence": "unverified"}])
            self.assertEqual(gap["histograms"]["matchingBlockNames"], [])
            md = audit.render_markdown({"native": sdk, "portable": observed, "gap": gap})
            self.assertIn("原生十个报告片段命中数为 **0**", md)
            self.assertIn("均未证明等价", md)

    def test_cli_outputs_and_refuses_missing_or_unsafe_input(self):
        with tempfile.TemporaryDirectory(prefix=".contract-gap-test-", dir=HERE) as td:
            root = Path(td)
            native, portable = root / "native", root / "portable"
            native.mkdir(); portable.mkdir()
            items = "".join("<item><title>T</title><M>0</M></item>" for _ in range(49))
            (native / "p_result.xml").write_text("<UserInfo/><ExaminationResult/>", encoding="utf-8")
            (native / "p_M.xml").write_text(f"<stat><M>{items}</M></stat>", encoding="utf-8")
            (native / "p_histH.xml").write_text("<hist><BLOCK id='1' name='X'/></hist>", encoding="utf-8")
            (portable / "report.xml").write_text('<vibraPortableReport nativeCompatible="false"><summary/></vibraPortableReport>', encoding="utf-8")
            (portable / "series.xml").write_text('<vibraPortableSeries frames="0"/>', encoding="utf-8")
            (portable / "M.partial.xml").write_text('<stat nativeCompatible="false"><M/></stat>', encoding="utf-8")
            (portable / "histH.partial.xml").write_text('<hist nativeCompatible="false"/>', encoding="utf-8")
            output, markdown = root / "out" / "gap.json", root / "out" / "gap.md"
            args = ["--native-dir", str(native), "--native-prefix", "p", "--portable-dir", str(portable),
                    "--output", str(output), "--markdown", str(markdown)]
            self.assertEqual(audit.main(args), 0)
            result = json.loads(output.read_text(encoding="utf-8"))
            self.assertEqual(result["schema"], audit.SCHEMA)
            self.assertEqual(result["native"]["metric_item_count"], 49)
            self.assertIn("Round70", markdown.read_text(encoding="utf-8"))
            (native / "p_result.xml").write_text("<!DOCTYPE x><UserInfo/>", encoding="utf-8")
            before = output.read_bytes()
            self.assertEqual(audit.main(args), 1)
            self.assertEqual(output.read_bytes(), before)
            (portable / "series.xml").unlink()
            (native / "p_result.xml").write_text("<UserInfo/>", encoding="utf-8")
            with self.assertRaisesRegex(audit.AuditError, "missing portable artifact"):
                audit.inventory_portable(portable)


if __name__ == "__main__":
    unittest.main(verbosity=2)
