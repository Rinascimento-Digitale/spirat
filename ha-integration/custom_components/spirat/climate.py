"""Climate entity for Spirat."""

from __future__ import annotations

from typing import Any

from homeassistant.components.climate import (
    ClimateEntity,
    ClimateEntityFeature,
    HVACMode,
)
from homeassistant.config_entries import ConfigEntry
from homeassistant.const import ATTR_TEMPERATURE, UnitOfTemperature
from homeassistant.core import HomeAssistant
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
    async_add_entities([SpiratClimateEntity(data["coordinator"], data["client"], entry.entry_id)])


class SpiratClimateEntity(CoordinatorEntity, ClimateEntity):
    """Representation of a Spirat-controlled HVAC unit."""

    _attr_temperature_unit = UnitOfTemperature.CELSIUS
    _attr_min_temp = 16.0
    _attr_max_temp = 31.0
    _attr_target_temperature_step = 0.5
    _attr_hvac_modes = list(HA_TO_SPIRAT_MODE.keys())
    _attr_fan_modes = FAN_MODES
    _attr_swing_modes = SWING_MODES
    _attr_supported_features = (
        ClimateEntityFeature.TARGET_TEMPERATURE
        | ClimateEntityFeature.FAN_MODE
        | ClimateEntityFeature.SWING_MODE
    )

    def __init__(self, coordinator: Any, client: SpiratClient, entry_id: str) -> None:
        super().__init__(coordinator)
        self._client = client
        self._attr_unique_id = f"{entry_id}_climate"
        self._attr_name = f"Spirat {self._state.device_id}"

    @property
    def _state(self) -> SpiratState:
        return self.coordinator.data

    @property
    def available(self) -> bool:
        return super().available and self._state.connected

    @property
    def current_temperature(self) -> float | None:
        return self._state.room_temp_c

    @property
    def target_temperature(self) -> float | None:
        return self._state.target_temp_c

    @property
    def hvac_mode(self) -> HVACMode:
        return SPIRAT_TO_HA_MODE.get(self._state.mode, HVACMode.OFF)

    @property
    def fan_mode(self) -> str | None:
        return self._state.fan

    @property
    def swing_mode(self) -> str | None:
        return self._state.vane

    async def async_set_hvac_mode(self, hvac_mode: HVACMode) -> None:
        await self._client.send_command({"mode": HA_TO_SPIRAT_MODE[hvac_mode]})
        await self.coordinator.async_request_refresh()

    async def async_set_temperature(self, **kwargs: Any) -> None:
        if ATTR_TEMPERATURE in kwargs:
            await self._client.send_command({"target_temp_c": float(kwargs[ATTR_TEMPERATURE])})
            await self.coordinator.async_request_refresh()

    async def async_set_fan_mode(self, fan_mode: str) -> None:
        await self._client.send_command({"fan": fan_mode})
        await self.coordinator.async_request_refresh()

    async def async_set_swing_mode(self, swing_mode: str) -> None:
        await self._client.send_command({"vane": swing_mode})
        await self.coordinator.async_request_refresh()
