"""Self-tests for verify.py's result reconciliation. Run: python3 -m unittest discover -s scripts/dev/tests -v"""

from __future__ import annotations

import contextlib
import io
import json
import sys
import tempfile
import threading
import time
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import verify  # noqa: E402

FINISHED = "********* Start testing of tst *********\nPASS   : tst::a()\n********* Finished testing of tst *********\n"


# The element layout QXmlTestLogger (Qt 6.12 libQt6Test) writes for `-o file,xml`.
def qtest_xml(functions: list[tuple[str, list[str]]], close: bool = True) -> str:
    body = ['<?xml version="1.0" encoding="UTF-8"?>', '<TestCase name="tst">',
            "<Environment><QtVersion>6.12.1</QtVersion><QTestVersion>6.12.1</QTestVersion></Environment>"]
    for name, incidents in functions:
        body.append(f'  <TestFunction name="{name}">')
        body += incidents
        body.append('    <Duration msecs="1.5"/>')
        body.append("  </TestFunction>")
    if close:
        body += ['  <Duration msecs="9"/>', "</TestCase>"]
    return "\n".join(body)


def incident(kind: str, tag: str = "", desc: str = "") -> str:
    inner = (f"<DataTag><![CDATA[{tag}]]></DataTag>" if tag else "") + \
            (f"<Description><![CDATA[{desc}]]></Description>" if desc else "")
    return f'<Incident type="{kind}" file="t.cpp" line="1">{inner}</Incident>' if inner else \
           f'<Incident type="{kind}" file="" line="0" />'


def green(extra: list[tuple[str, list[str]]] = ()) -> str:
    return qtest_xml([("initTestCase", [incident("pass")]), ("a", [incident("pass")]), *extra,
                      ("cleanupTestCase", [incident("pass")])])


def reconcile(code, xml, txt=FINISHED, unsupported=(), mandatory=(), case=None):
    results, problems = verify.reconcile_qtest("S", code, xml, txt, list(unsupported), list(mandatory), case)
    return results, problems, verify.exit_code_for(problems)


def kinds(problems):
    return {p["kind"] for p in problems}


class Reconcile(unittest.TestCase):
    def test_green_run_passes(self):
        results, problems, code = reconcile(0, green([("rows", [incident("pass", "r1"), incident("pass", "r2")])]))
        self.assertEqual(code, verify.OK, problems)
        self.assertIn("rows:r2", {r["id"] for r in results})

    def test_empty_selection(self):
        _, problems, code = reconcile(0, qtest_xml([("initTestCase", [incident("pass")]),
                                                    ("cleanupTestCase", [incident("pass")])]), case="nope")
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("empty-selection", kinds(problems))

    def test_failed_process_with_green_xml(self):
        _, problems, code = reconcile(139, green())
        self.assertEqual(code, verify.FAILED)
        self.assertIn("failed-process-green-xml", kinds(problems))

    def test_missing_report(self):
        _, problems, code = reconcile(0, None)
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("missing-report", kinds(problems))

    def test_truncated_xml_and_output(self):
        xml = qtest_xml([("initTestCase", [incident("pass")]), ("a", [])], close=False)
        _, problems, code = reconcile(0, xml, txt="********* Start testing of tst *********\n")
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertEqual({"truncated-report", "truncated-output"}, kinds(problems))

    def test_crash_with_truncated_xml_is_a_failure(self):
        xml = qtest_xml([("initTestCase", [incident("pass")])], close=False)
        _, problems, code = reconcile(-11, xml, txt="")
        self.assertEqual(code, verify.FAILED)
        self.assertIn("truncated-report", kinds(problems))

    def test_unexpected_qskip(self):
        _, problems, code = reconcile(0, green([("audio", [incident("skip", desc="no audio output device")])]))
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("unexpected-skip", kinds(problems))

    def test_declared_unsupported_is_the_only_passing_skip(self):
        declared = [{"suite": "S", "case": "audio", "reason": "no audio stack on this platform"}]
        results, problems, code = reconcile(0, green([("audio", [incident("skip", desc="no device")])]), unsupported=declared)
        self.assertEqual(code, verify.OK, problems)
        audio = next(r for r in results if r["function"] == "audio")
        self.assertEqual(audio["outcome"], "unsupported")
        self.assertEqual(audio["declaredReason"], "no audio stack on this platform")

        undeclared = [{"suite": "S", "case": "audio", "reason": ""}]
        _, _, code = reconcile(0, green([("audio", [incident("skip")])]), unsupported=undeclared)
        self.assertEqual(code, verify.INCOMPLETE, "an entry without a reason does not declare anything")

    def test_duplicate_result(self):
        _, problems, code = reconcile(0, green([("rows", [incident("pass", "r1"), incident("pass", "r1")])]))
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("duplicate-result", kinds(problems))

    def test_duplicate_keeps_the_failure(self):
        _, problems, code = reconcile(1, green([("rows", [incident("pass", "r1"), incident("fail", "r1", "cleanup")])]))
        self.assertEqual(code, verify.FAILED)
        self.assertTrue({"duplicate-result", "failed"} <= kinds(problems))

    def test_xfail_then_pass_is_one_result(self):
        results, problems, code = reconcile(0, green([("known", [incident("xfail", desc="bug"), incident("pass")])]))
        self.assertEqual(code, verify.OK, problems)
        self.assertEqual(next(r for r in results if r["function"] == "known")["outcome"], "xfail")

    def test_init_test_case_failure_fails_the_suite(self):
        xml = qtest_xml([("initTestCase", [incident("fail", desc="no fixture")]), ("cleanupTestCase", [incident("pass")])])
        _, problems, code = reconcile(1, xml)
        self.assertEqual(code, verify.FAILED)
        fail = next(p for p in problems if p["kind"] == "failed")
        self.assertIn("initTestCase failed", fail["detail"])
        self.assertNotIn("empty-selection", kinds(problems))

    def test_failure_with_zero_exit(self):
        _, problems, code = reconcile(0, green([("b", [incident("fail", desc="x")])]))
        self.assertEqual(code, verify.FAILED)
        self.assertIn("green-process-failed-xml", kinds(problems))

    def test_missing_mandatory_entry_point(self):
        _, problems, code = reconcile(0, green(), mandatory=["mustRun"])
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("missing-entry-point", kinds(problems))


