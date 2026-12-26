// SPDX-FileCopyrightText: 2026 EmuCore Team
// SPDX-License-Identifier: GPL-3.0-or-later

package com.sbro.emucorex.ui.settings

import com.sbro.emucorex.core.LocalTvUiEnvironment
import android.content.Intent
import android.provider.Settings as AndroidSettings
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Gamepad
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.Public
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.viewmodel.compose.viewModel
import com.sbro.emucorex.R
import com.sbro.emucorex.core.utils.NetworkAdapterCollector
import com.sbro.emucorex.data.AppPreferences
import com.sbro.emucorex.network.InternetLinkError
import com.sbro.emucorex.network.InternetLinkSession
import com.sbro.emucorex.network.InternetLinkState
import com.sbro.emucorex.network.InternetLinkStatus
import com.sbro.emucorex.ui.common.skipGamepadTextFieldFocus
import com.sbro.emucorex.ui.theme.neon.neonShape
import com.sbro.emucorex.ui.theme.style.Button
import com.sbro.emucorex.ui.theme.style.OutlinedButton

/**
 * The Network tab: every multiplayer mode as sections of the settings list (it used to be a
 * screen of its own with tabs): online, local network, Internet Link, the guides, and the
 * advanced options. What a section shows depends on the mode chosen in it, decided here.
 */
