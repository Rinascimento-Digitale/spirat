"""Config flow for Spirat Climate (manual + mDNS zeroconf auto-discovery)."""

from __future__ import annotations

from typing import Any

import voluptuous as vol

from homeassistant import config_entries
from homeassistant.components.zeroconf import ZeroconfServiceInfo
from homeassistant.const import CONF_HOST, CONF_PORT
from homeassistant.helpers.aiohttp_client import async_get_clientsession

from .api import SpiratClient
from .const import DEFAULT_PORT, DOMAIN


class SpiratConfigFlow(config_entries.ConfigFlow, domain=DOMAIN):
    """Handle a config flow for Spirat."""

    VERSION = 1

    def __init__(self) -> None:
        self._discovered_host: str | None = None
        self._discovered_port: int = DEFAULT_PORT
        self._discovered_id: str | None = None

    async def async_step_zeroconf(self, discovery_info: ZeroconfServiceInfo):
        """Handle automatic mDNS discovery of _spirat._tcp.local."""
        host = str(discovery_info.host)
        port = int(discovery_info.port or DEFAULT_PORT)
        try:
            info = await SpiratClient(host, async_get_clientsession(self.hass), port).get_info()
        except Exception:
            return self.async_abort(reason="cannot_connect")

        device_id = str(info.get("device_id") or discovery_info.hostname.rstrip("."))
        await self.async_set_unique_id(device_id)
        self._abort_if_unique_id_configured(updates={CONF_HOST: host, CONF_PORT: port})

        self._discovered_host = host
        self._discovered_port = port
        self._discovered_id = device_id
        self.context["title_placeholders"] = {"name": device_id}
        return await self.async_step_zeroconf_confirm()

    async def async_step_zeroconf_confirm(self, user_input: dict[str, Any] | None = None):
        """Confirm adding a discovered Spirat controller."""
        if user_input is not None and self._discovered_host and self._discovered_id:
            return self.async_create_entry(
                title=self._discovered_id,
                data={CONF_HOST: self._discovered_host, CONF_PORT: self._discovered_port},
            )
        return self.async_show_form(
            step_id="zeroconf_confirm",
            description_placeholders={"name": self._discovered_id or "Spirat"},
        )

    async def async_step_user(self, user_input: dict[str, Any] | None = None):
        """Handle manual IP/hostname entry."""
        errors: dict[str, str] = {}
        if user_input is not None:
            host = user_input[CONF_HOST]
            port = user_input.get(CONF_PORT, DEFAULT_PORT)
            try:
                info = await SpiratClient(host, async_get_clientsession(self.hass), port).get_info()
            except Exception:
                errors["base"] = "cannot_connect"
            else:
                device_id = str(info.get("device_id", host))
                await self.async_set_unique_id(device_id)
                self._abort_if_unique_id_configured(updates={CONF_HOST: host, CONF_PORT: port})
                return self.async_create_entry(
                    title=device_id,
                    data={CONF_HOST: host, CONF_PORT: port},
                )

        schema = vol.Schema(
            {
                vol.Required(CONF_HOST): str,
                vol.Optional(CONF_PORT, default=DEFAULT_PORT): int,
            }
        )
        return self.async_show_form(step_id="user", data_schema=schema, errors=errors)