INVENTORY = {"kind": "ctestInfo", "version": {"major": 1, "minor": 0}, "tests": [
    {"name": "Json", "command": ["/b/tests/tst_json"], "properties": [
        {"name": "LABELS", "value": ["qtest"]}, {"name": "WORKING_DIRECTORY", "value": "/b/tests"}]},
    {"name": "Translations", "command": ["cmake", "-P", "x.cmake"], "properties": []},
    {"name": "Playback", "properties": [{"name": "ENVIRONMENT", "value": ["QT_QPA_PLATFORM=offscreen"]}]},
]}


class Selection(unittest.TestCase):
    def setUp(self):
        self.inv = verify.parse_inventory(INVENTORY)

    def test_inventory(self):
        self.assertEqual(self.inv["Json"]["labels"], ["qtest"])
        self.assertIsNone(self.inv["Playback"]["command"])
        self.assertEqual(self.inv["Playback"]["env"], ["QT_QPA_PLATFORM=offscreen"])

    def test_missing_required_registration(self):
        with self.assertRaisesRegex(verify.SelectionError, "required suite not registered: Manip"):
            verify.select_suites(self.inv, [], ["Json", "Manip"])

    def test_empty_profile(self):
        with self.assertRaisesRegex(verify.SelectionError, "empty selection"):
            verify.select_suites(self.inv, [], [])

    def test_invalid_filter_lists_alternatives(self):
        with self.assertRaises(verify.SelectionError) as e:
            verify.select_suites(self.inv, ["Jsonn"], ["Json"])
        self.assertIn("unknown --suite: Jsonn", str(e.exception))
        self.assertIn("valid suites: Json, Playback, Translations", str(e.exception))

    def test_invalid_filter_exits_2(self):
        err = io.StringIO()
        with mock.patch.object(verify, "resolve_config", return_value=({}, False, "Debug")), \
             mock.patch.object(verify, "load_inventory", return_value=self.inv), \
             mock.patch.object(verify, "load_targets", return_value={"tests": {}, "sources": {}}), \
             contextlib.redirect_stderr(err):
            code = verify.main(["quick", "--build-dir", "/nonexistent", "--suite", "Nope"])
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("valid suites: Json, Playback, Translations", err.getvalue())

    def run_case(self, case: str) -> tuple[int, list, str]:
        """verify.py quick --suite Json --case <case> with the build and QtTest process mocked out."""
        ran = []

        def fake_run(name, info, selected, out_dir):
            ran.append(selected)
            return 0, green(), FINISHED, 0.1

        err = io.StringIO()
        with tempfile.TemporaryDirectory() as build, \
             mock.patch.object(verify, "resolve_config", return_value=({}, False, "Debug")), \
             mock.patch.object(verify, "load_inventory", return_value=self.inv), \
             mock.patch.object(verify, "load_targets", return_value={"tests": {}, "sources": {}}), \
             mock.patch.object(verify, "qtest_functions", return_value=["initTestCase", "a", "cleanupTestCase"]), \
             mock.patch.object(verify, "run_qtest", side_effect=fake_run), \
             mock.patch.object(verify, "environment", return_value={}), \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
            code = verify.main(["quick", "--build-dir", build, "--suite", "Json", "--no-build", "--case", case])
        return code, ran, err.getvalue()

    def test_case_accepts_a_data_row(self):
        code, ran, err = self.run_case("a:row 1")
        self.assertEqual(code, verify.OK, err)
        self.assertEqual(ran, ["a:row 1"])

    def test_case_checks_the_function_of_a_data_row(self):
        code, ran, err = self.run_case("b:row 1")
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertEqual(ran, [])
        self.assertIn("Json has no test function b", err)

    def test_replay_keeps_the_data_row(self):
        args = types.SimpleNamespace(build_dir="b", config=None)
        self.assertIn("--case 'a:row 1'", verify.replay(args, "Json", "a:row 1"))