internal fun SettingsListBuilder<SettingsTabEnv>.multiplayerTab() {
    section("network-overview", R.string.network_hub_title) {
        row("overview") { SettingsInlineNote(stringResource(R.string.network_overview_desc)) }
    }
    section("network-online", R.string.network_tab_online) {
        row("online-hint") { SettingsInlineNote(stringResource(R.string.network_online_beginner_hint)) }
        row(
            "online-enable",
            searchAs(R.string.settings_network_enable, R.string.settings_network_enable_desc, R.string.settings_network_enable_help)
        ) {
            val localLinkActive = uiState.dev9LocalLinkMode != AppPreferences.DEV9_LOCAL_LINK_OFF
            ToggleItem(
                icon = Icons.Rounded.Public,
                title = stringResource(R.string.settings_network_enable),
                subtitle = stringResource(R.string.settings_network_enable_desc),
                checked = uiState.dev9EthernetEnabled && !localLinkActive,
                onCheckedChange = { enabled ->
                    viewModel.setDev9LocalLinkMode(AppPreferences.DEV9_LOCAL_LINK_OFF)
                    viewModel.setDev9EthernetEnabled(enabled)
                },
                helpText = stringResource(R.string.settings_network_enable_help),
                onResetToDefault = {
                    viewModel.setDev9LocalLinkMode(AppPreferences.DEV9_LOCAL_LINK_OFF)
                    viewModel.setDev9EthernetEnabled(defaults.dev9EthernetEnabled)
                }
            )
        }
        row("online-api", searchAs(R.string.settings_network_api, R.string.settings_network_api_sockets)) {
            SettingsItem(
                icon = Icons.Rounded.Link,
                label = stringResource(R.string.settings_network_api),
                value = stringResource(R.string.settings_network_api_sockets),
                onClick = {}
            )
        }
        row("online-adapter", searchAs(R.string.settings_network_adapter, R.string.settings_network_adapter_help)) {
            val adapters = rememberNetworkAdapters(context)
            val devices = remember(adapters, uiState.dev9EthernetDevice) {
                buildList {
                    add("Auto" to "Auto")
                    adapters.forEach { adapter ->
                        add(adapter.name to "${adapter.displayName} (${adapter.name})")
                    }
                    if (uiState.dev9EthernetDevice != "Auto" && none { it.first == uiState.dev9EthernetDevice }) {
                        add(uiState.dev9EthernetDevice to uiState.dev9EthernetDevice)
                    }
                }.distinctBy { it.first }
            }
            ChoiceSection(
                title = stringResource(R.string.settings_network_adapter),
                options = devices.mapIndexed { index, (_, label) -> index to label },
                selectedValue = devices.indexOfFirst { it.first == uiState.dev9EthernetDevice }.coerceAtLeast(0),
                onSelect = { index -> devices.getOrNull(index)?.first?.let(viewModel::setDev9EthernetDevice) },
                helpText = stringResource(R.string.settings_network_adapter_help),
                onResetToDefault = { viewModel.setDev9EthernetDevice(defaults.dev9EthernetDevice) }
            )
        }
        row(
            "online-dns-preset",
            searchAs(
                R.string.settings_network_dns_preset, R.string.settings_network_dns_preset_system,
                R.string.settings_network_dns_preset_ps2online, R.string.settings_network_dns_preset_psrewired,
                R.string.settings_network_dns_preset_help
            )
        ) {
            ChoiceSection(
                title = stringResource(R.string.settings_network_dns_preset),
                options = listOf(
                    0 to stringResource(R.string.settings_network_dns_preset_system),
                    1 to stringResource(R.string.settings_network_dns_preset_ps2online),
                    2 to stringResource(R.string.settings_network_dns_preset_psrewired)
                ),
                selectedValue = when (uiState.dev9Dns1Mode) {
                    AppPreferences.DEV9_DNS_MODE_MANUAL -> when (uiState.dev9Dns1) {
                        "45.7.228.197" -> 1
                        "67.222.156.250" -> 2
                        else -> 0
                    }
                    else -> 0
                },
                onSelect = { preset ->
                    when (preset) {
                        1 -> {
                            viewModel.setDev9Dns1Mode(AppPreferences.DEV9_DNS_MODE_MANUAL)
                            viewModel.setDev9Dns1("45.7.228.197")
                        }
                        2 -> {
                            viewModel.setDev9Dns1Mode(AppPreferences.DEV9_DNS_MODE_MANUAL)
                            viewModel.setDev9Dns1("67.222.156.250")
                        }
                        else -> {
                            viewModel.setDev9Dns1Mode(AppPreferences.DEV9_DNS_MODE_AUTO)
                            viewModel.setDev9Dns1("0.0.0.0")
                        }
                    }
                },
                helpText = stringResource(R.string.settings_network_dns_preset_help)
            )
        }
    }
    section("network-local", R.string.network_tab_local) {
        val mode = env.uiState.dev9LocalLinkMode
        row("local-summary") { SettingsInlineNote(stringResource(R.string.settings_network_local_summary)) }
        row(
            "local-mode",
            searchAs(
                R.string.settings_network_mode, R.string.emulation_local_multiplayer_off, R.string.settings_network_mode_local_host,
                R.string.settings_network_mode_local_join, R.string.settings_network_mode_help
            )
        ) {
            ChoiceSection(
                title = stringResource(R.string.settings_network_mode),
                options = listOf(
                    AppPreferences.DEV9_LOCAL_LINK_OFF to stringResource(R.string.emulation_local_multiplayer_off),
                    AppPreferences.DEV9_LOCAL_LINK_HOST to stringResource(R.string.settings_network_mode_local_host),
                    AppPreferences.DEV9_LOCAL_LINK_JOIN to stringResource(R.string.settings_network_mode_local_join)
                ),
                selectedValue = uiState.dev9LocalLinkMode,
                onSelect = viewModel::setDev9LocalLinkMode,
                helpText = stringResource(R.string.settings_network_mode_help),
                onResetToDefault = { viewModel.setDev9LocalLinkMode(defaults.dev9LocalLinkMode) }
            )
        }
        row("local-wifi", searchAs(R.string.settings_network_open_wifi_settings, R.string.settings_network_open_wifi_settings_desc)) {
            val networkSettings = if (LocalTvUiEnvironment.current.enabled) AndroidSettings.ACTION_WIFI_SETTINGS
            else AndroidSettings.ACTION_WIRELESS_SETTINGS
            SettingsItem(
                icon = Icons.Rounded.Link,
                label = stringResource(R.string.settings_network_open_wifi_settings),
                value = stringResource(R.string.settings_network_open_wifi_settings_desc),
                onClick = {
                    val _ = runCatching { context.startActivity(Intent(networkSettings)) }
                }
            )
        }
        shownIf(mode == AppPreferences.DEV9_LOCAL_LINK_HOST, by = "local-mode") {
            row("local-host-addresses") {
                val adapters = rememberNetworkAdapters(context)
                val localAddresses: List<String> = remember(adapters) {
                    adapters.asSequence()
                        .filterNot { it.displayName == "VPN" || it.displayName == "Mobile data" }
                        .flatMap { it.ipAddresses.asSequence() }
                        .filter(::isPrivateIpv4)
                        .distinct()
                        .toList()
                }
                SettingsInlineNote(
                    stringResource(
                        R.string.settings_network_local_host_addresses,
                        localAddresses.joinToString().ifBlank { stringResource(R.string.settings_network_local_no_address) }
                    )
                )
            }
        }
        shownIf(mode == AppPreferences.DEV9_LOCAL_LINK_JOIN, by = "local-mode") {
            row(
                "local-host-address",
                searchAs(R.string.settings_network_local_host_address, R.string.settings_network_local_host_address_desc)
            ) {
                var hostDraft by remember(uiState.dev9LocalLinkAddress) { mutableStateOf(uiState.dev9LocalLinkAddress) }
                val hostValid = remember(hostDraft) { isValidIpv4(hostDraft) }
                OutlinedTextField(
                    value = hostDraft,
                    onValueChange = { value ->
                        hostDraft = value.filter { it.isDigit() || it == '.' }.take(15)
                        if (isValidIpv4(hostDraft)) viewModel.setDev9LocalLinkAddress(hostDraft)
                    },
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp).skipGamepadTextFieldFocus(),
                    label = { Text(stringResource(R.string.settings_network_local_host_address)) },
                    supportingText = { Text(stringResource(R.string.settings_network_local_host_address_desc)) },
                    isError = !hostValid,
                    shape = neonShape(18.dp),
                    singleLine = true
                )
            }
        }
        shownIf(mode != AppPreferences.DEV9_LOCAL_LINK_OFF, by = "local-mode") {
            row("local-port", searchAs(R.string.settings_network_local_port, R.string.settings_network_local_port_desc)) {
                var portDraft by remember(uiState.dev9LocalLinkPort) { mutableStateOf(uiState.dev9LocalLinkPort.toString()) }
                val portValid = portDraft.toIntOrNull() in 1024..65535
                OutlinedTextField(
                    value = portDraft,
                    onValueChange = { value ->
                        portDraft = value.filter(Char::isDigit).take(5)
                        portDraft.toIntOrNull()?.takeIf { it in 1024..65535 }?.let(viewModel::setDev9LocalLinkPort)
                    },
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp).skipGamepadTextFieldFocus(),
                    label = { Text(stringResource(R.string.settings_network_local_port)) },
                    supportingText = { Text(stringResource(R.string.settings_network_local_port_desc)) },
                    isError = !portValid,
                    shape = neonShape(18.dp),
                    singleLine = true
                )
            }
            row("local-room", searchAs(R.string.settings_network_local_room_code, R.string.settings_network_local_room_code_desc)) {
                var roomDraft by remember(uiState.dev9LocalLinkRoomCode) { mutableStateOf(uiState.dev9LocalLinkRoomCode) }
                val roomValid = roomDraft.length in 4..12
                OutlinedTextField(
                    value = roomDraft,
                    onValueChange = { value ->
                        roomDraft = value.filter(Char::isLetterOrDigit).take(12).uppercase()
                        viewModel.setDev9LocalLinkRoomCode(roomDraft)
                    },
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp).skipGamepadTextFieldFocus(),
                    label = { Text(stringResource(R.string.settings_network_local_room_code)) },
                    supportingText = { Text(stringResource(R.string.settings_network_local_room_code_desc)) },
                    isError = !roomValid,
                    shape = neonShape(18.dp),
                    singleLine = true
                )
            }
            row("local-peer-id") {
                SettingsInlineNote(stringResource(R.string.settings_network_local_peer_id, uiState.dev9LocalLinkPeerId))
            }
            row("local-compatibility") {
                SettingsInlineNote(stringResource(R.string.settings_network_local_compatibility_note))
            }
        }
    }
    section("network-internet", R.string.network_internet_link_title) {
        val link = env.internetLink
        val active = link.status in INTERNET_LINK_BUSY || link.status == InternetLinkStatus.Connected
        row("internet-hint") { SettingsInlineNote(stringResource(R.string.network_internet_link_beginner_hint)) }
        row(
            "internet-status",
            searchAs(
                R.string.network_session_status, R.string.network_session_idle, R.string.network_session_creating,
                R.string.network_session_waiting, R.string.network_session_joining, R.string.network_session_connecting,
                R.string.network_session_connected
            )
        ) {
            val state = internetLink
            val busy = state.status in INTERNET_LINK_BUSY
            val statusText = when (state.status) {
                InternetLinkStatus.Idle -> stringResource(R.string.network_session_idle)
                InternetLinkStatus.Creating -> stringResource(R.string.network_session_creating)
                InternetLinkStatus.WaitingForPeer -> stringResource(R.string.network_session_waiting)
                InternetLinkStatus.Joining -> stringResource(R.string.network_session_joining)
                InternetLinkStatus.Connecting -> stringResource(R.string.network_session_connecting)
                InternetLinkStatus.Connected -> stringResource(R.string.network_session_connected)
                InternetLinkStatus.Error -> internetLinkErrorLabel(state.error)
            }
            SettingsItem(
                icon = if (state.status == InternetLinkStatus.Connected) Icons.Rounded.CheckCircle else Icons.Rounded.Public,
                label = stringResource(R.string.network_session_status),
                value = statusText,
                border = BorderStroke(
                    1.dp,
                    if (state.status == InternetLinkStatus.Connected) {
                        MaterialTheme.colorScheme.primary.copy(alpha = 0.62f)
                    } else {
                        MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.68f)
                    }
                ),
                progressVisible = busy,
                onClick = {}
            )
        }
        if (link.roomCode.isNotBlank()) {
            row("internet-room-code", searchAs(R.string.network_room_code)) {
                SettingsItem(
                    icon = Icons.Rounded.Gamepad,
                    label = stringResource(R.string.network_room_code),
                    value = internetLink.roomCode,
                    border = BorderStroke(1.dp, MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.68f)),
                    onClick = {}
                )
            }
        }
        if (!active) {
            row("internet-create", searchAs(R.string.network_create_room)) {
                Button(
                    onClick = { InternetLinkSession.createRoom(context) },
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                    shape = neonShape(18.dp)
                ) {
                    Icon(Icons.Rounded.Public, contentDescription = null)
                    Spacer(Modifier.width(10.dp))
                    Text(stringResource(R.string.network_create_room))
                }
            }
            row("internet-divider") {
                HorizontalDivider(
                    modifier = Modifier.padding(horizontal = 16.dp),
                    color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.55f)
                )
            }
            row("internet-join", searchAs(R.string.network_join_room, R.string.network_room_code, R.string.network_room_code_hint)) {
                var roomDraft by rememberSaveable { mutableStateOf("") }
                Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                    OutlinedTextField(
                        value = roomDraft,
                        onValueChange = { roomDraft = InternetLinkSession.sanitizeRoomCode(it) },
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp).skipGamepadTextFieldFocus(),
                        label = { Text(stringResource(R.string.network_room_code)) },
                        supportingText = { Text(stringResource(R.string.network_room_code_hint)) },
                        shape = neonShape(18.dp),
                        singleLine = true
                    )
                    OutlinedButton(
                        onClick = { InternetLinkSession.joinRoom(context, roomDraft) },
                        enabled = roomDraft.length == 8,
                        modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                        shape = neonShape(18.dp)
                    ) {
                        Text(stringResource(R.string.network_join_room))
                    }
                }
            }
        } else {
            row("internet-end", searchAs(R.string.network_end_session)) {
                OutlinedButton(
                    onClick = {
                        InternetLinkSession.disconnect()
                        viewModel.setDev9LocalLinkMode(AppPreferences.DEV9_LOCAL_LINK_OFF)
                    },
                    modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp),
                    shape = neonShape(18.dp)
                ) {
                    Text(stringResource(R.string.network_end_session))
                }
            }
        }
    }
    section("network-guides", R.string.network_guides_title) {
        row("guides-intro") { SettingsInlineNote(stringResource(R.string.network_guides_intro)) }
        MultiplayerGuideId.entries.forEach { guide ->
            row("guide-${guide.name}", multiplayerGuideTerms(guide)) { MultiplayerGuideItem(guide) }
        }
    }
    section("network-advanced", R.string.network_tab_advanced) {
        row("advanced-note") { SettingsInlineNote(stringResource(R.string.network_advanced_desc)) }
        row("dns1-mode", searchAs(R.string.settings_network_dns1_mode)) {
            DnsModeChoice(
                title = stringResource(R.string.settings_network_dns1_mode),
                mode = uiState.dev9Dns1Mode,
                onModeChange = viewModel::setDev9Dns1Mode
            )
        }
        shownIf(env.uiState.dev9Dns1Mode == AppPreferences.DEV9_DNS_MODE_MANUAL, by = "dns1-mode") {
            row("dns1-address", searchAs(R.string.settings_network_dns1)) {
                DnsAddressField(
                    addressTitle = stringResource(R.string.settings_network_dns1),
                    address = uiState.dev9Dns1,
                    onAddressChange = viewModel::setDev9Dns1
                )
            }
        }
        row("dns2-mode", searchAs(R.string.settings_network_dns2_mode)) {
            DnsModeChoice(
                title = stringResource(R.string.settings_network_dns2_mode),
                mode = uiState.dev9Dns2Mode,
                onModeChange = viewModel::setDev9Dns2Mode
            )
        }
        shownIf(env.uiState.dev9Dns2Mode == AppPreferences.DEV9_DNS_MODE_MANUAL, by = "dns2-mode") {
            row("dns2-address", searchAs(R.string.settings_network_dns2)) {
                DnsAddressField(
                    addressTitle = stringResource(R.string.settings_network_dns2),
                    address = uiState.dev9Dns2,
                    onAddressChange = viewModel::setDev9Dns2
                )
            }
        }
        row(
            "intercept-dhcp",
            searchAs(
                R.string.settings_network_intercept_dhcp, R.string.settings_network_intercept_dhcp_desc,
                R.string.help_app_net_intercept_dhcp
            )
        ) {
            ToggleItem(
                icon = Icons.Rounded.Link,
                title = stringResource(R.string.settings_network_intercept_dhcp),
                subtitle = stringResource(R.string.settings_network_intercept_dhcp_desc),
                checked = uiState.dev9InterceptDhcp,
                onCheckedChange = viewModel::setDev9InterceptDhcp,
                helpText = stringResource(R.string.help_app_net_intercept_dhcp),
                onResetToDefault = { viewModel.setDev9InterceptDhcp(defaults.dev9InterceptDhcp) }
            )
        }
        row(
            "log-dhcp",
            searchAs(R.string.settings_network_log_dhcp, R.string.settings_network_log_dhcp_desc, R.string.help_app_net_log_dhcp)
        ) {
            ToggleItem(
                icon = Icons.Rounded.Info,
                title = stringResource(R.string.settings_network_log_dhcp),
                subtitle = stringResource(R.string.settings_network_log_dhcp_desc),
                checked = uiState.dev9LogDhcp,
                onCheckedChange = viewModel::setDev9LogDhcp,
                helpText = stringResource(R.string.help_app_net_log_dhcp),
                onResetToDefault = { viewModel.setDev9LogDhcp(defaults.dev9LogDhcp) }
            )
        }
        row("log-dns", searchAs(R.string.settings_network_log_dns, R.string.settings_network_log_dns_desc, R.string.help_app_net_log_dns)) {
            ToggleItem(
                icon = Icons.Rounded.Info,
                title = stringResource(R.string.settings_network_log_dns),
                subtitle = stringResource(R.string.settings_network_log_dns_desc),
                checked = uiState.dev9LogDns,
                onCheckedChange = viewModel::setDev9LogDns,
                helpText = stringResource(R.string.help_app_net_log_dns),
                onResetToDefault = { viewModel.setDev9LogDns(defaults.dev9LogDns) }
            )
        }
    }
}

