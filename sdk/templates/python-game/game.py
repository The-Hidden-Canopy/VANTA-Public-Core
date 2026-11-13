"""Python-only VANTA gameplay module fixture."""


def on_start(payload: bytes) -> int:
    return 0 if payload == b"" else -1


def fixed_update(payload: bytes) -> int:
    return 0 if payload == b"" else -1


def on_event(payload: bytes) -> int:
    return 0 if payload == b"" else -1


def on_shutdown(payload: bytes) -> int:
    return 0 if payload == b"" else -1