class Scheduler(unittest.TestCase):
    @staticmethod
    def inventory(spec: dict[str, tuple[list[str], int]]) -> dict:
        return {n: {"locks": locks, "processors": procs} for n, (locks, procs) in spec.items()}

    def run_tracked(self, inv: dict, jobs: int, hold=None) -> tuple[dict, list[set[str]]]:
        """Runs every suite, recording the set of suites active whenever one starts."""
        active: set[str] = set()
        snapshots: list[set[str]] = []
        guard = threading.Lock()

        def run_one(n):
            with guard:
                active.add(n)
                snapshots.append(set(active))
            try:
                (hold or (lambda _: time.sleep(0.02)))(n)
            finally:
                with guard:
                    active.discard(n)
            return f"ran {n}"

        return verify.run_scheduled(list(inv), inv, jobs, run_one), snapshots

    def test_parses_lock_and_processor_properties(self):
        inv = verify.parse_inventory({"tests": [{"name": "Engine", "command": ["tst_engine"], "properties": [
            {"name": "RESOURCE_LOCK", "value": ["gpu", "drift_profile"]}, {"name": "PROCESSORS", "value": 2},
            {"name": "LABELS", "value": ["qtest"]}]}]})
        self.assertEqual(inv["Engine"]["locks"], ["gpu", "drift_profile"])
        self.assertEqual(inv["Engine"]["processors"], 2)
        self.assertEqual(inv["Engine"]["unhandled"], [])

    def test_unlocked_suites_overlap(self):
        # Both must be inside run_one at once to pass the barrier.
        barrier = threading.Barrier(2, timeout=5)
        results, _ = self.run_tracked(self.inventory({"A": ([], 1), "B": ([], 1)}), 2, lambda _: barrier.wait())
        self.assertEqual(results, {"A": "ran A", "B": "ran B"})

    def test_shared_lock_never_overlaps(self):
        inv = self.inventory({"Gl1": (["gpu"], 1), "Gl2": (["gpu"], 1), "Gl3": (["gpu", "drift_profile"], 1),
                              "Pure": ([], 1), "Prof": (["drift_profile"], 1)})
        results, snapshots = self.run_tracked(inv, 4)
        self.assertEqual(set(results), set(inv))
        for snap in snapshots:
            self.assertLessEqual(len(snap & {"Gl1", "Gl2", "Gl3"}), 1, snap)
            self.assertLessEqual(len(snap & {"Gl3", "Prof"}), 1, snap)

    def test_processors_count_against_jobs(self):
        inv = self.inventory({"Enc1": ([], 2), "Enc2": ([], 2), "Pure": ([], 1)})
        _, snapshots = self.run_tracked(inv, 3)
        for snap in snapshots:
            self.assertLessEqual(sum(inv[n]["processors"] for n in snap), 3, snap)

    def test_processors_above_jobs_still_run(self):
        results, snapshots = self.run_tracked(self.inventory({"Big": ([], 4), "Small": ([], 1)}), 2)
        self.assertEqual(set(results), {"Big", "Small"})
        self.assertNotIn({"Big", "Small"}, snapshots)

    def test_one_job_is_serial_and_ordered(self):
        inv = self.inventory({"C": ([], 1), "A": (["x"], 1), "B": ([], 2)})
        results, snapshots = self.run_tracked(inv, 1)
        self.assertEqual([s for s in snapshots], [{"C"}, {"A"}, {"B"}])
        self.assertEqual(set(results), {"A", "B", "C"})

    def test_failure_propagates(self):
        def boom(n):
            raise RuntimeError(f"{n} broke")
        with self.assertRaisesRegex(RuntimeError, "A broke"):
            verify.run_scheduled(["A"], self.inventory({"A": ([], 1)}), 2, boom)


class ChangedSelection(unittest.TestCase):
    targets = {
        "tests": {"Playback": "tst_playback", "Json": "tst_json", "Core": "tst_core", "Translations": None},
        "sources": {"tst_playback": ["tests/tst_playback.cpp", "src/playback/PlaybackClock.cpp"],
                    "tst_json": ["tests/tst_json.cpp"], "tst_core": ["tests/tst_core.cpp"]},
    }
    profile = ["Playback", "Json"]

    def test_test_source_selects_its_suite_only(self):
        names, reasons = verify.select_changed(["tests/tst_core.cpp"], self.targets, self.profile)
        self.assertEqual((names, reasons), (["Core"], []))

    def test_product_source_broadens_to_the_profile(self):
        names, reasons = verify.select_changed(["src/playback/PlaybackClock.cpp"], self.targets, self.profile)
        self.assertEqual(names, self.profile)
        self.assertIn("PlaybackClock.cpp", reasons[0])

    def test_mixed_change_keeps_the_affected_suite_and_the_profile(self):
        names, reasons = verify.select_changed(["tests/tst_core.cpp", "CMakeLists.txt"], self.targets, self.profile)
        self.assertEqual(names, ["Core", "Playback", "Json"])
        self.assertEqual(len(reasons), 1)

    def test_suite_targets(self):
        self.assertEqual(verify.suite_targets(self.targets, ["Playback", "Translations"]), (["tst_playback"], ["Translations"]))

    def test_pr_profile_refuses_changed(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), mock.patch.object(verify, "resolve_config", return_value=({}, False, None)), \
                mock.patch.object(verify, "load_inventory", return_value={"Json": {}}), \
                mock.patch.object(verify, "load_targets", return_value=self.targets):
            code = verify.main(["quick", "--build-dir", "/x", "--profile", "pr", "--changed", "HEAD"])
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("pr profile", err.getvalue())


class Ninja(unittest.TestCase):
    def test_last_session_only(self):
        log = "# ninja log v6\n" + "\n".join([
            "0\t5000\t1\told.o\taaa",
            "0\t100\t1\ta.o\th1",
            "50\t400\t1\tb.o\th2",
            "400\t900\t1\tlib.so\th3",
            "400\t900\t1\tlib.so.1\th3",
        ])
        t = verify.ninja_last_session(log)
        self.assertEqual(t["steps"], 3)
        self.assertEqual(t["wallMs"], 900)
        self.assertEqual(t["summedMs"], 100 + 350 + 500)
        self.assertEqual(t["slowest"][0], {"output": "lib.so", "ms": 500})

TS_HEAD = '<?xml version="1.0" encoding="utf-8"?>\n<TS version="2.1" language="vi"><context><name>C</name>'


def ts(*messages: str) -> str:
    return TS_HEAD + "".join(messages) + "</context></TS>"


def numerus(source: str, *forms: str) -> str:
    return (f'<message numerus="yes"><source>{source}</source><translation>'
            + "".join(f"<numerusform>{f}</numerusform>" for f in forms) + "</translation></message>")