private val INTERNET_LINK_BUSY = setOf(
    InternetLinkStatus.Creating,
    InternetLinkStatus.WaitingForPeer,
    InternetLinkStatus.Joining,
    InternetLinkStatus.Connecting
)

/**
 * Keeps the PS2 network mode in step with an Internet Link session while settings are open:
 * a room being made, waited on or connected puts the console in host or join mode.
 */
@Composable
internal fun InternetLinkModeSync(state: InternetLinkState, viewModel: SettingsViewModel) {
    LaunchedEffect(state.status, state.isHost) {
        when (state.status) {
            InternetLinkStatus.Creating,
            InternetLinkStatus.WaitingForPeer,
            InternetLinkStatus.Connecting,
            InternetLinkStatus.Connected -> viewModel.setDev9LocalLinkMode(
                if (state.isHost) AppPreferences.DEV9_INTERNET_LINK_HOST
                else AppPreferences.DEV9_INTERNET_LINK_JOIN
            )
            else -> Unit
        }
    }
}

/** The usable IPv4 adapters, read again whenever the app comes back to the front. */
@Composable
private fun rememberNetworkAdapters(context: android.content.Context): List<NetworkAdapterCollector.AdapterInfo> {
    val lifecycleOwner = LocalLifecycleOwner.current
    var adapterRefreshKey by remember { mutableIntStateOf(0) }
    DisposableEffect(lifecycleOwner) {
        val observer = LifecycleEventObserver { _, event ->
            if (event == Lifecycle.Event.ON_RESUME) adapterRefreshKey++
        }
        lifecycleOwner.lifecycle.addObserver(observer)
        onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
    }
    return remember(context, adapterRefreshKey) {
        NetworkAdapterCollector.collectAdapters(context)
            .filter { adapter ->
                adapter.isUp && !adapter.isLoopback && adapter.ipAddresses.any { !it.contains(':') }
            }
    }
}

