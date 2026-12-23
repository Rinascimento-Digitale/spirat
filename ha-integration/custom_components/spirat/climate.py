"""Climate entity for Spirat."""

from __future__ import annotations

from typing import Any

from homeassistant.components.climate import (
    ATTR_HVAC_MODE,
    ClimateEntity,
    ClimateEntityFeature,
    HVACMode,
)
from homeassistant.config_entries import ConfigEntry
from homeassistant.const import ATTR_TEMPERATURE, UnitOfTemperature
from homeassistant.core import HomeAssistant
from homeassistant.helpers.device_registry import DeviceInfo
from homeassistant.helpers.entity_platform import AddEntitiesCallback
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from .api import SpiratClient, SpiratState
from .const import DOMAIN

SPIRAT_TO_HA_MODE = {
    "off": HVACMode.OFF,
    "heat": HVACMode.HEAT,
    "dry": HVACMode.DRY,
    "cool": HVACMode.COOL,
    "fan_only": HVACMode.FAN_ONLY,
    "auto": HVACMode.HEAT_COOL,
}
HA_TO_SPIRAT_MODE = {v: k for k, v in SPIRAT_TO_HA_MODE.items()}

FAN_MODES = ["auto", "quiet", "low", "medium", "high", "turbo"]
SWING_MODES = ["auto", "1", "2", "3", "4", "5", "swing"]


async def async_setup_entry(
    hass: HomeAssistant,
    entry: ConfigEntry,
    async_add_entities: AddEntitiesCallback,
) -> None:
    data = hass.data[DOMAIN][entry.entry_id]
    async_add_entities([SpiratClimateEntity(data["coordinator"], data["client"], entry)])


class SpiratClimateEntity(CoordinatorEntity, ClimateEntity):
    """Representation of a Spirat-controlled HVAC unit."""

    _attr_has_entity_name = True
    _attr_name = None
    _enable_turn_on_off_backwards_compatibility = False
    _attr_temperature_unit = UnitOfTemperature.CELSIUS
    _attr_min_temp = 10.0
    _attr_max_temp = 32.0
    _attr_target_temperature_step = 0.5
    _attr_hvac_modes = list(HA_TO_SPIRAT_MODE.keys())
    _attr_fan_modes = FAN_MODES
    _attr_swing_modes = SWING_MODES
    _attr_supported_features = (
        ClimateEntityFeature.TARGET_TEMPERATURE
        | ClimateEntityFeature.FAN_MODE
        | ClimateEntityFeature.SWING_MODE
        | ClimateEntityFeature.TURN_ON
        | ClimateEntityFeature.TURN_OFF
    )

    def __init__(self, coordinator: Any, client: SpiratClient, entry: ConfigEntry) -> None:
        super().__init__(coordinator)
        self._client = client
        st = self._state
        dev_id = entry.unique_id or (st.device_id if st and st.device_id else entry.entry_id)
        self._attr_unique_id = f"{dev_id}_climate"
        self._attr_device_info = DeviceInfo(
            identifiers={(DOMAIN, dev_id)},
            name=f"Spirat ({dev_id})",
            manufacturer="Rinascimento Digitale",
            model=st.driver if st else "Universal HVAC Controller",
        )

    @property
    def _state(self) -> SpiratState | None:
        return self.coordinator.data

    @property
    def available(self) -> bool:
        st = self._state
        return super().available and st is not None and st.connected

    @property
    def current_temperature(self) -> float | None:
        return self._state.room_temp_c if self._state else None

    @property
    def target_temperature(self) -> float | None:
        return self._state.target_temp_c if self._state else None

    @property
    def hvac_mode(self) -> HVACMode:
        if not self._state:
            return HVACMode.OFF
        return SPIRAT_TO_HA_MODE.get(self._state.mode, HVACMode.OFF)

    @property
    def fan_mode(self) -> str | None:
        return self._state.fan if self._state else None

    @property
    def swing_mode(self) -> str | None:
        return self._state.vane if self._state else None

    async def async_turn_on(self) -> None:
        await self._client.send_command({"power": True})
        await self.coordinator.async_request_refresh()

    async def async_turn_off(self) -> None:
        await self._client.send_command({"power": False})
        await self.coordinator.async_request_refresh()

    async def async_set_hvac_mode(self, hvac_mode: HVACMode) -> None:
        await self._client.send_command({"mode": HA_TO_SPIRAT_MODE[hvac_mode]})
        await self.coordinator.async_request_refresh()

    async def async_set_temperature(self, **kwargs: Any) -> None:
        payload: dict[str, Any] = {}
        if ATTR_HVAC_MODE in kwargs and kwargs[ATTR_HVAC_MODE] in HA_TO_SPIRAT_MODE:
            payload["mode"] = HA_TO_SPIRAT_MODE[kwargs[ATTR_HVAC_MODE]]
        if ATTR_TEMPERATURE in kwargs:
            payload["target_temp_c"] = float(kwargs[ATTR_TEMPERATURE])
        if payload:
            await self._client.send_command(payload)
            await self.coordinator.async_request_refresh()

    async def async_set_fan_mode(self, fan_mode: str) -> None:
        await self._client.send_command({"fan": fan_mode})
        await self.coordinator.async_request_refresh()

    async def async_set_swing_mode(self, swing_mode: str) -> None:
        await self._client.send_command({"vane": swing_mode})
        await self.coordinator.async_request_refresh()
