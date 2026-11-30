"""Read-only evidence contracts for actual VANTA Public Core documented interfaces."""
import hashlib
import json
import math
import re
from pathlib import Path

SCHEMA = "vanta.public.evidence.v1"
PACKAGES = ("foundation","sdk","utilities","ui","windows","formats","runtime","renderer","audio","examples/audio-renderer")
BASE_LIMIT = 16 * 1024 * 1024

class EvidenceError(Exception):
    def __init__(self, code, message):
        super().__init__(message); self.code=code

def sha(data):return hashlib.sha256(data).hexdigest()
def receipt(tool,kind,request_id=""):
    return {"schema":SCHEMA,"operation":tool,"request_id":request_id,"evidence_kind":kind,"status":"ok","error":None,"evidence":{},"limitations":[]}

def read_fixed(root,name):
    file=root/name
    if not file.is_file() or file.stat().st_size>BASE_LIMIT:
        raise EvidenceError("INPUT_MISSING","Expected public artifact missing or above limit.")
    data=file.read_bytes()
    return data,{"relative_path":name,"sha256":sha(data),"bytes":len(data)}

def inventory(root,package="all"):
    result=receipt("inventory_public_packages","manifest_metadata")
    data,pin=read_fixed(root,"REVIEW-MANIFEST.json")
    manifest=json.loads(data)
    packages=manifest.get("packages",{})
    if package!="all" and package not in PACKAGES:
        raise EvidenceError("INVALID_ARGUMENT","Unknown public package.")
    names=PACKAGES if package=="all" else (package,)
    selection={}
    for name in names:
        record=packages.get(name)
        if not isinstance(record,dict):
            raise EvidenceError("MANIFEST_INVALID","Expected package record absent.")
        keys=("file_count","physical_source_text_lines","code_lines_including_tests")
        if any(type(record.get(key)) is not int or not 0<=record[key]<=10**8 for key in keys):
            raise EvidenceError("MANIFEST_INVALID","Invalid public package count.")
        selection[name]={key:record[key] for key in keys}
    result["evidence"]={"manifest":pin,"packages":selection}
    result["limitations"]=["Manifest-reported counts are not verified by this operation. Use verify_source_snapshot to compare actual contents.","Physical line count is not executable LOC or production readiness."]
    return result

def inspect_example_contract(root):
    result=receipt("inspect_headless_example_contract","source_contract_inspection")
    source,pin=read_fixed(root,"examples/runtime-renderer/main.cpp")
    cmake,build_pin=read_fixed(root,"examples/runtime-renderer/CMakeLists.txt")
    source=source.decode("utf-8")
    cmake=cmake.decode("utf-8")
    # Exact contract markers from the public source; lexical recognition is not compilation.
    markers={
        "hierarchy":"scene must extract exactly its mesh-bearing child",
        "revision_pin":"render must consume the actual current scene revision",
        "hdr":"rendered texture must preserve HDR in binary16 storage",
        "single_press":"fixed steps must not duplicate the pressed edge",
        "pixel_motion":"scene movement must change actual pixels, not only metadata",
        "release":"released input must stop visual movement",
        "pause":"paused runtime advanced unexpectedly",
        "single_step":"single-step did not execute exactly once",
        "restore":"restored scene must produce the original image through the same renderer",
        "missing_resource":"missing resource must reject without replacing the completed image"
    }
    checks={key:value in source for key,value in markers.items()}
    build={"public_target":"target_link_libraries(vanta_public_core_demo PRIVATE VantaPublicCore::Core)" in cmake,"ctest_entry":"add_test(NAME public_core_end_to_end COMMAND vanta_public_core_demo)" in cmake}
    result["evidence"]={"source":pin,"cmake":build_pin,"source_contract_markers":checks,"build_contract_markers":build}
    if not all(checks.values()) or not all(build.values()):
        result["status"]="failed";result["error"]={"code":"CONTRACT_CHANGED","message":"One or more source or CMake acceptance markers differ."}
    result["limitations"]=["Lexical source and build contract inspection only.","No CMake configure, native execution, GPU, window, or private runtime.","Use a separately authorized build to generate execution evidence."]
    return result

