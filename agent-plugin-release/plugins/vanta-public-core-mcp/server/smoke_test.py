"""Transport/guard tests using synthetic ordinary files; does not modify real checkout."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from upstream.verify_manifest import package_statistics
import interop

SERVER = Path(__file__).with_name("main.py")
def call(root, name, arguments=None, plugin_data=None):
    env = dict(os.environ)
    env.pop("PLUGIN_DATA",None)
    if plugin_data is not None:env["PLUGIN_DATA"]=str(plugin_data)
    if root is None:
        env.pop("VANTA_PUBLIC_ROOT", None)
    else:
        env["VANTA_PUBLIC_ROOT"] = str(root)
    lines = [
        {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25"}},
        {"jsonrpc":"2.0","method":"notifications/initialized"},
        {"jsonrpc":"2.0","id":2,"method":"tools/list"},
        {"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":name,"arguments":arguments or {}}},
    ]
    p = subprocess.run([sys.executable,"-B",str(SERVER)],input="\n".join(map(json.dumps,lines))+"\n",text=True,capture_output=True,check=True,env=env,timeout=20)
    responses = [json.loads(line) for line in p.stdout.splitlines()]
    assert responses[0]["result"]["serverInfo"]["name"] == "vanta-public-core"
    assert len(responses[1]["result"]["tools"]) == 9
    assert not p.stderr
    return responses[-1]

def fixture(root):
    for pkg in ("foundation","sdk","utilities","runtime","renderer"):
        (root/pkg).mkdir()
        (root/pkg/"README.md").write_text("synthetic smoke fixture\n",encoding="utf-8")
    for name in ("LICENSE","OPEN_CANOPY_CONTRACT.md","ATTRIBUTION.md"):
        (root/name).write_text("synthetic smoke fixture\n",encoding="utf-8")
    records = {}
    for path in root.rglob("*"):
        if path.is_file():
            data = path.read_bytes()
            records[path.relative_to(root).as_posix()] = {"bytes":len(data),"sha256":hashlib.sha256(data).hexdigest(),"physical_lines":len(data.splitlines())}
    packages = package_statistics(records)
    lines = sum(r["physical_source_text_lines"] for r in packages.values())
    codes = sum(r["code_lines_including_tests"] for r in packages.values())
    manifest = {"files":records,"file_count_excluding_this_manifest":len(records),"packages":packages,"source_text_lines_including_tests_build_docs":lines,"code_lines_including_tests":codes,"gap_to_40000_source_text_lines":max(0,40000-lines)}
    (root/"REVIEW-MANIFEST.json").write_text(json.dumps(manifest),encoding="utf-8")

class Tests(unittest.TestCase):
    def test_missing_scope(self):
        self.assertTrue(call(None,"verify_source_snapshot")["result"]["isError"])
    def test_bad_args(self):
        self.assertEqual(call(None,"verify_source_snapshot",{"path":"outside"})["error"]["code"],-32602)
    def test_complete_and_tampered(self):
        with tempfile.TemporaryDirectory(prefix="vanta-plugin-fixture-") as tmp:
            root=Path(tmp)
            fixture(root)
            ok=call(root,"verify_source_snapshot")["result"]
            self.assertFalse(ok["isError"])
            self.assertEqual(json.loads(ok["content"][0]["text"])["status"],"ok")
            (root/"foundation"/"README.md").write_text("changed",encoding="utf-8")
            fail=call(root,"verify_source_snapshot")["result"]
            self.assertTrue(fail["isError"])
            self.assertIn("Content mismatch",json.loads(fail["content"][0]["text"])["evidence"]["messages"])
    def test_output_contract(self):
        sample=("Public core end-to-end example passed\n"
                "Platform-shaped input -> mapping -> 5 fixed ticks -> scene hierarchy -> FrameView -> CPU renderer -> RGBA16F\n"
                "Bright-pixel centroid: 25 -> 40 -> 45\n"
                "HDR red: 3; display checksums: 100 -> 200\n"
                "Release, pause, single-step, snapshot restore and missing-resource rejection checked.\n"
                "No window, filesystem output, GPU, network or private engine runtime used.\n")
        response=call(None,"inspect_headless_example_output",{"stdout":sample,"exit_code":0})["result"]
        self.assertFalse(response["isError"])
        payload=json.loads(response["content"][0]["text"])
        self.assertEqual(payload["evidence_kind"],"caller_supplied_output")
        self.assertIn("No process was executed",payload["limitations"][0])
        fail=call(None,"inspect_headless_example_output",{"stdout":sample.replace("25 -> 40 -> 45","25 -> 26 -> 27"),"exit_code":0})["result"]
        self.assertTrue(fail["isError"])
        self.assertEqual(json.loads(fail["content"][0]["text"])["error"]["code"],"EXAMPLE_EVIDENCE_INCOMPLETE")
    def test_bad_typed_argument(self):
        self.assertEqual(call(None,"inventory_public_packages",{"package":"../private"})["error"]["code"],-32602)
        self.assertEqual(call(None,"inspect_headless_example_output",{"stdout":"x","exit_code":True})["error"]["code"],-32602)
    def test_inventory_receipt(self):
        with tempfile.TemporaryDirectory(prefix="vanta-plugin-inventory-") as tmp:
            root=Path(tmp); fixture(root)
            response=call(root,"inventory_public_packages",{"package":"renderer"})["result"]
            self.assertFalse(response["isError"])
            payload=json.loads(response["content"][0]["text"])
            self.assertEqual(payload["evidence_kind"],"manifest_metadata")
            self.assertEqual(payload["evidence"]["packages"]["renderer"]["file_count"],1)
    def test_interop_vanta_export(self):
        with tempfile.TemporaryDirectory(prefix="vanta-plugin-interop-") as tmp:
            root=Path(tmp); fixture(root)
            response=call(root,"inventory_public_packages",{"package":"renderer"})["result"]
            payload=json.loads(response["content"][0]["text"])
            receipt=payload["interop_receipt"]
            self.assertEqual(receipt["evidence"]["contract_tier"],"experimental")
            handoff=call(None,"create_evidence_handoff",{"receipt":receipt,"correlation_id":"vanta-test"})["result"]
            self.assertFalse(handoff["isError"])
            doc=json.loads(handoff["content"][0]["text"])
            self.assertEqual(doc["consumer"],"dasre")
            self.assertEqual(doc["input"]["artifact_sha256"],interop.digest(receipt))
    def test_asset_admission(self):
        local={"schema":"cartographer.assets.receipt.v1","status":"ok","error":None,"operation":"convert","inputs":[{}],"outputs":[{}],"steps":[{}]}
        receipt=interop.cartographer_receipt(local,tier="experimental")
        handoff=interop.make_handoff(receipt,"vanta-public-core","asset-test")
        response=call(None,"admit_asset_metadata_handoff",{"handoff":handoff,"receipt":receipt})["result"]
        self.assertFalse(response["isError"])
        evidence=json.loads(response["content"][0]["text"])["evidence"]
        self.assertEqual(evidence["attachment_check"],"canonical_receipt_match")
        self.assertEqual(evidence["verification_scope"],"canonical_receipt_consistency_only")
        metadata=call(None,"admit_asset_metadata_handoff",{"handoff":handoff})["result"]
        self.assertFalse(metadata["isError"])
        self.assertEqual(json.loads(metadata["content"][0]["text"])["evidence"]["attachment_check"],"not_supplied")
        changed={**receipt,"receipt_id":"sha256:"+"0"*64}
        rejected=call(None,"admit_asset_metadata_handoff",{"handoff":handoff,"receipt":changed})["result"]
        self.assertTrue(rejected["isError"])
        payload=json.loads(rejected["content"][0]["text"])
        self.assertEqual(payload["status"],"rejected")
        self.assertIsNone(payload["evidence"])
        wrong={**handoff,"path":"unrequested"}
        self.assertTrue(call(None,"admit_asset_metadata_handoff",{"handoff":wrong})["result"]["isError"])
    def test_host_plugin_scope_file(self):
        with tempfile.TemporaryDirectory(prefix="vanta-plugin-data-") as tmp:
            parent=Path(tmp)
            root=parent/"public";root.mkdir();fixture(root)
            data=parent/"plugin-data";data.mkdir()
            missing=call(root,"verify_source_snapshot",plugin_data=data)["result"]
            self.assertTrue(missing["isError"])
            (data/"public-root.json").write_text(json.dumps({"schema":"vanta.public.scope.v1","root":str(root)}),encoding="utf-8")
            result=call(None,"verify_source_snapshot",plugin_data=data)["result"]
            self.assertFalse(result["isError"])
            (data/"public-root.json").write_text(json.dumps({"schema":"unknown","root":str(root)}),encoding="utf-8")
            invalid=call(root,"verify_source_snapshot",plugin_data=data)["result"]
            self.assertTrue(invalid["isError"])
    def test_invalid_scope(self):
        self.assertTrue(call(Path.cwd().anchor,"verify_source_snapshot")["result"]["isError"])

if __name__=="__main__":
    unittest.main()
