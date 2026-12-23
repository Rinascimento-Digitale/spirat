"""Unit tests for the Spirat HA local API client."""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

_API_PATH = Path(__file__).resolve().parents[1] / "custom_components" / "spirat" / "api.py"
_SPEC = importlib.util.spec_from_file_location("spirat_api", _API_PATH)
assert _SPEC and _SPEC.loader
_MOD = importlib.util.module_from_spec(_SPEC)
sys.modules["spirat_api"] = _MOD
_SPEC.loader.exec_module(_MOD)
SpiratState = _MOD.SpiratState


def test_spirat_state_parsing() -> None:
    raw = {
        "device_id": "spirat-1a2b",
        "driver": "mitsubishi_cn105",
        "connected": True,
        "power": True,
        "mode": "cool",
        "target_temp_c": 23.5,
        "room_temp_c": 25.0,
        "fan": "medium",
        "vane": "swing",
    }
    st = SpiratState.from_dict(raw)
    assert st.device_id == "spirat-1a2b"
    assert st.driver == "mitsubishi_cn105"
    assert st.connected is True
    assert st.power is True
    assert st.mode == "cool"
    assert st.target_temp_c == 23.5
    assert st.room_temp_c == 25.0
    assert st.fan == "medium"
    assert st.vane == "swing"