class FileValidators(unittest.TestCase):
    """Each validator against a known-good and a deliberately invalid example."""

    @classmethod
    def setUpClass(cls):
        import jsonschema  # the verification venv: see verify.SETUP_HINT
        cls.ctx = {"jsonschema": jsonschema, "schemas": {}}

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)

    def run_on(self, validator: str, name: str, data: str | bytes) -> list[dict]:
        path = self.dir / name
        path.write_bytes(data.encode() if isinstance(data, str) else data)
        return verify.VALIDATORS[validator](path, self.ctx)

    def details(self, found):
        return " | ".join(p["detail"] for p in found)

    def test_json(self):
        self.assertEqual(self.run_on("json", "ok.json", '{"a": [1, 2.5, null]}'), [])
        for bad, why in (('{"a": 1, "a": 2}', "duplicate key 'a'"), ('{"a": NaN}', "nonfinite"),
                         ('{"a": Infinity}', "nonfinite"), ('{"a": 1,}', "Expecting"),
                         (b'{"a": "\xff"}', "utf-8")):
            self.assertIn(why, self.details(self.run_on("json", "bad.json", bad)))

    def test_json_schema(self):
        good = {"$schema": "https://json-schema.org/draft/2020-12/schema", "type": "object",
                "properties": {"c": {"$ref": "#/$defs/c"}}, "$defs": {"c": {"type": "string"}}}
        self.assertEqual(self.run_on("json-schema", "ok.schema.json", json.dumps(good)), [])
        remote = dict(good, properties={"c": {"$ref": "https://example.org/c.json"}})
        self.assertIn("non-local reference https://example.org/c.json",
                      self.details(self.run_on("json-schema", "remote.schema.json", json.dumps(remote))))
        invalid = dict(good, type="objekt")
        self.assertIn("invalid schema", self.details(self.run_on("json-schema", "invalid.schema.json", json.dumps(invalid))))
        draft7 = dict(good, **{"$schema": "http://json-schema.org/draft-07/schema#"})
        self.assertIn("Draft 2020-12", self.details(self.run_on("json-schema", "d7.schema.json", json.dumps(draft7))))

    def test_instance_against_schema(self):
        schema = self.dir / "s.json"
        schema.write_text(json.dumps({"$schema": "https://json-schema.org/draft/2020-12/schema", "type": "object",
                                      "additionalProperties": False, "properties": {"name": {"type": "string"}}}))
        (self.dir / "ok.json").write_text('{"name": "x"}')
        (self.dir / "bad.json").write_text('{"name": 1, "extra": true}')
        rule = {"pattern": "*.json", "validators": ["json"], "schema": "s.json"}
        with mock.patch.object(verify, "ROOT", self.dir):
            results = verify.check_files({"ok.json": rule, "bad.json": rule}, self.ctx)
        self.assertEqual(list(results), ["bad.json"])
        text = self.details(results["bad.json"])
        self.assertIn("'extra' was unexpected", text)
        self.assertIn("/name: 1 is not of type 'string'", text)

    def test_xml(self):
        self.assertEqual(self.run_on("xml", "ok.svg", '<svg xmlns="http://www.w3.org/2000/svg"><g/></svg>'), [])
        self.assertIn("not well-formed", self.details(self.run_on("xml", "bad.svg", "<svg><g></svg>")))

    def test_ts_placeholders(self):
        good = ts('<message><source>Open %1 of %2</source><translation>Mở %L1 / %2</translation></message>',
                  '<message><source>Gone %1</source><translation type="vanished">x</translation></message>',
                  '<message><source>Todo %1</source><translation type="unfinished"></translation></message>',
                  numerus("%n clips", "%n clip", "%Ln clips"))
        self.assertEqual(self.run_on("ts", "ok.ts", good), [])
        dropped = self.run_on("ts", "drop.ts", ts('<message><source>Open %1</source><translation>Mở</translation></message>'))
        self.assertEqual([(p["severity"], p["detail"]) for p in dropped],
                         [("error", "C: 'Open %1': translation 'Mở' drops %1")])
        added = self.run_on("ts", "add.ts", ts(numerus("+%n more", "+%1 mục nữa")))
        self.assertIn(("error", "C: '+%n more': translation '+%1 mục nữa' adds %1"),
                      [(p["severity"], p["detail"]) for p in added])
        plural = self.run_on("ts", "plural.ts", ts(numerus("%n clips", "one clip", "%n clips")))
        self.assertEqual([(p["severity"], p["kind"]) for p in plural], [("warning", "plural-omits-%n")])
        self.assertIn("not well-formed", self.details(self.run_on("ts", "broken.ts", TS_HEAD)))

    def test_magic(self):
        good = {"a.png": b"\x89PNG\r\n\x1a\n....", "a.webp": b"RIFF\0\0\0\0WEBPVP8 ", "a.wav": b"RIFF\0\0\0\0WAVEfmt ",
                "a.mp4": b"\0\0\0\x20ftypisom", "a.ico": b"\0\0\1\0\1\0", "a.icns": b"icns\0\0\0\0",
                "a.ttf": b"\0\1\0\0\0\x10"}
        for name, data in good.items():
            self.assertEqual(self.run_on("magic", name, data), [], name)
            self.assertIn("content is not", self.details(self.run_on("magic", "bad" + name[1:], b"<html>not media")), name)
        self.assertIn("no magic-byte signature", self.details(self.run_on("magic", "a.gif", b"GIF89a")))


class FileRegistry(unittest.TestCase):
    def test_glob(self):
        rx = verify.glob_regex("src/qml/**/*.qml")
        self.assertTrue(rx.match("src/qml/Main.qml"))
        self.assertTrue(rx.match("src/qml/a/b/C.qml"))
        self.assertFalse(rx.match("src/qml/a/C.qml.bak"))
        self.assertFalse(verify.glob_regex("effects/*/*.bin").match("effects/a/b/c.bin"))

    def test_first_rule_wins_and_unassigned_reported(self):
        rules = [{"pattern": "**/README.md", "class": "docs"}, {"pattern": "**/*.md", "validators": ["xml"]},
                 {"pattern": "**/*.json", "validators": ["json"]}]
        assigned, unassigned = verify.assign_files(["e/README.md", "e/x.md", "e/a.json", "e/shader.frag"], rules)
        self.assertEqual(assigned["e/README.md"]["class"], "docs")
        self.assertEqual(assigned["e/x.md"]["validators"], ["xml"])
        self.assertEqual(unassigned, ["e/shader.frag"])

    def test_policy_errors(self):
        errors = verify.check_file_policy({"rules": [
            {"pattern": "a", "validators": ["jsn"]}, {"pattern": "b", "class": "doc"},
            {"pattern": "c", "class": "docs", "loader": "X"}, {"pattern": "d", "validators": ["xml"], "schema": "s"},
            {"pattern": "e", "loader": "EffectShaders"}]})
        self.assertEqual(len(errors), 4, errors)

    def test_registry_is_valid(self):
        self.assertEqual(verify.check_file_policy(verify.load_policy()["files"]), [])

    def test_unassigned_file_is_incomplete(self):
        out = io.StringIO()
        policy = {"files": {"roots": ["r"], "rules": [{"pattern": "**/*.json", "validators": ["json"]}]}}
        with contextlib.redirect_stdout(out), mock.patch.object(verify, "load_policy", return_value=policy), \
                mock.patch.object(verify, "shipped_files", return_value=["r/new.bin"]):
            code = verify.main(["schemas"])
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("r/new.bin: no validator or class", out.getvalue())

    def test_missing_jsonschema_is_incomplete(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), mock.patch.dict(sys.modules, {"jsonschema": None}):
            code = verify.main(["schemas"])
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn(verify.SETUP_HINT, err.getvalue())


