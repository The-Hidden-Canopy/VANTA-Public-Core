"""Local read-only public-source MCP stdio server. Python 3.11+, no dependencies."""
import contextlib
import io
import json
import os
from pathlib import Path
import stat
import sys

from upstream import verify_licenses, verify_manifest
import evidence
import interop

VERSION = "0.3.1"
PROTOCOLS = {"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"}
MAX_FILES = 10000
MAX_BYTES = 128 * 1024 * 1024
MAX_SINGLE = 16 * 1024 * 1024
MAX_REQUEST = 65536
def tool(name,description,properties=None,required=None):
    schema={"type":"object","properties":properties or {},"additionalProperties":False}
    if required: schema["required"]=required
    return {"name":name,"description":description,"inputSchema":schema,"annotations":{"readOnlyHint":True,"destructiveHint":False,"openWorldHint":False}}
RECEIPT_SHAPE={"type":"object","additionalProperties":False,"required":["schema","producer","operation","status","code","input_sha256","evidence","receipt_id"],"properties":{"schema":{"const":interop.RECEIPT_SCHEMA},"producer":{"enum":["cartographer","vanta-public-core"]},"operation":{"type":"string"},"status":{"const":"accepted"},"code":{"type":"string"},"input_sha256":{"type":"string","pattern":"^sha256:[0-9a-f]{64}$"},"evidence":{"type":"object"},"receipt_id":{"type":"string","pattern":"^sha256:[0-9a-f]{64}$"}}}
HANDOFF_SHAPE={"type":"object","additionalProperties":False,"required":["schema","producer","consumer","operation","input"],"properties":{"schema":{"const":interop.HANDOFF_SCHEMA},"producer":{"const":"cartographer"},"consumer":{"const":"vanta-public-core"},"operation":{"const":"asset.metadata.admit"},"input":{"type":"object"},"correlation_id":{"type":"string","pattern":"^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"}}}
TOOLS=[
    tool("verify_source_snapshot","Compare configured public source files to their review manifest; no build."),
    tool("verify_license_delivery","Check public legal delivery consistency; not a rights audit."),
    tool("inventory_public_packages","Read package counts reported by the public review manifest.",{"package":{"type":"string","enum":["all",*evidence.PACKAGES]}}),
    tool("inspect_headless_example_contract","Inspect hashed public example source and CMake acceptance markers; no execution."),
    tool("inspect_public_sdk_contract","Inspect declared public SDK target contract; no ABI claim."),
    tool("inspect_headless_example_output","Check caller-supplied public demo output consistency; never authenticates execution.",{"stdout":{"type":"string","maxLength":16000},"exit_code":{"type":"integer","minimum":-255,"maximum":255}},["stdout","exit_code"]),
    tool("plugin_capabilities","Read the shared versioned data-only interoperability capability manifest."),
    tool("create_evidence_handoff","Create metadata-only DASRE handoff from a successful VANTA common receipt; no files or commands.",{"receipt":RECEIPT_SHAPE,"correlation_id":{"type":"string","pattern":"^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"}},["receipt"]),
    tool("admit_asset_metadata_handoff","Inspect Cartographer asset metadata handoff. Does not load, render or admit meshes into runtime.",{"handoff":HANDOFF_SHAPE,"receipt":RECEIPT_SHAPE},["handoff"])
]
TOOL_NAMES={item["name"] for item in TOOLS}

def valid_arguments(name,args):
    if not isinstance(args,dict):return False
    if name=="create_evidence_handoff":return set(args).issubset({"receipt","correlation_id"}) and "receipt" in args and type(args["receipt"]) is dict
    if name=="admit_asset_metadata_handoff":return set(args).issubset({"handoff","receipt"}) and "handoff" in args and type(args["handoff"]) is dict and ("receipt" not in args or type(args["receipt"]) is dict)
    if name=="inventory_public_packages":return not (set(args)-{"package"}) and args.get("package","all") in ("all",*evidence.PACKAGES)
    if name=="inspect_headless_example_output":
        return set(args)=={"stdout","exit_code"} and isinstance(args["stdout"],str) and len(args["stdout"])<=16000 and type(args["exit_code"]) is int and -255<=args["exit_code"]<=255
    return args=={}


class ScopeError(ValueError):
    pass

def ordinary(path):
    st = path.lstat()
    if stat.S_ISLNK(st.st_mode) or (getattr(st, "st_file_attributes", 0) & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)):
        raise ScopeError("Symlink/reparse point rejected.")
    if not (stat.S_ISREG(st.st_mode) or stat.S_ISDIR(st.st_mode)):
        raise ScopeError("Nonordinary filesystem entry rejected.")
    return st