@Composable
private fun internetLinkErrorLabel(error: InternetLinkError?): String = stringResource(
    when (error) {
        InternetLinkError.InvalidRoomCode -> R.string.network_error_invalid_code
        InternetLinkError.RoomNotFound -> R.string.network_error_room_not_found
        InternetLinkError.RoomFull -> R.string.network_error_room_full
        InternetLinkError.ConnectionFailed, null -> R.string.network_error_connection
    }
)

@Composable
private fun DnsModeChoice(
    title: String,
    mode: String,
    onModeChange: (String) -> Unit
) {
    val modes = listOf(
        AppPreferences.DEV9_DNS_MODE_AUTO to stringResource(R.string.settings_network_dns_mode_auto),
        AppPreferences.DEV9_DNS_MODE_MANUAL to stringResource(R.string.settings_network_dns_mode_manual),
        AppPreferences.DEV9_DNS_MODE_INTERNAL to stringResource(R.string.settings_network_dns_mode_internal)
    )
    ChoiceSection(
        title = title,
        options = modes.mapIndexed { index, (_, label) -> index to label },
        selectedValue = modes.indexOfFirst { it.first == mode }.coerceAtLeast(0),
        onSelect = { index -> modes.getOrNull(index)?.first?.let(onModeChange) },
        helpText = stringResource(R.string.settings_network_dns_mode_help)
    )
}

