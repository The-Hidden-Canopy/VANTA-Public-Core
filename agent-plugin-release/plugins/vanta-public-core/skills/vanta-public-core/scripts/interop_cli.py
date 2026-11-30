"""Data-only VANTA Public Core interoperability; no engine execution."""
import argparse
import json
from pathlib import Path
import sys
import interop
MAX_INPUT=65536
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation",choices=["capabilities","describe","handoff"])
    parser.add_argument("--correlation-id")
    args=parser.parse_args()
    try:
        if args.operation=="capabilities":
            data=json.loads((Path(__file__).resolve().parents[3]/"interop"/"capabilities.json").read_text(encoding="utf-8"))
        else:
            raw=sys.stdin.buffer.read(MAX_INPUT+1)
            if len(raw)>MAX_INPUT:interop.fail("INPUT_LIMIT","Input exceeds 64 KiB.")
            try:value=json.loads(raw)
            except (ValueError,UnicodeError,RecursionError):interop.fail("INVALID_JSON","Expected one bounded JSON object.")
            if args.operation=="describe":
                data=interop.vanta_receipt(value,force_experimental=True)
            else:
                if type(value) is not dict or value.get("producer")!="vanta-public-core":interop.fail("UNSUPPORTED_PRODUCER","Expected VANTA metadata receipt.")
                data=interop.make_handoff(value,"dasre",args.correlation_id)
        print(interop.canonical(data).decode("ascii"));return 0
    except (OSError,interop.InteropError) as exc:
        code=exc.code if isinstance(exc,interop.InteropError) else "IO_FAILURE"
        body={"schema":interop.RECEIPT_SCHEMA,"producer":"vanta-public-core","operation":"public.evidence.describe" if args.operation=="describe" else "evidence.export","status":"rejected","code":code,"input_sha256":None,"evidence":None}
        print(interop.canonical({**body,"receipt_id":interop.digest(body)}).decode("ascii"));return 1
if __name__=="__main__":raise SystemExit(main())