def configured_scope():
    # Portable Agent Plugins hosts select their subprocess environment.
    # Host-provided PLUGIN_DATA is the durable, owner-configurable path.
    raw_data=os.environ.get("PLUGIN_DATA","").strip()
    if raw_data:
        if os.name=="nt" and raw_data.startswith("\\\\?\\"):
            raw_data=raw_data[4:]
        data=Path(raw_data)
        if not data.is_absolute() or ".." in data.parts or str(data).startswith(("\\\\","//")):
            raise ScopeError("Host plugin data must be an ordinary absolute local directory.")
        for component in reversed((data,*data.parents)):
            ordinary(component)
        if not data.is_dir():
            raise ScopeError("Host plugin data directory unavailable.")
        config=data/"public-root.json"
        try:st=ordinary(config)
        except FileNotFoundError:raise ScopeError("Configure public-root.json in host PLUGIN_DATA with an explicitly trusted public checkout.")
        if not stat.S_ISREG(st.st_mode) or st.st_size>4096:
            raise ScopeError("Plugin scope configuration must be an ordinary bounded JSON file.")
        try:obj=json.loads(config.read_bytes())
        except (ValueError,UnicodeError,RecursionError):raise ScopeError("Invalid public-root.json configuration.")
        if type(obj) is not dict or set(obj)!={"schema","root"} or obj["schema"]!="vanta.public.scope.v1" or type(obj["root"]) is not str or not obj["root"].strip():
            raise ScopeError("Scope configuration must contain schema vanta.public.scope.v1 and an absolute root.")
        return obj["root"].strip()
    # Direct/manual MCP launches can explicitly pass the variable instead.
    raw=os.environ.get("VANTA_PUBLIC_ROOT","").strip()
    if not raw:
        raise ScopeError("Configure public-root.json in host PLUGIN_DATA, or explicitly set VANTA_PUBLIC_ROOT for a direct manual launch.")
    return raw

def scoped_root():
    raw=configured_scope()
    root = Path(raw)
    if not root.is_absolute():
        raise ScopeError("VANTA_PUBLIC_ROOT must be absolute.")
    # Do not canonicalize through links. Check each component and then require identity.
    if ".." in root.parts or root == Path(root.anchor) or str(root).startswith(("\\\\", "//")):
        raise ScopeError("Use a dedicated ordinary local checkout path.")
    for path in reversed((root, *root.parents)):
        ordinary(path)
    root = root.resolve(strict=True)
    if not root.is_dir():
        raise ScopeError("Public root is not a directory.")
    for name in ("REVIEW-MANIFEST.json", "LICENSE", "OPEN_CANOPY_CONTRACT.md", "ATTRIBUTION.md"):
        path = root / name
        if not stat.S_ISREG(ordinary(path).st_mode):
            raise ScopeError("Public snapshot marker missing or not ordinary.")
    # Ensure this is the public-core snapshot layout, and bound all traversal.
    for name in ("foundation", "sdk", "utilities", "runtime", "renderer"):
        if not stat.S_ISDIR(ordinary(root / name).st_mode):
            raise ScopeError("Public-core package layout missing.")
    count = 0
    total = 0
    pending = [root]
    while pending:
        directory = pending.pop()
        for path in directory.iterdir():
            st = ordinary(path)
            if directory == root and path.name == ".git":
                continue
            if path.name == ".git":
                raise ScopeError("Nested Git metadata rejected.")
            count += 1
            if count > MAX_FILES:
                raise ScopeError("Snapshot exceeds bounded entry count.")
            if stat.S_ISDIR(st.st_mode):
                pending.append(path)
            else:
                if st.st_size > MAX_SINGLE:
                    raise ScopeError("Snapshot includes a file above the size limit.")
                total += st.st_size
                if total > MAX_BYTES:
                    raise ScopeError("Snapshot exceeds the bounded byte budget.")
    return root

class LimitedText(io.StringIO):
    def write(self, value):
        if self.tell() < 16000:
            super().write(value[:16000-self.tell()])
        return len(value)

def result_text(payload, error=False):
    return {"content": [{"type": "text", "text": json.dumps(payload, ensure_ascii=True)}], "isError": error}

def interop_rejected(operation,code):
    body={"schema":interop.RECEIPT_SCHEMA,"producer":"vanta-public-core","operation":operation,"status":"rejected","code":code,"input_sha256":None,"evidence":None}
    return {**body,"receipt_id":interop.digest(body)}