@Composable
private fun DnsAddressField(
    addressTitle: String,
    address: String,
    onAddressChange: (String) -> Unit
) {
    var draft by remember(address) { mutableStateOf(address) }
    val valid = remember(draft) { isValidIpv4(draft) }
    OutlinedTextField(
        value = draft,
        onValueChange = { value ->
            draft = value.filter { it.isDigit() || it == '.' }.take(15)
            if (isValidIpv4(draft)) onAddressChange(draft)
        },
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp)
            .skipGamepadTextFieldFocus(),
        label = { Text(addressTitle) },
        supportingText = {
            Text(stringResource(if (valid) R.string.settings_network_dns_address_desc else R.string.settings_network_dns_invalid))
        },
        isError = !valid,
        shape = neonShape(18.dp),
        singleLine = true
    )
}

private fun isValidIpv4(value: String): Boolean {
    val parts = value.split('.')
    return parts.size == 4 && parts.all { part ->
        part.isNotEmpty() && part.length <= 3 && part.toIntOrNull() in 0..255
    }
}

private fun isPrivateIpv4(value: String): Boolean {
    val parts = value.split('.').mapNotNull(String::toIntOrNull)
    if (parts.size != 4 || parts.any { it !in 0..255 }) return false
    return parts[0] == 10 ||
        (parts[0] == 172 && parts[1] in 16..31) ||
        (parts[0] == 192 && parts[1] == 168)
}