DRAFT = "https://json-schema.org/draft/2020-12/schema"
CLOSED = {"$schema": DRAFT, "type": "object", "additionalProperties": False,
          "properties": {"$schema": {"type": "string"}, "name": {"type": "string"}}}
TOOL = {"name": "add_text", "inputSchema": {"type": "object", "additionalProperties": False,
                                            "properties": {"text": {"type": "string"}}}}


def write_export(out: Path, project: dict | None = None, schema: dict = CLOSED, tools: list | None = None) -> Path:
    """A contractsexport output: <out>/sample.driftproj with project + track schemas, and mcp-tools.json."""
    folder = out / "sample.driftproj"
    (folder / ".drift" / "schema").mkdir(parents=True, exist_ok=True)
    (folder / "timeline" / "tracks").mkdir(parents=True, exist_ok=True)
    for kind in ("project", "track"):
        (folder / ".drift" / "schema" / f"{kind}.schema.json").write_text(json.dumps(schema))
    (folder / "project.json").write_text(json.dumps(
        project if project is not None else {"$schema": ".drift/schema/project.schema.json", "name": "p"}))
    (folder / "timeline" / "tracks" / "01.json").write_text(
        json.dumps({"$schema": "../../.drift/schema/track.schema.json", "name": "t"}))
    (out / "mcp-tools.json").write_text(json.dumps(tools if tools is not None else [TOOL]))
    return folder


class Contracts(unittest.TestCase):
    """The generated-contract validators, each against a known-good and a deliberately invalid export."""

    @classmethod
    def setUpClass(cls):
        import jsonschema
        cls.jsonschema = jsonschema

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name)
        self.ctx = {"jsonschema": self.jsonschema, "schemas": {}}

    def test_project_folder(self):
        folder = write_export(self.out)
        self.assertEqual(verify.project_folder_problems(folder, self.ctx), ({}, {"project", "track"}))

    def test_project_folder_rejects(self):
        for project, why in (({"$schema": ".drift/schema/project.schema.json", "name": "p", "extra": 1}, "'extra' was unexpected"),
                             ({"$schema": ".drift/schema/project.schema.json", "name": 3}, "/name: 3 is not of type"),
                             ({"name": "p"}, "no $schema"),
                             ({"$schema": "../elsewhere.schema.json", "name": "p"}, "is not a schema in")):
            with self.subTest(why=why):
                folder = write_export(self.out, project=project)
                problems, _ = verify.project_folder_problems(folder, {"jsonschema": self.jsonschema, "schemas": {}})
                self.assertIn(why, " | ".join(p["detail"] for p in problems["project.json"]))
        folder = write_export(self.out, schema=dict(CLOSED, type="objekt"))
        problems, _ = verify.project_folder_problems(folder, self.ctx)
        self.assertIn("invalid schema", problems[".drift/schema/track.schema.json"][0]["detail"])

    def test_mcp_tools(self):
        self.assertEqual(verify.mcp_tool_problems([TOOL, dict(TOOL, name="cut")], self.ctx), {})
        bad = {"name": "bad", "inputSchema": {"type": "object", "properties": {"a": {"type": 5}}}}
        remote = {"name": "remote", "inputSchema": {"type": "object", "properties": {"a": {"$ref": "https://x/y.json"}}}}
        found = verify.mcp_tool_problems([TOOL, TOOL, bad, remote, {"name": "none"}], self.ctx)
        self.assertEqual(found["mcp:add_text"][0]["detail"], "duplicate tool name")
        self.assertIn("invalid inputSchema", found["mcp:bad"][0]["detail"])
        self.assertIn("non-local reference https://x/y.json", found["mcp:remote"][0]["detail"])
        self.assertIn("not an object schema", found["mcp:none"][0]["detail"])
        self.assertIn("mcp-tools.json", verify.mcp_tool_problems([], self.ctx))

    def test_controls_catch_a_validator_that_accepts_everything(self):
        folder = write_export(self.out)
        self.assertEqual(verify.contract_controls(folder, [TOOL], self.ctx), [])
        open_schema = {k: v for k, v in CLOSED.items() if k != "additionalProperties"}
        folder = write_export(self.out / "open", schema=open_schema)
        self.assertEqual(verify.contract_controls(folder, [TOOL], self.ctx), ["project.json with an unknown key"])

    def run_contracts(self, export=None, returncode=0, exe=True, kinds=("project", "track")):
        build = self.out / ("build" if exe else "unbuilt")
        (build / "tests").mkdir(parents=True, exist_ok=True)
        if exe:
            (build / "tests" / ("contractsexport.exe" if sys.platform == "win32" else "contractsexport")).write_text("")

        def fake_run(cmd, **kw):
            if export:
                export(Path(cmd[1]))
            return types.SimpleNamespace(returncode=returncode, stderr="boom")

        out = io.StringIO()
        with contextlib.redirect_stdout(out), \
                mock.patch.object(verify.subprocess, "run", side_effect=fake_run) as run, \
                mock.patch.object(verify, "CONTRACT_SCHEMAS", set(kinds)):
            code = verify.main(["contracts", "--build-dir", str(build)])
        return code, out.getvalue(), run

    def test_cmd_ok(self):
        code, text, run = self.run_contracts(write_export)
        self.assertEqual(code, verify.OK, text)
        self.assertEqual(run.call_args.args[0][1], str(self.out / "build" / "contracts"))
        self.assertIn("4 project file(s) and 1 MCP tool schema(s) valid", text)

    def test_cmd_invalid_project_fails(self):
        code, text, _ = self.run_contracts(lambda out: write_export(
            out, project={"$schema": ".drift/schema/project.schema.json", "name": "p", "extra": 1}))
        self.assertEqual(code, verify.FAILED)
        self.assertIn("FAILED     project.json: /: Additional properties", text)

    def test_cmd_missing_kind_is_incomplete(self):
        code, text, _ = self.run_contracts(write_export, kinds=("project", "track", "sequence"))
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("the sample project uses no sequence.schema.json", text)

    def test_cmd_exporter_failure_and_missing_exporter(self):
        code, text, _ = self.run_contracts(returncode=3)
        self.assertEqual(code, verify.FAILED)
        self.assertIn("contractsexport exited 3", text)
        code, text, run = self.run_contracts(exe=False)
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("is not built", text)
        run.assert_not_called()

    def test_cmd_no_export_reads_existing_dir(self):
        write_export(self.out / "elsewhere")
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(verify.subprocess, "run") as run, \
                mock.patch.object(verify, "CONTRACT_SCHEMAS", {"project", "track"}):
            code = verify.main(["contracts", "--no-export", "--export-dir", str(self.out / "elsewhere")])
        self.assertEqual(code, verify.OK, out.getvalue())
        run.assert_not_called()