def inspect_sdk_contract(root):
    result=receipt("inspect_public_sdk_contract","documented_interface_inspection")
    readme,pin=read_fixed(root,"README.md")
    text=readme.decode("utf-8")
    targets=["VantaPublicCore::Core","VantaFoundation::Foundation","VantaUtilities::Utilities","VantaUiModels::Models","VantaFormats::Formats","VantaPublicRuntime::Runtime","VantaPublicRenderer::Renderer"]
    declared={name:name in text for name in targets}
    result["evidence"]={"readme":pin,"documented_targets":declared}
    if not all(declared.values()):
        result["status"]="failed";result["error"]={"code":"CONTRACT_CHANGED","message":"Documented target set changed."}
    result["limitations"]=["README declarations only, not an ABI or compiled-link compatibility check.","Standalone Audio and examples/audio-renderer remain separate from Core aggregate.","No production renderer or private service host."]
    return result

def inspect_headless_output(stdout,exit_code):
    result=receipt("inspect_headless_example_output","caller_supplied_output")
    if type(exit_code) is not int or not -255<=exit_code<=255 or not isinstance(stdout,str) or len(stdout)>16000:
        raise EvidenceError("INVALID_ARGUMENT","Pass bounded text and an integer exit code.")
    normalized=stdout.replace("\r\n","\n")
    checks={
        "exit_code_zero":exit_code==0,
        "passed_banner":"Public core end-to-end example passed" in normalized.splitlines(),
        "bounded_pipeline":False,
        "centroids":False,
        "hdr_and_checksum":False,
        "acceptance_checks_reported":"Release, pause, single-step, snapshot restore and missing-resource rejection checked." in normalized.splitlines(),
        "scope_reported":"No window, filesystem output, GPU, network or private engine runtime used." in normalized.splitlines()
    }
    tick=re.search(r"^Platform-shaped input -> mapping -> (\d{1,3}) fixed ticks -> scene hierarchy -> FrameView -> CPU renderer -> RGBA16F$",normalized,re.M)
    checks["bounded_pipeline"]=bool(tick and int(tick.group(1))==5)
    number=r"([0-9]+(?:\.[0-9]+)?)"
    centroids=re.search(r"^Bright-pixel centroid: "+number+" -> "+number+" -> "+number+"$",normalized,re.M)
    hdr=re.search(r"^HDR red: "+number+r"; display checksums: (\d{1,20}) -> (\d{1,20})$",normalized,re.M)
    metrics={"ticks":int(tick.group(1)) if tick else None}
    if centroids:
        v=list(map(float,centroids.groups()))
        checks["centroids"]=all(math.isfinite(x) and 0<=x<=96 for x in v) and v[1]>v[0]+8 and v[2]>v[1]+2
        metrics["bright_pixel_centroid_x"]=v
    if hdr:
        h=float(hdr.group(1)); sums=list(map(int,hdr.groups()[1:]))
        checks["hdr_and_checksum"]=math.isfinite(h) and h>1 and all(0<=x<2**64 for x in sums) and sums[0]!=sums[1]
        metrics["hdr_red"]=h; metrics["display_checksums"]=sums
    result["evidence"]={"supplied_stdout_sha256":sha(normalized.encode("utf-8")),"reported_exit_code":exit_code,"checks":checks,"reported_metrics":metrics}
    if not all(checks.values()):
        result["status"]="failed";result["error"]={"code":"EXAMPLE_EVIDENCE_INCOMPLETE","message":"Caller-supplied output does not satisfy actual public demo's reported contract."}
    result["limitations"]=["No process was executed. This only checks consistency of caller-provided text and exit status; they may be fabricated.","Checksums are diagnostics, not independent cross-platform golden values.","No GPU or production engine acceptance."]
    return result
