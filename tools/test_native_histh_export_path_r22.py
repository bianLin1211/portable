import importlib.util
from pathlib import Path
import unittest

TOOL = Path(__file__).with_name("audit_native_histh_export_path_r22.py")
SPEC = importlib.util.spec_from_file_location("histh_export_path_r22", TOOL)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)
ROOT = Path(__file__).resolve().parents[2]


class HisthExportPathAuditTests(unittest.TestCase):
    def test_sparse_and_dense_peaks_tie_take_earliest_bin(self):
        self.assertEqual(
            MODULE.summarize_counts([0, 3, 0, 3, 1]),
            {"nonzero_bins": 3, "total": 7, "first_nonzero": 1,
             "last_nonzero": 4, "peak_bin": 1, "peak": 3},
        )
        self.assertEqual(MODULE.summarize_counts([0] * 256)["peak_bin"], None)

    def test_native_evidence_retains_sparse_and_dense_raw_shapes(self):
        raw = MODULE.inspect_raw(ROOT / "unified" / "baseline_fftraw.json")
        scheduled = raw["scheduled_id_summaries"]
        self.assertEqual([scheduled[str(i)]["nonzero_bins"] for i in (122, 123, 135, 136)],
                         [26, 24, 173, 24])
        self.assertEqual([scheduled[str(i)]["total"] for i in (122, 123, 135, 136)],
                         [9926, 16980, 9574, 10059])
        reports = MODULE.inspect_reports(ROOT / "zs" / "result")
        self.assertEqual(len(reports), 8)
        block = reports["sdk-sxt1"]["blocks"]
        self.assertEqual((block["VI_VAR_HIST_N_B0"]["0"]["total"],
                          block["VI_VAR_HIST_F_B0"]["1"]["total"]),
                         (354516, 370083))
        for report in reports.values():
            for values in report["blocks"].values():
                for series in values.values():
                    self.assertTrue(series["nonzero_bins"] >= 57)


if __name__ == "__main__":
    unittest.main()