class Memory(unittest.TestCase):
    CLEAN = "PASS   : tst::a()\nAddressSanitizer exit stats:\nStats: 0M malloced\n"
    LEAK = ("=================================================================\n"
            "==4242==ERROR: LeakSanitizer: detected memory leaks\n\n"
            "Direct leak of 24 byte(s) in 1 object(s) allocated from:\n")
    TABLE = ("-----------------------------------------------------\n"
             "Suppressions used:\n"
             "  count      bytes template\n"
             "      3        96 libQt6Qml.so\n"
             "      1         8 leak:not-a-real-entry\n"
             "-----------------------------------------------------\n")

    def check(self, code, log):
        problems = verify.sanitizer_problems("S", code, log)
        return kinds(problems), verify.memory_exit_code(problems)

    def test_clean_exit_with_leak_check_passes(self):
        self.assertEqual(self.check(0, self.CLEAN), (set(), verify.OK))

    def test_report_fails_even_after_abort(self):
        self.assertEqual(self.check(-6, self.LEAK), ({"sanitizer-report"}, verify.FAILED))
        self.assertEqual(self.check(23, self.CLEAN + self.LEAK), ({"sanitizer-report"}, verify.FAILED))

    def test_ubsan_runtime_error_is_a_report(self):
        log = "src/core/x.cpp:12:5: runtime error: signed integer overflow\n"
        self.assertEqual(self.check(1, log), ({"sanitizer-report"}, verify.FAILED))

    def test_signal_without_report_is_incomplete(self):
        self.assertEqual(self.check(-9, "PASS   : tst::a()\n"), ({"terminated"}, verify.INCOMPLETE))

    def test_timeout_without_report_is_incomplete(self):
        self.assertEqual(self.check(None, self.CLEAN), ({"terminated"}, verify.INCOMPLETE))

    def test_exit_without_asan_exit_handler_is_incomplete(self):
        self.assertEqual(self.check(0, "PASS   : tst::a()\n"), ({"no-leak-check"}, verify.INCOMPLETE))

    def test_missing_leak_check_outranks_a_test_failure(self):
        problems = [verify.problem("process-failed", "S", "exit code -9", failure=True),
                    *verify.sanitizer_problems("S", -9, "")]
        self.assertEqual(verify.memory_exit_code(problems), verify.INCOMPLETE)

    def test_test_failure_with_leak_check_fails(self):
        problems = [verify.problem("process-failed", "S", "exit code 1", failure=True),
                    *verify.sanitizer_problems("S", 1, self.CLEAN)]
        self.assertEqual(verify.memory_exit_code(problems), verify.FAILED)

    def test_suppressions_used_sums_tables(self):
        used = verify.suppressions_used("noise\n" + self.TABLE + "more\n" + self.TABLE)
        self.assertEqual(used, {"libQt6Qml.so": 6, "leak:not-a-real-entry": 2})
        self.assertEqual(verify.suppressions_used(self.CLEAN), {})

    def test_suppression_counts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "lsan.supp").write_text("# why\nleak:a\n\n  # indented comment\nleak:b\n")
            (root / "ubsan.supp").write_text("# none\n")
            (root / "tsan.supp").write_text("race:x\n")
            exact = {"sanitizers": {"lsanSuppressionCount": 2, "ubsanSuppressionCount": 0, "tsanSuppressionCount": 1}}
            self.assertEqual(verify.suppression_problems(exact, root), [])

            grew = {"sanitizers": {**exact["sanitizers"], "lsanSuppressionCount": 1}}
            problems = verify.suppression_problems(grew, root)
            self.assertEqual(kinds(problems), {"suppressions-grew"})
            self.assertEqual(verify.exit_code_for(problems), verify.FAILED)

            shrank = {"sanitizers": {**exact["sanitizers"], "tsanSuppressionCount": 2}}
            self.assertEqual(verify.exit_code_for(verify.suppression_problems(shrank, root)), verify.INCOMPLETE)

            missing = {"sanitizers": {"lsanSuppressionCount": 2}}
            self.assertEqual(kinds(verify.suppression_problems(missing, root)), {"suppression-policy"})

    def test_committed_suppression_counts_match(self):
        self.assertEqual(verify.suppression_problems(verify.load_policy()), [])

    def test_memory_refuses_a_build_without_asan(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "CMakeCache.txt").write_text("CMAKE_GENERATOR:INTERNAL=Ninja\nDRIFT_SANITIZE:STRING=thread\n")
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                code = verify.main(["memory", "--preset", "asan-ubsan", "--build-dir", tmp])
            self.assertEqual(code, verify.INCOMPLETE)
            self.assertIn("not an ASan build", err.getvalue())


