"""Async local HTTP client for Spirat boards."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

try:
    from aiohttp import ClientTimeout

    _DEFAULT_TIMEOUT: Any = ClientTimeout(total=5)
except ImportError:  # pragma: no cover - standalone test env without aiohttp
    _DEFAULT_TIMEOUT = 5


@dataclass(slots=True)
class SpiratState:
    """Normalized state returned by /api/v1/state."""

    device_id: str
    driver: str
    connected: bool
    power: bool
    mode: str
    target_temp_c: float
    room_temp_c: float
    fan: str
    vane: str

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> SpiratState:
        return cls(
            device_id=str(data.get("device_id", "")),
            driver=str(data.get("driver", "unknown")),
            connected=bool(data.get("connected", False)),
            power=bool(data.get("power", False)),
            mode=str(data.get("mode", "off")),
            target_temp_c=float(data.get("target_temp_c", 22.0)),
            room_temp_c=float(data.get("room_temp_c", 22.0)),
            fan=str(data.get("fan", "auto")),
            vane=str(data.get("vane", "auto")),
        )


class SpiratClient:
    """Talks to a Spirat board directly over local LAN HTTP."""

    def __init__(self, host: str, session: Any, port: int = 80) -> None:
        self._base_url = f"http://{host}:{port}"
        self._session = session

    async def get_info(self) -> dict[str, Any]:
        async with self._session.get(
            f"{self._base_url}/api/v1/info", timeout=_DEFAULT_TIMEOUT
        ) as resp:
            resp.raise_for_status()
            return await resp.json()

    async def get_state(self) -> SpiratState:
        async with self._session.get(
            f"{self._base_url}/api/v1/state", timeout=_DEFAULT_TIMEOUT
        ) as resp:
            resp.raise_for_status()
            return SpiratState.from_dict(await resp.json())

    async def send_command(self, payload: dict[str, Any]) -> None:
        async with self._session.post(
            f"{self._base_url}/api/v1/command",
            json=payload,
            headers={"Content-Type": "application/json"},
            timeout=_DEFAULT_TIMEOUT,
        ) as resp:
            resp.raise_for_status()