def run_interop(name,args):
    try:
        if name=="plugin_capabilities":
            manifest=Path(__file__).resolve().parents[1]/"interop"/"capabilities.json"
            return result_text(json.loads(manifest.read_text(encoding="utf-8")))
        if name=="create_evidence_handoff":
            if args["receipt"].get("producer")!="vanta-public-core":interop.fail("UNSUPPORTED_PRODUCER","Expected VANTA metadata receipt.")
            return result_text(interop.make_handoff(args["receipt"],"dasre",args.get("correlation_id")))
        return result_text(interop.admit_cartographer_handoff(args["handoff"],args.get("receipt")))
    except interop.InteropError as exc:
        return result_text(interop_rejected("asset.metadata.admit" if name=="admit_asset_metadata_handoff" else "evidence.export",exc.code),True)
    except (OSError,ValueError,TypeError,KeyError,RecursionError):
        return result_text(interop_rejected("asset.metadata.admit" if name=="admit_asset_metadata_handoff" else "evidence.export","INVALID_SHAPE"),True)

def run_tool(name,args,id_):
    if name in {"plugin_capabilities","create_evidence_handoff","admit_asset_metadata_handoff"}:return run_interop(name,args)
    output=evidence.receipt(name,"verification")
    try:
        if name=="inspect_headless_example_output":
            output=evidence.inspect_headless_output(args["stdout"],args["exit_code"])
        else:
            root=scoped_root()
            if name=="inventory_public_packages": output=evidence.inventory(root,args.get("package","all"))
            elif name=="inspect_headless_example_contract":output=evidence.inspect_example_contract(root)
            elif name=="inspect_public_sdk_contract":output=evidence.inspect_sdk_contract(root)
            else:
                captured=LimitedText()
                with contextlib.redirect_stdout(captured),contextlib.redirect_stderr(captured):
                    status=verify_manifest.verify(root) if name=="verify_source_snapshot" else verify_licenses.verify(root)
                output["evidence"]={"exit_code":status,"messages":captured.getvalue(),"scope":"configured public checkout"}
                output["limitations"]=["Snapshot/legal delivery consistency, not compilation, runtime acceptance or rights clearance."]
                if status!=0:
                    output["status"]="failed";output["error"]={"code":"VERIFICATION_FAILED","message":"Public verifier returned nonzero status."}
    except ScopeError as exc:
        output["status"]="failed";output["error"]={"code":"SCOPE_REJECTED","message":str(exc)[:300]}
    except evidence.EvidenceError as exc:
        output["status"]="failed";output["error"]={"code":exc.code,"message":str(exc)}
    except (OSError,ValueError,KeyError,TypeError,AttributeError,OverflowError):
        output["status"]="failed";output["error"]={"code":"ARTIFACT_INVALID","message":"Configured public artifact is missing, malformed, or unreadable."}
    except Exception:
        output["status"]="failed";output["error"]={"code":"INTERNAL_FAILURE","message":"Verifier failed internally."}
    output["request_id"]=str(id_)[:64]
    if output["status"]=="ok":
        try:output["interop_receipt"]=interop.vanta_receipt(output)
        except interop.InteropError:output["interop_receipt"]=interop_rejected("public.evidence.describe","INVALID_RECEIPT")
    else:output["interop_receipt"]=interop_rejected("public.evidence.describe","LOCAL_RECEIPT_FAILED")
    return result_text(output,output["status"]!="ok")

def error(id_, code, message):
    return {"jsonrpc":"2.0","id":id_,"error":{"code":code,"message":message}}

def handle(req):
    if not isinstance(req, dict) or req.get("jsonrpc") != "2.0" or not isinstance(req.get("method"), str):
        return error(None,-32600,"Invalid request")
    if "id" not in req:
        return None
    id_ = req["id"]
    method = req["method"]
    params = req.get("params", {})
    if not isinstance(params, dict):
        return error(id_,-32602,"Invalid params")
    if method == "initialize":
        version = params.get("protocolVersion")
        selected = version if isinstance(version, str) and version in PROTOCOLS else "2025-11-25"
        result = {"protocolVersion":selected,"capabilities":{"tools":{"listChanged":False}},"serverInfo":{"name":"vanta-public-core","version":VERSION}}
    elif method == "ping":
        result = {}
    elif method == "tools/list":
        result = {"tools":TOOLS}
    elif method == "tools/call":
        name = params.get("name")
        args = params.get("arguments", {})
        if not isinstance(name,str) or name not in TOOL_NAMES or not valid_arguments(name,args):
            return error(id_,-32602,"Unknown tool or invalid arguments; paths and commands are not accepted.")
        result = run_tool(name,args,id_)
    else:
        return error(id_,-32601,"Method not found")
    return {"jsonrpc":"2.0","id":id_,"result":result}

def main():
    while True:
        line = sys.stdin.buffer.readline(MAX_REQUEST+1)
        if not line or len(line) > MAX_REQUEST:
            break
        try:
            req = json.loads(line)
            response = handle(req)
        except (ValueError, TypeError, RecursionError):
            response = error(None,-32700,"Parse error")
        if response is not None:
            print(json.dumps(response, ensure_ascii=True, separators=(",",":")), flush=True)

if __name__ == "__main__":
    main()