ENCODERS = """Encoders:
 V..... = Video
 ------
 V....D libx264              libx264 H.264 (codec h264)
 V....D libx265              libx265 H.265 (codec hevc)
 A....D aac                  AAC (Advanced Audio Coding)
"""
DECODERS = """Decoders:
 ------
 VFS..D h264                 H.264 / AVC
 VFS..D hevc                 HEVC
 A....D aac                  AAC
"""


class Codecs(unittest.TestCase):
    def test_parse_names(self):
        self.assertEqual(verify.parse_codec_names(ENCODERS), {"libx264", "libx265", "aac"})

    def test_all_present(self):
        caps = verify.codec_capabilities({"encoders": ENCODERS, "decoders": DECODERS})
        self.assertEqual(caps["h264-encoder"], ["libx264"])
        self.assertEqual(caps["hevc-encoder"], ["libx265"])
        self.assertTrue(all(caps.values()))

    def test_capabilities_are_separate(self):
        caps = verify.codec_capabilities({"encoders": ENCODERS.replace("libx265", "libvpx"), "decoders": DECODERS})
        self.assertEqual(caps["hevc-encoder"], [])
        self.assertEqual(caps["h264-encoder"], ["libx264"])

    def test_hardware_hevc_counts(self):
        text = ENCODERS.replace("libx265", "hevc_vaapi")
        self.assertEqual(verify.codec_capabilities({"encoders": text, "decoders": DECODERS})["hevc-encoder"], ["hevc_vaapi"])

    def doctor(self, encoders, policy_unsupported=()):
        listings = {"-encoders": encoders, "-decoders": DECODERS}

        def fake_run(cmd, cwd=None):
            if cmd[0] in ("ffmpeg", "ffprobe") and "-version" in cmd:
                return "ffmpeg version 7"
            if cmd[0] == "ffmpeg":
                return listings[cmd[-1]]
            return None

        policy = {"unsupported": {verify.platform_key(): list(policy_unsupported)}, "profiles": {}}
        out = io.StringIO()
        with mock.patch.object(verify, "run_text", fake_run), mock.patch.object(verify, "load_policy", return_value=policy), \
                contextlib.redirect_stdout(out):
            code = verify.cmd_doctor(types.SimpleNamespace(build_dir="/nonexistent", profile="quick", config=None))
        return code, out.getvalue()

    def test_doctor_reports_each_capability(self):
        code, out = self.doctor(ENCODERS)
        self.assertIn("[ok  ] hevc-encoder: libx265", out)
        self.assertNotIn("FAIL] h264", out)

    def test_doctor_missing_capability_is_incomplete(self):
        code, out = self.doctor(ENCODERS.replace("libx265", "libvpx"))
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("[FAIL] hevc-encoder: missing from ffmpeg", out)

    def test_doctor_declared_unsupported_is_ok(self):
        entry = {"capability": "hevc-encoder", "reason": "no x265 on this host"}
        code, out = self.doctor(ENCODERS.replace("libx265", "libvpx"), [entry])
        self.assertIn("[ok  ] hevc-encoder: unsupported", out)
        self.assertNotIn("FAIL] hevc-encoder", out)

    def test_doctor_without_ffmpeg(self):
        with mock.patch.object(verify, "run_text", lambda cmd, cwd=None: None), \
                mock.patch.object(verify, "load_policy", return_value={"unsupported": {}}), \
                contextlib.redirect_stdout(io.StringIO()) as out:
            code = verify.cmd_doctor(types.SimpleNamespace(build_dir="/nonexistent", profile="quick", config=None))
        self.assertEqual(code, verify.INCOMPLETE)
        self.assertIn("[FAIL] ffmpeg: not on PATH", out.getvalue())
        self.assertIn("[FAIL] h264-encoder", out.getvalue())


class Ordering(unittest.TestCase):
    NAMES = ["A", "B", "C", "D", "E", "F"]

    def test_declared_and_reverse(self):
        self.assertEqual(verify.order_suites(self.NAMES, "declared", 0), self.NAMES)
        self.assertEqual(verify.order_suites(self.NAMES, "reverse", 0), self.NAMES[::-1])

    def test_shuffle_is_reproducible(self):
        a = verify.order_suites(self.NAMES, "shuffle", 7)
        self.assertEqual(a, verify.order_suites(self.NAMES, "shuffle", 7))
        self.assertEqual(sorted(a), self.NAMES)
        self.assertNotEqual(a, verify.order_suites(self.NAMES, "shuffle", 8))

    def test_replay_carries_order_seed_and_jobs(self):
        args = types.SimpleNamespace(build_dir="b", config=None, order="shuffle", seed=7, jobs=3)
        cmd = verify.replay(args, "Json", None)
        self.assertIn("--order shuffle --seed 7", cmd)
        self.assertIn("-j 3", cmd)

    def test_replay_default_has_no_order(self):
        args = types.SimpleNamespace(build_dir="b", config=None, order="declared", seed=0, jobs=1)
        self.assertNotIn("--order", verify.replay(args, "Json", None))


def fake_summary(outcomes: dict[str, str], status="passed", problems=()):
    return {"status": status, "problems": list(problems),
            "suites": [{"name": "S", "exitCode": 0, "results": [{"id": k, "outcome": v} for k, v in outcomes.items()]}]}


