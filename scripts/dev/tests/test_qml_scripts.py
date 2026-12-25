"""Self-tests for the script side of the QML check (qmlrun.py, previews.py, smoke_load.py, verify.py qml).
Run: python3 -m unittest discover -s scripts/dev/tests -v"""

from __future__ import annotations

import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import previews  # noqa: E402
import qmlrun  # noqa: E402
import smoke_load  # noqa: E402
import verify  # noqa: E402

COMPLETE = {"kind": "complete", "exitCode": 0, "unexpected": 0}


def target(name: str, status: str = "passed", phase: str = "teardown") -> dict:
    return {"kind": "target", "target": name, "phase": phase, "status": status, "reason": ""}


def diagnostic(name: str, message: str, expected: bool = False) -> dict:
    return {"kind": "diagnostic", "source": "qml-engine", "severity": "warning", "message": message,
            "url": f"file:///x/{name}_Preview.qml", "line": 3, "column": 1, "target": name,
            "phase": "active", "expected": expected}


class Process(unittest.TestCase):
    def popen(self, communicate):
        proc = mock.Mock(pid=4242, returncode=None)
        proc.communicate.side_effect = communicate
        return proc

    def test_timeout_stops_the_process_and_reports_it(self):
        proc = self.popen([subprocess.TimeoutExpired("drift", 1), ("partial log", None)])

        def wait(timeout=None):
            proc.returncode = -signal.SIGTERM if hasattr(signal, "SIGTERM") else 1
            return proc.returncode
        proc.wait.side_effect = wait
        with mock.patch.object(qmlrun.subprocess, "Popen", return_value=proc), \
                mock.patch.object(qmlrun.os, "killpg", create=True) as killpg:
            result = qmlrun.run(["drift"], {}, 1)
        self.assertTrue(result.timed_out)
        self.assertEqual(result.output, "partial log")
        if qmlrun.os.name == "posix":
            killpg.assert_called_once_with(4242, signal.SIGTERM)
        else:
            proc.terminate.assert_called_once()
        self.assertIn("timed out and was killed", qmlrun.process_problems(result, [COMPLETE]))

    def test_stop_escalates_to_kill(self):
        proc = mock.Mock(pid=4242)
        proc.wait.side_effect = [subprocess.TimeoutExpired("drift", 5), -9]
        with mock.patch.object(qmlrun.os, "killpg", create=True) as killpg:
            qmlrun.stop(proc)
        if qmlrun.os.name == "posix":
            self.assertEqual([c.args[1] for c in killpg.call_args_list], [signal.SIGTERM, signal.SIGKILL])
        else:
            proc.kill.assert_called_once()

    def test_stop_tolerates_an_exited_group(self):
        proc = mock.Mock(pid=4242)
        proc.wait.return_value = 0
        with mock.patch.object(qmlrun.os, "killpg", create=True, side_effect=ProcessLookupError):
            qmlrun.stop(proc)

    def test_signal_death_is_a_failure(self):
        problems = qmlrun.process_problems(qmlrun.Run(-11, False, ""), [COMPLETE])
        self.assertEqual(problems, ["killed by SIGSEGV"])

    def test_missing_completion_is_a_failure(self):
        problems = qmlrun.process_problems(qmlrun.Run(0, False, ""), [target("A")])
        self.assertEqual(len(problems), 1)
        self.assertIn("no completion record", problems[0])

    def test_truncated_records_are_skipped(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "d.jsonl"
            path.write_text('{"kind": "target", "target": "A"}\n{"kind": "comp')
            self.assertEqual(qmlrun.read_records(path), [{"kind": "target", "target": "A"}])
            self.assertEqual(qmlrun.read_records(Path(tmp) / "missing.jsonl"), [])

    def test_find_binary_accepts_exe_and_app_bundle(self):
        for name in ("drift.exe", "drift.app/Contents/MacOS/drift"):
            with tempfile.TemporaryDirectory() as tmp:
                exe = Path(tmp) / name
                exe.parent.mkdir(parents=True, exist_ok=True)
                exe.write_text("")
                self.assertEqual(qmlrun.find_binary(tmp), (Path(tmp), exe))


class PreviewBatch(unittest.TestCase):
    def evaluate(self, code, records, names=("A", "B"), shots=(), load_only=False, timed_out=False):
        with tempfile.TemporaryDirectory() as tmp:
            for n in shots:
                (Path(tmp) / f"{n}.png").write_text("")
            return previews.evaluate_batch(list(names), qmlrun.Run(code, timed_out, ""), records, Path(tmp), load_only)

    def test_clean_batch_passes(self):
        errors, batch = self.evaluate(0, [target("A"), target("B"), COMPLETE], shots=("A", "B"))
        self.assertEqual((errors, batch), ({"A": [], "B": []}, []))

    def test_nonzero_exit_with_images_written_fails(self):
        errors, batch = self.evaluate(1, [target("A"), target("B"), COMPLETE], shots=("A", "B"))
        self.assertEqual(batch, ["exit code 1"])

    def test_one_failing_preview_fails_only_itself(self):
        records = [target("A"), target("B", "failed", "active"), diagnostic("B", "Binding loop detected"), COMPLETE]
        errors, batch = self.evaluate(1, records, shots=("A",))
        self.assertEqual(errors["A"], [])
        self.assertIn("Binding loop", errors["B"][0])
        self.assertEqual(batch, [])

    def test_signal_death_fails_the_batch(self):
        errors, batch = self.evaluate(-signal.SIGSEGV, [target("A")], shots=("A",))
        self.assertIn("killed by SIGSEGV", batch)
        self.assertTrue(any("no completion record" in p for p in batch))

    def test_timeout_fails_the_batch(self):
        _, batch = self.evaluate(-9, [], timed_out=True)
        self.assertIn("timed out and was killed", batch)

    def test_missing_completion_fails_even_with_exit_zero(self):
        _, batch = self.evaluate(0, [target("A"), target("B")], shots=("A", "B"))
        self.assertTrue(any("no completion record" in p for p in batch))

    def test_expected_diagnostic_does_not_fail(self):
        records = [target("A"), target("B"), diagnostic("A", "TypeError", expected=True), COMPLETE]
        errors, batch = self.evaluate(0, records, load_only=True)
        self.assertEqual((errors, batch), ({"A": [], "B": []}, []))

    def test_unattributed_diagnostic_fails_the_batch(self):
        records = [target("A"), target("B"), {**diagnostic("A", "TypeError"), "target": ""}, COMPLETE]
        _, batch = self.evaluate(1, records, load_only=True)
        self.assertEqual(len(batch), 1)

    def test_shot_mode_needs_the_image(self):
        errors, _ = self.evaluate(0, [target("A"), target("B"), COMPLETE], shots=("A",))
        self.assertEqual(errors["B"], ["no image written"])

    def test_batches_isolate_mock_data_fixtures(self):
        with tempfile.TemporaryDirectory() as tmp:
            mock_fixture = Path(tmp) / "M_Preview.qml"
            mock_fixture.write_text("PreviewMockData { id: mock }")
            plain = Path(tmp) / "P_Preview.qml"
            plain.write_text("Item {}")
            fixtures = {"M": mock_fixture, "P": plain, "Q": plain}
            self.assertEqual(previews.batches(["M", "P", "Q", "T"], fixtures, 2), [["P", "Q"], ["T"], ["M"]])

    def test_file_fixtures_are_named_like_drift_names_them(self):
        self.assertEqual(previews.target_name("/x/tests/qml-harness/BindingLoop_Preview.qml"), "BindingLoop")
        self.assertEqual(previews.target_name("EasingTile"), "EasingTile")


class Inventory(unittest.TestCase):
    def test_classification_and_policy_errors(self):
        policy = {"qml": {"parentScenarios": {"Row": "Panel", "Gone": "Panel", "Cell": "Nope"},
                          "nonvisual": {"Helper": "a QtObject with no visuals", "Blank": " "}}}
        rows, errors, demos = previews.inventory(["Panel", "DemoMain"], ["Panel", "Row", "Cell", "Helper", "Blank", "Bare"], policy)
        self.assertEqual(rows["Panel"]["class"], "fixture")
        self.assertEqual(rows["Row"]["class"], "parent-scenario")
        self.assertEqual(rows["Helper"]["class"], "nonvisual")
        self.assertEqual(rows["Bare"]["class"], "unclassified")
        self.assertEqual(demos, ["DemoMain"])
        self.assertEqual(len(errors), 3)  # Gone unknown, Cell's parent has no fixture, Blank has no reason

    def test_shipped_policy_is_valid(self):
        fixtures, types = previews.discover()
        _, errors, _ = previews.inventory(list(fixtures), types, verify.load_policy())
        self.assertEqual(errors, [])

    def test_harness_fixtures_exist(self):
        for case in verify.load_policy()["qml"]["harness"]:
            for f in case["files"]:
                self.assertTrue((verify.HARNESS_DIR / f).is_file(), f)


class Smoke(unittest.TestCase):
    def test_clean_run(self):
        result = smoke_load.evaluate(qmlrun.Run(0, False, ""), [target("Shell"), COMPLETE])
        self.assertEqual(result["status"], "ok")

    def test_offscreen_segv_is_a_failure(self):
        result = smoke_load.evaluate(qmlrun.Run(-signal.SIGSEGV, False, ""), [])
        self.assertEqual(result["status"], "failed")
        self.assertIn("killed by SIGSEGV", result["problems"])

    def test_stuck_shell_is_a_failure(self):
        records = [target("Shell", "failed", "active"),
                   {**diagnostic("Shell", "watchdog: stuck in phase active after 60 s"), "source": "harness"},
                   {**COMPLETE, "exitCode": 1}]
        result = smoke_load.evaluate(qmlrun.Run(1, False, ""), records)
        self.assertEqual(result["status"], "failed")
        self.assertEqual(result["phase"], "active")

    def test_unexplained_nonzero_exit_is_a_failure(self):
        result = smoke_load.evaluate(qmlrun.Run(3, False, ""), [target("Shell"), COMPLETE])
        self.assertEqual(result["problems"], ["exit code 3"])


class Harness(unittest.TestCase):
    def report(self, *statuses):
        return {"results": [{"status": s, "errors": ["boom"] if s == "fail" else []} for s in statuses]}

    def test_invalid_fixture_must_fail(self):
        case = {"name": "binding-loop", "files": ["B"], "expect": "fail"}
        self.assertEqual(verify.harness_problems(case, 1, self.report("fail"), ""), [])
        [p] = verify.harness_problems(case, 0, self.report("pass"), "")
        self.assertEqual((p["kind"], p["severity"]), ("harness-not-failing", "failure"))

    def test_failed_batch_must_fail(self):
        case = {"name": "failed-batch", "files": ["V", "B"], "expect": "fail"}
        self.assertEqual(verify.harness_problems(case, 1, self.report("pass", "fail"), ""), [])

    def test_missing_report_is_incomplete(self):
        case = {"name": "binding-loop", "files": ["B"], "expect": "fail"}
        [p] = verify.harness_problems(case, 1, None, "error: no drift binary")
        self.assertEqual(p["severity"], "incomplete")

    def test_valid_fixture_must_pass(self):
        case = {"name": "valid", "files": ["V"], "expect": "pass"}
        self.assertEqual(verify.harness_problems(case, 0, self.report("pass"), ""), [])
        self.assertEqual(len(verify.harness_problems(case, 1, self.report("fail"), "")), 1)


if __name__ == "__main__":
    unittest.main()