class Qualify(unittest.TestCase):
    def test_identical_runs_have_no_diff(self):
        a = verify.run_signature(fake_summary({"a": "pass", "b": "pass"}))
        b = verify.run_signature(fake_summary({"b": "pass", "a": "pass"}))
        self.assertEqual(verify.diff_signatures(a, b), [])

    def test_outcome_and_id_differences(self):
        a = verify.run_signature(fake_summary({"a": "pass", "b": "pass"}))
        b = verify.run_signature(fake_summary({"a": "fail", "c": "pass"}, status="failed"))
        diffs = "\n".join(verify.diff_signatures(a, b))
        self.assertIn("case S::a: pass -> fail", diffs)
        self.assertIn("case S::b: pass -> absent", diffs)
        self.assertIn("case S::c: absent -> pass", diffs)
        self.assertIn("status passed -> failed", diffs)

    def run_qualify(self, summaries, **kw):
        it = iter(summaries)
        seen = []

        def fake(args):
            seen.append((args.jobs, args.order, args.seed, args.no_build))
            s = next(it)
            return (0 if s["status"] == "passed" else 1), s

        args = types.SimpleNamespace(build_dir="b", profile="quick", config=None, suite=None, repeat=2, jobs=2,
                                     order=None, seed=1, no_build=False, **kw)
        out = io.StringIO()
        with mock.patch.object(verify, "run_quick", fake), contextlib.redirect_stdout(out):
            code = verify.cmd_qualify(args)
        return code, out.getvalue(), seen

    def test_matrix_and_stable(self):
        code, out, seen = self.run_qualify([fake_summary({"a": "pass"})] * 8)
        self.assertEqual(code, verify.OK)
        self.assertEqual([(j, o) for j, o, _, _ in seen], [(1, "declared"), (1, "shuffle"), (2, "declared"), (2, "shuffle")] * 2)
        self.assertEqual([nb for *_, nb in seen], [False] + [True] * 7)

    def test_difference_fails_and_is_reported(self):
        runs = [fake_summary({"a": "pass"})] * 5 + [fake_summary({"a": "fail"}, status="failed")] + [fake_summary({"a": "pass"})] * 2
        code, out, _ = self.run_qualify(runs)
        self.assertEqual(code, verify.FAILED)
        self.assertIn("DIFFERENCE repeat 2 jobs 1 order shuffle", out)

    def test_stable_failure_stays_visible(self):
        code, _, _ = self.run_qualify([fake_summary({"a": "fail"}, status="failed")] * 8)
        self.assertEqual(code, verify.FAILED)

    def test_rejects_serial_parallel_leg(self):
        args = types.SimpleNamespace(repeat=1, jobs=1, order=None)
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(verify.cmd_qualify(args), verify.INCOMPLETE)


class ProfileLanes(unittest.TestCase):
    def test_other_platform_is_incomplete(self):
        args = types.SimpleNamespace(platform="android")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertEqual(verify.cmd_pr(args), verify.INCOMPLETE)
            self.assertEqual(verify.cmd_full(args), verify.INCOMPLETE)
        self.assertIn("not implemented here", err.getvalue())

    def test_native_runs_the_profile_through_quick(self):
        for fn, profile in ((verify.cmd_pr, "pr"), (verify.cmd_full, "full")):
            args = types.SimpleNamespace(platform="native")
            with mock.patch.object(verify, "cmd_quick", return_value=0) as q:
                self.assertEqual(fn(args), 0)
            self.assertEqual((args.profile, args.suite, args.case, args.changed), (profile, None, None, None))
            q.assert_called_once_with(args)

    def test_full_profile_covers_every_classified_suite(self):
        policy = verify.load_policy()
        self.assertEqual(set(policy["profiles"]["full"]["requiredSuites"]), set(policy["parallel"]))


def report(platform="linux", profile="pr", commit="abc", status="passed", dirty=False):
    return {"platform": platform, "profile": profile, "commit": commit, "status": status, "dirty": dirty}


class Release(unittest.TestCase):
    REQ = [{"platform": "linux", "profile": "pr"}, {"platform": "windows", "profile": "pr"}]

    def check(self, reports, required=None):
        return verify.release_problems(reports, required or self.REQ)

    def test_all_good(self):
        self.assertEqual(self.check([report(), report("windows")]), ([], []))

    def test_missing_report(self):
        inc, fail = self.check([report()])
        self.assertEqual(inc, ["missing report: windows/pr"])

    def test_commit_mismatch(self):
        inc, _ = self.check([report(), report("windows", commit="def")])
        self.assertTrue(any(m.startswith("commits differ") for m in inc))

    def test_dirty(self):
        inc, _ = self.check([report(dirty=True), report("windows")])
        self.assertEqual(inc, ["linux/pr: report is from a dirty tree"])

    def test_incomplete_status(self):
        inc, fail = self.check([report(status="incomplete"), report("windows")])
        self.assertEqual((inc, fail), (["linux/pr: status incomplete"], []))

    def test_failed_status(self):
        inc, fail = self.check([report(status="failed"), report("windows")])
        self.assertEqual((inc, fail), ([], ["linux/pr: status failed"]))

    def test_extra_reports_are_ignored(self):
        self.assertEqual(self.check([report(), report("windows"), report("macos", commit="zzz", status="failed")]), ([], []))

    def run_release(self, docs, required):
        with tempfile.TemporaryDirectory() as d:
            for i, doc in enumerate(docs):
                sub = Path(d) / f"r{i}"
                sub.mkdir()
                (sub / "summary.json").write_text(doc if isinstance(doc, str) else json.dumps(doc))
            policy = {"release": {"requiredReports": required}}
            with mock.patch.object(verify, "load_policy", return_value=policy), \
                    contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                return verify.cmd_release(types.SimpleNamespace(reports=d))

    def test_exit_codes(self):
        req = [{"platform": "linux", "profile": "pr"}]
        self.assertEqual(self.run_release([report()], req), verify.OK)
        self.assertEqual(self.run_release([], req), verify.INCOMPLETE)
        self.assertEqual(self.run_release([report(status="failed")], req), verify.FAILED)
        self.assertEqual(self.run_release(["{not json"], req), verify.INCOMPLETE)

    def test_default_requires_linux_pr(self):
        self.assertEqual(verify.required_platforms({}), [{"platform": "linux", "profile": "pr"}])
        self.assertEqual(verify.required_platforms(verify.load_policy()), [{"platform": "linux", "profile": "pr"}])


if __name__ == "__main__":
    unittest.main()
