import { html } from 'htm/preact'
import { useEffect } from 'preact/hooks'
import { useSignal } from '@preact/signals'
import { icon } from './icons.js'
import { Indicator } from './views.js'
import { Display } from './displays.js'
import {
  MINI_DECK_CATALOG,
  MINI_FAMILY_LABELS,
  MINI_PORT_STYLES,
  MINI_THEME_LABELS,
  MiniDeckPreview,
  canonicalMiniDeckSlug,
  compatibleMiniThemes,
  miniViewMeta
} from './theme_faces.js'
import { Hardware } from './hardware.js'
import { online, warning, isAuthFault, isUsbDetached, suggestedOsDisplay, extractTokenInput } from './data/model.js'
import { readClientViewPrefs, writeClientViewPrefs } from './data/settings_sim.js'
import { openLiveWebUI, readClipboard, sendLiveWOL } from './bridge.js'

export const SETTINGS_CATEGORIES = [
  { id: 'general', label: 'General & Updates', short: 'General', icon: 'settings', group: 'Host & Input', summary: 'Name this KVM, manage its connection token, and check for firmware updates.' },
  { id: 'video', label: 'Video & Audio', short: 'Video', icon: 'monitor', group: 'Host & Input', summary: 'Adjust display resolution (EDID), stream quality, and HDMI or OS Services capture.' },
  { id: 'mouse', label: 'Mouse & Jiggler', short: 'Mouse', icon: 'pointer', group: 'Host & Input', summary: 'Choose cursor tracking mode, scroll direction, and keep-awake mouse jiggler.' },
  { id: 'keyboard', label: 'Keyboard & Macros', short: 'Keyboard', icon: 'keys', group: 'Host & Input', summary: 'Set the host keyboard layout, status LEDs, and reusable keystroke macros.' },
  { id: 'media', label: 'Virtual Media', short: 'Media', icon: 'disc', group: 'Media & Hardware', summary: 'Boot or mount an ISO or disk image on the host computer from a URL or SD card.' },
  { id: 'os-services', label: 'OS Services', short: 'OS Services', icon: 'kvm', group: 'Media & Hardware', summary: 'Optional USB companion agent for multi-display capture, clipboard, and terminal.' },
  { id: 'hardware', label: 'Hardware & USB', short: 'Hardware', icon: 'sliders', group: 'Media & Hardware', summary: 'Control physical screen brightness, rotation, night schedule, and USB identity.' },
  { id: 'network', label: 'Network & Wi-Fi', short: 'Network', icon: 'wifi', group: 'Network & Access', summary: 'Configure DHCP or static IP, local .local hostname, Wi-Fi, and time synchronization.' },
  { id: 'tailscale', label: 'Tailscale', short: 'Tailscale', icon: 'tails', group: 'Network & Access', summary: 'Manage private mesh networking to reach this KVM securely from anywhere.' },
  { id: 'mqtt', label: 'MQTT', short: 'MQTT', icon: 'bolt', group: 'Network & Access', summary: 'Publish telemetry and trigger actions from Home Assistant or an MQTT broker.' },
  { id: 'access', label: 'Access & Security', short: 'Access', icon: 'shield', group: 'Network & Access', summary: 'Manage the local browser password, HTTPS certificates, and JetKVM Cloud link.' },
  { id: 'advanced', label: 'Advanced', short: 'Advanced', icon: 'terminal', group: 'Network & Access', summary: 'Firmware update channel, hardware diagnostics, reboot, and factory reset.' }
]

const USB_PRESETS = {
  default: { vendor_id: '0x1d6b', product_id: '0x0104', manufacturer: 'JetKVM', product: 'USB Emulation Device' },
  logitech: { vendor_id: '0x046d', product_id: '0xc52b', manufacturer: 'Logitech', product: 'USB Receiver' },
  apple: { vendor_id: '0x05ac', product_id: '0x024f', manufacturer: 'Apple Inc.', product: 'Magic Keyboard' },
  dell: { vendor_id: '0x413c', product_id: '0x2113', manufacturer: 'Dell', product: 'KB216 Wired Keyboard' }
}

function fmtBytes(n) {
  const b = Number(n || 0)
  if (b <= 0) return '0 B'
  const units = ['B', 'KB', 'MB', 'GB', 'TB']
  let val = b
  for (const u of units) {
    if (val < 1024 || u === 'TB') return (val < 100 && u !== 'B' ? val.toFixed(1).replace(/\.0$/, '') : Math.round(val)) + ' ' + u
    val /= 1024
  }
  return b + ' B'
}

function netmaskToPrefix(mask) {
  if (!mask || typeof mask !== 'string') return ''
  const parts = mask.split('.').map(Number)
  if (parts.length !== 4 || parts.some(n => Number.isNaN(n) || n < 0 || n > 255)) return ''
  const bits = parts.map(n => n.toString(2).padStart(8, '0')).join('')
  const ones = bits.indexOf('0')
  return '/' + (ones === -1 ? 32 : ones)
}

function SettingRow({ label, hint, children }) {
  return html`<div class="ds-row">
    <div class="ds-label">
      <span>${label}</span>
      ${hint && html`<small>${hint}</small>`}
    </div>
    <div class="ds-control">${children}</div>
  </div>`
}

export function DeviceSettings({
  d,
  rows,
  tab,
  settingsData,
  settingsBusy,
  tokenStoreName,
  onSelectTab,
  onSelectDevice,
  onCallRpc,
  onLocalAuth,
  onSaveProfile,
  onClearToken,
  go
}) {
  const values = settingsData?.values || {}
  const errors = settingsData?.errors || {}
  const isLive = !!d.isLive
  const effectiveRole = d.tokenRole || 'Admin'
  const liveReady = !isLive || (online(d) && d.tokenConfigured && !isAuthFault(d))
  const canControl = liveReady && effectiveRole !== 'View'
  const canAdmin = liveReady && effectiveRole === 'Admin'
  const canEditProfile = isLive ? true : canAdmin
  const caps = Array.isArray(values.getDeviceCapabilities) ? values.getDeviceCapabilities : []
  const skuCode = values.getLocalVersion?.sku || d.sku || ''
  const isMini = skuCode.startsWith('jetkvm-mini') || d.model === 'JetKVM Mini'
  const isEthernetOnly = skuCode === 'jetkvm-mini-ethernet' || (!caps.includes('wifi') && !values.getWifiSettings?.available)
  const hasWifi = !isEthernetOnly && (caps.includes('wifi') || skuCode === 'jetkvm-mini-wireless' || !!values.getWifiSettings?.available)
  const hasExtensions = caps.includes('extensions') || (!isMini && d.model === 'JetKVM')

  const profileName = useSignal(d.name || '')
  const profileScreen = useSignal(d.screen || 'mac')
  const profileModel = useSignal(d.model || 'JetKVM Mini')
  const profileSsh = useSignal(d.ssh || '')
  const profileToken = useSignal('')
  const confirmAct = useSignal('')
  const resetPhrase = useSignal('')

  const viewPrefs = useSignal(readClientViewPrefs(d.id))
  const customEdid = useSignal('')
  const updateResult = useSignal(null)

  const jigLimit = useSignal(60)
  const jigJitter = useSignal(25)
  const jigCron = useSignal('0 9-18 * * 1-5')
  const jigTz = useSignal('UTC')

  const macroName = useSignal('')
  const macroKey = useSignal('F12')
  const macroMods = useSignal([])
  const macroDelay = useSignal(100)

  const httpUrl = useSignal('')
  const httpMode = useSignal('CDROM')
  const httpCheck = useSignal(null)
  const dlUrl = useSignal('')

  const blBright = useSignal(35)
  const blDim = useSignal(0)
  const blOff = useSignal(0)

  const schedTz = useSignal('UTC')
  const schedDimOn = useSignal(false)
  const schedDimStart = useSignal('21:00')
  const schedDimEnd = useSignal('07:00')
  const schedOffOn = useSignal(false)
  const schedOffStart = useSignal('23:30')
  const schedOffEnd = useSignal('06:30')

  const usbPreset = useSignal('default')
  const usbVid = useSignal('0x1d6b')
  const usbPid = useSignal('0x0104')
  const usbMfg = useSignal('JetKVM')
  const usbProd = useSignal('USB Emulation Device')
  const usbSerial = useSignal('')

  const wolName = useSignal('')
  const wolMac = useSignal('')
  const wolBcast = useSignal('')
  const serialCmd = useSignal('')

  const netHostname = useSignal('')
  const netDomain = useSignal('')
  const netProxy = useSignal('')
  const netIpv4Mode = useSignal('dhcp')
  const netStaticIp = useSignal('')
  const netStaticMask = useSignal('255.255.255.0')
  const netStaticGw = useSignal('')
  const netStaticDns = useSignal('1.1.1.1, 9.9.9.9')
  const netIpv6Mode = useSignal('slaac')
  const netMdns = useSignal('auto')
  const netLldp = useSignal('basic')
  const netTimeMode = useSignal('ntp_and_http')
  const netNtp = useSignal('')
  const netHttpTime = useSignal('')
  const publicIps = useSignal(null)
  const wifiScanList = useSignal(null)
  const wifiJoinSsid = useSignal('')
  const wifiJoinPass = useSignal('')

  const tsAuthKey = useSignal('')
  const tsControlUrl = useSignal('')

  const mqttEnabled = useSignal(false)
  const mqttBroker = useSignal('')
  const mqttPort = useSignal(1883)
  const mqttUser = useSignal('')
  const mqttPass = useSignal('')
  const mqttTopic = useSignal('jetkvm')
  const mqttTls = useSignal(false)
  const mqttInsecure = useSignal(false)
  const mqttHa = useSignal(true)
  const mqttActions = useSignal(true)
  const mqttMacros = useSignal(false)
  const mqttDebounce = useSignal(500)
  const mqttTestMsg = useSignal('')

  const localPwCurrent = useSignal('')
  const localPwNext = useSignal('')
  const setupMode = useSignal('password')
  const sessionTimeout = useSignal(120)
  const tlsMode = useSignal('disabled')
  const tlsCert = useSignal('')
  const tlsKey = useSignal('')
  const extraHosts = useSignal('')
  const cloudApiUrl = useSignal('')
  const cloudAppUrl = useSignal('')

  const updateApiUrl = useSignal('https://api.jetkvm.com')
  const sshAuthorizedKey = useSignal('')

  const resetProfileFields = () => {
    profileName.value = d.name || ''
    profileScreen.value = d.screen || 'mac'
    profileModel.value = d.model || 'JetKVM Mini'
    profileSsh.value = d.ssh || ''
    profileToken.value = ''
  }

  const syncNetFields = (ns = values.getNetworkSettings || {}) => {
    netHostname.value = ns.hostname || ''
    netDomain.value = ns.domain || ''
    netProxy.value = ns.http_proxy || ''
    netIpv4Mode.value = ns.ipv4_mode || 'dhcp'
    netStaticIp.value = ns.ipv4_static?.address || d.lanIP || ''
    netStaticMask.value = ns.ipv4_static?.netmask || '255.255.255.0'
    netStaticGw.value = ns.ipv4_static?.gateway || ''
    netStaticDns.value = (ns.ipv4_static?.dns || ['1.1.1.1']).join(', ')
    netIpv6Mode.value = ns.ipv6_mode || 'slaac'
    netMdns.value = ns.mdns_mode || 'auto'
    netLldp.value = ns.lldp_mode || 'basic'
    netTimeMode.value = ns.time_sync_mode || 'ntp_and_http'
    netNtp.value = (ns.time_sync_ntp_servers || []).join(', ')
    netHttpTime.value = (ns.time_sync_http_urls || []).join(', ')
  }

  useEffect(() => {
    resetProfileFields()
    confirmAct.value = ''
    resetPhrase.value = ''
    viewPrefs.value = readClientViewPrefs(d.id)
    updateResult.value = null
    httpCheck.value = null
    publicIps.value = null
    wifiScanList.value = null
    mqttTestMsg.value = ''
  }, [d.id])

  useEffect(() => {
    if (values.getEDID) customEdid.value = String(values.getEDID)
    if (values.getJigglerConfig) {
      const jc = values.getJigglerConfig
      jigLimit.value = jc.inactivity_limit_seconds ?? 60
      jigJitter.value = jc.jitter_percentage ?? 25
      jigCron.value = jc.schedule_cron_tab || '0 9-18 * * 1-5'
      jigTz.value = jc.timezone || 'UTC'
    }
    if (values.getBacklightSettings) {
      const bl = values.getBacklightSettings
      blBright.value = bl.max_brightness ?? 35
      blDim.value = bl.dim_after ?? 0
      blOff.value = bl.off_after ?? 0
    }
    if (values.getDisplaySchedule) {
      const sc = values.getDisplaySchedule
      schedTz.value = sc.timezone || 'UTC'
      schedDimOn.value = !!sc.dim?.enabled
      schedDimStart.value = sc.dim?.start || '21:00'
      schedDimEnd.value = sc.dim?.end || '07:00'
      schedOffOn.value = !!sc.off?.enabled
      schedOffStart.value = sc.off?.start || '23:30'
      schedOffEnd.value = sc.off?.end || '06:30'
    }
    if (values.getUsbConfig) {
      const uc = values.getUsbConfig
      usbPreset.value = uc.configuration || 'custom'
      usbVid.value = uc.vendor_id || '0x1d6b'
      usbPid.value = uc.product_id || '0x0104'
      usbMfg.value = uc.manufacturer || 'JetKVM'
      usbProd.value = uc.product || 'USB Emulation Device'
      usbSerial.value = uc.serial_number || ''
    }
    if (values.getNetworkSettings) {
      syncNetFields(values.getNetworkSettings)
    }
    if (values.getTailscaleControlURL !== undefined) {
      tsControlUrl.value = String(values.getTailscaleControlURL || values.getTailscaleStatus?.controlURL || '')
    }
    if (values.getMqttSettings) {
      const mq = values.getMqttSettings
      mqttEnabled.value = !!mq.enabled
      mqttBroker.value = mq.broker || ''
      mqttPort.value = mq.port || 1883
      mqttUser.value = mq.username || ''
      mqttPass.value = ''
      mqttTopic.value = mq.base_topic || 'jetkvm'
      mqttTls.value = !!mq.use_tls
      mqttInsecure.value = !!mq.tls_insecure
      mqttHa.value = mq.enable_ha_discovery !== false
      mqttActions.value = mq.enable_actions !== false
      mqttMacros.value = !!mq.enable_keyboard_macros
      mqttDebounce.value = mq.debounce_ms ?? 500
    }
    if (values.getTLSState) {
      tlsMode.value = values.getTLSState.mode || 'disabled'
      tlsCert.value = values.getTLSState.certificate || ''
      tlsKey.value = ''
    }
    if (Array.isArray(values.getExtraHostnames)) {
      extraHosts.value = values.getExtraHostnames.join(', ')
    }
    if (typeof values.getLocalAuthSessionTimeout === 'number') {
      sessionTimeout.value = values.getLocalAuthSessionTimeout
    }
    if (values.getCloudState) {
      cloudApiUrl.value = values.getCloudState.url || 'https://api.jetkvm.com'
      cloudAppUrl.value = values.getCloudState.appUrl || 'https://app.jetkvm.com'
    }
    if (values.getUpdateApiUrl) {
      updateApiUrl.value = String(values.getUpdateApiUrl)
    }
    if (typeof values.getSSHKeyState === 'string') {
      sshAuthorizedKey.value = values.getSSHKeyState
    }
  }, [settingsData?.id, settingsData?.category, settingsData?.stamp])

  const patchViewPref = patch => {
    viewPrefs.value = writeClientViewPrefs(d.id, patch)
  }

  const activeCat = SETTINGS_CATEGORIES.find(c => c.id === tab) || SETTINGS_CATEGORIES[0]
  const osDisp = suggestedOsDisplay(d)
  const ver = values.getLocalVersion || {}
  const provenanceText = isLive
    ? [
        d.model,
        ver.appVersion || d.firmware ? 'fw ' + (ver.appVersion || d.firmware) : '',
        d.tokenConfigured ? effectiveRole + ' token (' + (d.tokenSource || tokenStoreName) + ')' : 'No API token'
      ].filter(Boolean).join(' · ')
    : d.model + (effectiveRole !== 'Admin' ? ' · ' + effectiveRole + ' role (read-only)' : '') + ' · Simulated settings (Demo)'

  const faultMessage = d.fault === 'No HDMI'
    ? (!canControl
        ? 'No HDMI signal from ' + d.name + '. Live video is unavailable; read-only signal and EDID inspection remain available, while USB wake and EDID changes require a Control or Admin API token (or check the physical HDMI cable).'
        : 'No HDMI signal from ' + d.name + '. Live video is unavailable while USB wake and settings remain active. Wake the host over USB, try another EDID preset in Video & Audio, or check the HDMI cable.')
    : d.fault
    ? d.fault + ' on ' + d.name + ': ' + warning(d)
    : ''

  const profileDirty =
    profileName.value !== (d.name || '') ||
    profileScreen.value !== (d.screen || 'mac') ||
    profileModel.value !== (d.model || 'JetKVM Mini') ||
    profileSsh.value !== (d.ssh || '') ||
    !!profileToken.value.trim()

  const nsBase = values.getNetworkSettings || {}
  const netDirty =
    netHostname.value !== (nsBase.hostname || '') ||
    netDomain.value !== (nsBase.domain || '') ||
    netProxy.value !== (nsBase.http_proxy || '') ||
    netIpv4Mode.value !== (nsBase.ipv4_mode || 'dhcp') ||
    (netIpv4Mode.value === 'static' && (
      netStaticIp.value !== (nsBase.ipv4_static?.address || d.lanIP || '') ||
      netStaticMask.value !== (nsBase.ipv4_static?.netmask || '255.255.255.0') ||
      netStaticGw.value !== (nsBase.ipv4_static?.gateway || '') ||
      netStaticDns.value !== (nsBase.ipv4_static?.dns || ['1.1.1.1']).join(', ')
    )) ||
    netIpv6Mode.value !== (nsBase.ipv6_mode || 'slaac') ||
    netMdns.value !== (nsBase.mdns_mode || 'auto') ||
    netLldp.value !== (nsBase.lldp_mode || 'basic') ||
    netTimeMode.value !== (nsBase.time_sync_mode || 'ntp_and_http') ||
    netNtp.value !== (nsBase.time_sync_ntp_servers || []).join(', ') ||
    netHttpTime.value !== (nsBase.time_sync_http_urls || []).join(', ')

  const lease = values.getNetworkState?.dhcp_lease || {}
  const ipv4Raw = values.getNetworkState?.ipv4 || values.getNetworkState?.ipv4_address || d.lanIP || d.ip || ''
  const ipv4Cidr = ipv4Raw + netmaskToPrefix(lease.netmask)
  const gatewayIp = lease.routers?.[0] || values.getNetworkSettings?.ipv4_static?.gateway || ''
  const dnsList = lease.dns_servers || lease.dns || []
  const lanHintParts = []
  if (gatewayIp) lanHintParts.push('Gateway: ' + gatewayIp)
  if (dnsList.length) lanHintParts.push('DNS: ' + dnsList.join(', '))

  return html`<section class="page settings-workspace scroll" aria-label="JetKVM device settings">
    <div class="ds-topbar">
      <div class="ds-topbar-main">
        <div class="ds-device-pick">
          <${Hardware} d=${d} />
          <span class="ds-lcd-thumb" aria-hidden="true"><${Display} d=${d} t=${0} /></span>
          <${Indicator} d=${d} />
          <label class="sr" for="ds-target-select">Target KVM device</label>
          <select id="ds-target-select" aria-label="Target KVM device" value=${d.id} onChange=${e => onSelectDevice(e.currentTarget.value)}>
            ${rows.map(item => html`<option key=${item.id} value=${item.id}>${item.name}</option>`)}
          </select>
        </div>
        <button type="button" class="control compact-btn" onClick=${() => go('console', d.id)}>${icon('monitor', 13)} Console</button>
      </div>
      <div class="caption ds-provenance">${provenanceText}</div>
    </div>

    ${d.fault && html`<div class="ds-alert" role="alert">
      <span class="ds-alert-text">${icon('warn', 15)} <span>${faultMessage}</span></span>
      <div class="ds-inline">
        ${d.fault === 'No HDMI' && tab !== 'video' && html`
          <button type="button" class="control compact-btn" onClick=${() => onSelectTab('video')}>${canAdmin ? 'EDID presets' : 'Inspect Video & Audio'}</button>
        `}
        ${osDisp && canAdmin
          ? html`<button type="button" class="primary compact-btn" onClick=${() => go('setOsDisplay', { id: d.id, displayId: osDisp, enabled: true })}>Use Display ${osDisp}</button>`
          : d.fault === 'No HDMI' && !isUsbDetached(d) && canControl
          ? html`<button type="button" class="primary compact-btn" onClick=${() => go('wakeHost', d.id)}>Wake USB</button>`
          : null}
      </div>
    </div>`}

    ${effectiveRole === 'View' && html`<div class="ds-alert" role="status">
      <span class="ds-alert-text">${icon('info', 15)} <span><strong>Read-only View role on ${d.name}:</strong> Device telemetry and firmware identity remain visible, while configuration writes and OTA updates are locked until an <strong>Admin</strong> API token is connected.</span></span>
    </div>`}

    <div class="ds-mobile-nav">
      <div class="mini-filter ds-quick-tabs" role="group" aria-label="All settings sections">
        ${SETTINGS_CATEGORIES.map(item => html`
          <button type="button" key=${item.id} aria-pressed=${activeCat.id === item.id} onClick=${() => onSelectTab(item.id)}>${item.short}</button>
        `)}
      </div>
    </div>

    <div class="ds-shell">
      <nav class="ds-rail" aria-label="Device settings categories">
        ${['Host & Input', 'Media & Hardware', 'Network & Access'].map(group => html`<div class="ds-rail-group" key=${group}>
          <div class="ds-rail-heading">${group}</div>
          ${SETTINGS_CATEGORIES.filter(c => c.group === group).map(c => html`
            <button type="button" key=${c.id} class="ds-tab" data-tab=${c.id}
              aria-current=${activeCat.id === c.id ? 'page' : null}
              onClick=${() => onSelectTab(c.id)}>
              ${icon(c.icon, 15)}
              <span>${c.label}</span>
            </button>
          `)}
        </div>`)}
      </nav>

      <div class="ds-pane" aria-busy=${settingsBusy ? 'true' : 'false'}>
        <div class="ds-pane-head">
          <h2>${activeCat.label}</h2>
          ${settingsBusy && html`<span class="caption">Reading device state…</span>`}
        </div>
        ${activeCat.summary && html`<p class="ds-section-lead">${activeCat.summary}</p>`}

        ${errors.auth && tab !== 'general' && tab !== 'access' && html`<div class="ds-alert">
          <span>${icon('keys', 15)} ${errors.auth}</span>
          <span class="spacer"></span>
          <button type="button" class="primary compact-btn" onClick=${() => onSelectTab('general')}>Connect token</button>
        </div>`}

        ${tab === 'general' && html`
          <form onSubmit=${e => {
            e.preventDefault()
            onSaveProfile({
              id: d.id,
              name: profileName.value.trim() || d.name,
              screen: profileScreen.value,
              model: profileModel.value,
              ssh: profileSsh.value.trim(),
              token: extractTokenInput(profileToken.value)
            })
            profileToken.value = ''
          }}>
            <h3 class="ds-section-h3">Command Center profile & authentication</h3>
            ${isLive && (!d.tokenConfigured || isAuthFault(d)) && html`
              <div class="connect-steps ds-connect-card">
                <div class="row connect-step">
                  <span class="step-num" aria-hidden="true">1</span>
                  <span class="connect-step-text">Open <strong>Agents and API</strong> on ${d.name}</span>
                  <span class="spacer"></span>
                  <button type="button" class="control compact-btn" onClick=${() => openLiveWebUI(d, 'settings/agents')}>Open Agents & API ↗</button>
                </div>
                <div class="row connect-step">
                  <span class="step-num" aria-hidden="true">2</span>
                  <span class="connect-step-text">Turn on API access, create an <strong>Admin</strong> token, and copy it.</span>
                </div>
                <div class="row connect-step">
                  <span class="step-num" aria-hidden="true">3</span>
                  <span class="connect-step-text">Paste the token or CLI snippet below and click <strong>Save to ${tokenStoreName} & Connect</strong>.</span>
                </div>
              </div>
            `}
            <${SettingRow} label="Display name" hint="Shown across fleet grid, quick switch, and audit log">
              <input type="text" aria-label="Display name" maxlength="40" disabled=${!canEditProfile} value=${profileName.value} onInput=${e => { profileName.value = e.currentTarget.value }} />
            <//>
            <${SettingRow} label="Host operating system" hint="Selects default keyboard shortcuts and OS icon">
              <select aria-label="Host operating system" disabled=${!canEditProfile} value=${profileScreen.value} onChange=${e => { profileScreen.value = e.currentTarget.value }}>
                <option value="mac">macOS</option>
                <option value="unraid">Unraid OS</option>
                <option value="windows">Windows</option>
                <option value="linux">Linux</option>
                <option value="server">Proxmox VE</option>
              </select>
            <//>
            <${SettingRow} label="Hardware model">
              <select aria-label="Hardware model" disabled=${!canEditProfile} value=${profileModel.value} onChange=${e => { profileModel.value = e.currentTarget.value }}>
                <option value="JetKVM Mini">JetKVM Mini</option>
                <option value="JetKVM">JetKVM</option>
              </select>
            <//>
            <${SettingRow} label="SSH target" hint="Tailscale hostname or user@host for 1-click SSH">
              <input type="text" aria-label="SSH target" maxlength="80" disabled=${!canEditProfile} placeholder="user@host.ts.net" value=${profileSsh.value} onInput=${e => { profileSsh.value = e.currentTarget.value }} />
            <//>
            ${isLive && html`
              <${SettingRow} label="API Bearer token" hint=${d.tokenConfigured ? 'Stored in ' + (d.tokenSource || tokenStoreName) + (d.tokenRole ? ' · Role: ' + d.tokenRole : '') : 'Paste an Admin jk_… key, CLI snippet, or op://vault/item/field'}>
                <div class="ds-inline">
                  <input type="password" aria-label="API Bearer token" autocomplete="off" spellcheck="false"
                    placeholder=${d.tokenConfigured ? 'Saved · paste new token to replace' : 'Paste jk_… key or op://…'}
                    value=${profileToken.value} onInput=${e => { profileToken.value = extractTokenInput(e.currentTarget.value) }} />
                  <button type="button" class="control compact-btn" onClick=${async () => {
                    const clip = await readClipboard()
                    if (clip) profileToken.value = extractTokenInput(clip)
                    else go('notify', 'Clipboard is empty')
                  }}>Paste</button>
                  ${d.tokenConfigured && html`<button type="button" class="control compact-btn" onClick=${() => onClearToken(d.id)}>Remove</button>`}
                </div>
              <//>
            `}
            <div class="row ds-form-actions">
              <span class=${'caption' + (profileDirty && canEditProfile ? ' warn-text' : '')}>${!canEditProfile ? 'Read-only profile' : profileDirty ? 'Unsaved draft edits' : 'Matches saved profile'}</span>
              <span class="spacer"></span>
              ${profileDirty && canEditProfile && html`<button type="button" class="control compact-btn" onClick=${resetProfileFields}>Reset</button>`}
              <button type="submit" class="primary compact-btn" disabled=${!canEditProfile || !profileDirty}>${profileToken.value.trim() ? 'Save to ' + tokenStoreName + ' & Connect' : 'Save profile'}</button>
            </div>
          </form>

          <h3 class="ds-section-h3">Device identity & firmware</h3>
          <${SettingRow} label="Device ID">
            <span class="ds-readout">${values.getDeviceID || d.deviceID || 'Unavailable'}</span>
          <//>
          <${SettingRow} label="Application firmware">
            <span class="ds-readout">${ver.appVersion || d.firmware || 'Unknown'}${ver.systemVersion ? ' (system ' + ver.systemVersion + ')' : ''}</span>
          <//>
          <${SettingRow} label="Hardware SKU">
            <span class="ds-readout">${ver.sku || d.sku || (isMini ? 'jetkvm-mini' : 'jetkvm')}</span>
          <//>
          <${SettingRow} label="Network hardware" hint=${hasWifi ? 'Dual-band 2.4 / 5 GHz Wi-Fi and fallback Hotspot available in Network & Wi-Fi' : 'Wi-Fi & Hotspot settings are withheld on wired Ethernet-only hardware'}>
            <span class="ds-readout">${hasWifi ? 'Wireless (Wi-Fi + Hotspot)' : 'Wired Ethernet only'}</span>
          <//>
          <${SettingRow} label="Extension header" hint=${hasExtensions ? 'ATX power, DC power, and Serial extension settings available in Hardware & USB' : 'ATX power, DC power, and Serial extension settings are withheld on JetKVM Mini'}>
            <span class="ds-readout">${hasExtensions ? 'RJ11 Extension port' : 'Not present on Mini'}</span>
          <//>

          <h3 class="ds-section-h3">Over-the-air updates & power</h3>
          <${SettingRow} label="Automatic firmware updates" hint="Install signed releases when no viewer is connected">
            <input type="checkbox" aria-label="Automatic firmware updates" disabled=${!canAdmin}
              checked=${!!values.getAutoUpdateState}
              onChange=${e => onCallRpc('setAutoUpdateState', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Enabled auto-update' : 'Disabled auto-update', 'general')} />
          <//>
          <${SettingRow} label="Update status" hint=${updateResult.value
            ? (updateResult.value.appUpdateAvailable || updateResult.value.systemUpdateAvailable
                ? 'Update available: ' + (updateResult.value.remote?.appVersion || updateResult.value.remote?.systemVersion || 'new release')
                : 'Up to date (' + (updateResult.value.local?.appVersion || ver.appVersion || d.firmware || 'current') + ')')
            : 'Query JetKVM update server from the device'}>
            <div class="ds-inline">
              <button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${async () => {
                const res = await onCallRpc('getUpdateStatus', {}, 'Checked for updates', '')
                if (res?.result) updateResult.value = res.result
              }}>Check for updates</button>
              ${(updateResult.value?.appUpdateAvailable || updateResult.value?.systemUpdateAvailable) && html`
                <button type="button" class="primary compact-btn" disabled=${!canAdmin} onClick=${() => onCallRpc('tryUpdate', {}, 'Started firmware update', 'general')}>Install update</button>
              `}
            </div>
          <//>
          <${SettingRow} label="Reboot JetKVM" hint="Restarts the KVM controller without cutting host power">
            ${confirmAct.value === 'reboot'
              ? html`<div class="ds-inline">
                  <button type="button" class="primary compact-btn" disabled=${!canAdmin} onClick=${() => { confirmAct.value = ''; onCallRpc('reboot', { force: true }, 'Rebooting JetKVM…', '') }}>Confirm reboot</button>
                  <button type="button" class="control compact-btn" onClick=${() => { confirmAct.value = '' }}>Cancel</button>
                </div>`
              : html`<button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${() => { confirmAct.value = 'reboot' }}>Reboot device…</button>`}
          <//>
        `}

        ${tab === 'video' && html`
          <h3 class="ds-section-h3">Capture & encoding</h3>
          <${SettingRow} label="Active signal" hint="Live input timing reported by capture pipeline">
            <span>${values.getVideoState?.ready
              ? (values.getVideoState.width + ' × ' + values.getVideoState.height + ' @ ' + (values.getVideoState.fps || d.fps || 30) + ' fps · ' + (values.getVideoState.source === 'guest' ? 'OS Services' : 'Physical HDMI'))
              : 'No active video signal'}</span>
          <//>
          ${(values.getVideoState?.osServices?.connected || d.osServicesConnected)
            ? html`<${SettingRow} label="Video capture source" hint="Switch between physical HDMI and OS Services desktop capture">
                <select aria-label="Video capture source" disabled=${!canAdmin}
                  value=${values.getOsServicesSettings?.video_enabled ? ('disp:' + (values.getOsServicesSettings.capture_display ?? '')) : 'hdmi'}
                  onChange=${e => {
                    const v = e.currentTarget.value
                    if (v === 'hdmi') onCallRpc('setOsServicesSettings', { settings: { video_enabled: false } }, 'Switched video source to physical HDMI', 'video')
                    else {
                      const disp = v.slice(5)
                      onCallRpc('setOsServicesSettings', { settings: { video_enabled: true, capture_display: disp } }, disp ? 'Switched to OS Services Display ' + disp : 'Switched to OS Services Automatic display', 'video')
                    }
                  }}>
                  <option value="hdmi">Physical HDMI input</option>
                  <option value="disp:">OS Services · Automatic</option>
                  ${Array.from(new Set([...(values.getVideoState?.osServices?.sender?.displays || d.osServicesAvailableDisplays || []), values.getOsServicesSettings?.capture_display].filter(Boolean))).map(id => html`
                    <option key=${id} value=${'disp:' + id}>OS Services · Display ${id}</option>
                  `)}
                </select>
              <//>`
            : html`<${SettingRow} label="Host display list (OS Services)" hint="Withheld until the OS Services companion is connected on the host computer">
                <div class="ds-inline">
                  <span class="ds-readout">Companion not connected</span>
                  <button type="button" class="control compact-btn" onClick=${() => onSelectTab('os-services')}>OS Services</button>
                </div>
              <//>`}
          <${SettingRow} label="Stream quality factor" hint="Controls encoder bitrate target relative to resolution">
            <select aria-label="Stream quality factor" disabled=${!canAdmin}
              value=${String(values.getStreamQualityFactor ?? 1)}
              onChange=${e => onCallRpc('setStreamQualityFactor', { factor: Number(e.currentTarget.value) }, 'Updated stream quality factor', 'video')}>
              <option value="0.5">Low bandwidth (0.5×)</option>
              <option value="0.7">Compact (0.7×)</option>
              <option value="1">Balanced (1.0×)</option>
              <option value="1.5">High detail (1.5×)</option>
              <option value="2">Maximum (2.0×)</option>
            </select>
          <//>
          <${SettingRow} label="Video codec preference" hint="Codecs supported by this unit">
            <select aria-label="Video codec preference" disabled=${!canAdmin}
              value=${values.getVideoCodecPreference || 'h264'}
              onChange=${e => onCallRpc('setVideoCodecPreference', { codec: e.currentTarget.value }, 'Set codec preference to ' + e.currentTarget.value.toUpperCase(), 'video')}>
              ${(Array.isArray(values.getSupportedVideoCodecs) && values.getSupportedVideoCodecs.length ? values.getSupportedVideoCodecs : ['h264']).map(c => html`
                <option key=${c} value=${c}>${String(c).toUpperCase()}</option>
              `)}
            </select>
          <//>
          <${SettingRow} label="Force 1920 × 1080 @ 60 Hz capture" hint="Accepts 1080p60 input and encodes every second frame (30 fps)">
            <input type="checkbox" aria-label="Force 1920 by 1080 at 60 Hz capture" disabled=${!canAdmin}
              checked=${typeof values.getForce1080p60Capture === 'object' ? !!values.getForce1080p60Capture?.enabled : !!values.getForce1080p60Capture}
              onChange=${e => onCallRpc('setForce1080p60Capture', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Enabled 1080p60 capture' : 'Disabled 1080p60 capture', 'video')} />
          <//>

          <h3 class="ds-section-h3">HDMI EDID & host display power</h3>
          ${Array.isArray(values.getEDIDPresets) && values.getEDIDPresets.length > 0 && html`
            <${SettingRow} label="EDID preset" hint="Monitor identity presented to the attached computer">
              <select aria-label="EDID preset" disabled=${!canAdmin}
                value=${values.getEDIDPresets.some(p => p.edid === values.getEDID) ? values.getEDID : 'custom'}
                onChange=${e => {
                  if (e.currentTarget.value !== 'custom') {
                    customEdid.value = e.currentTarget.value
                    onCallRpc('setEDID', { edid: e.currentTarget.value }, 'Applied HDMI EDID preset', 'video')
                  }
                }}>
                ${values.getEDIDPresets.map(p => html`<option key=${p.edid} value=${p.edid}>${p.name}</option>`)}
                <option value="custom">Custom EDID hex</option>
              </select>
            <//>
          `}
          <${SettingRow} label="Custom EDID hex" hint="Raw 128- or 256-byte hexadecimal EDID payload">
            <div class="ds-inline">
              <input type="text" class="ds-mono-input ds-wide-input" aria-label="Custom EDID hex" spellcheck="false" disabled=${!canAdmin}
                value=${customEdid.value} onInput=${e => { customEdid.value = e.currentTarget.value }} />
              <button type="button" class="control compact-btn" disabled=${!canAdmin || !customEdid.value.trim()}
                onClick=${() => onCallRpc('setEDID', { edid: customEdid.value.trim() }, 'Applied custom EDID', 'video')}>Apply</button>
            </div>
          <//>
          <${SettingRow} label="Keep host display active when idle" hint="Maintains HDMI hotplug detect while no viewer is open">
            <input type="checkbox" aria-label="Keep host display active when idle" disabled=${!canAdmin}
              checked=${!!values.getHostDisplayIdleMode?.enabled}
              onChange=${e => onCallRpc('setHostDisplayIdleMode', { enabled: e.currentTarget.checked }, 'Updated host display idle mode', 'video')} />
          <//>
          ${values.getVideoSleepMode?.supported !== false && html`
            <${SettingRow} label="Video capture sleep timeout" hint="Pauses HDMI capture chip after inactivity">
              <select aria-label="Video capture sleep timeout" disabled=${!canAdmin}
                value=${String(values.getVideoSleepMode?.duration ?? 300)}
                onChange=${e => onCallRpc('setVideoSleepMode', { duration: Number(e.currentTarget.value) }, 'Updated video sleep timeout', 'video')}>
                <option value="0">Never sleep</option>
                <option value="60">After 1 minute</option>
                <option value="300">After 5 minutes</option>
                <option value="900">After 15 minutes</option>
                <option value="1800">After 30 minutes</option>
              </select>
            <//>
          `}

          <h3 class="ds-section-h3">Audio & USB media</h3>
          <${SettingRow} label="Forward host audio" hint="Streams computer audio over USB/HDMI capture">
            <input type="checkbox" aria-label="Forward host audio" disabled=${!canAdmin}
              checked=${!!values.getAudioConfig?.enabled}
              onChange=${e => onCallRpc('setAudioConfig', { params: { enabled: e.currentTarget.checked } }, e.currentTarget.checked ? 'Enabled host audio' : 'Muted host audio', 'video')} />
          <//>
          <${SettingRow} label="USB webcam & microphone state">
            <span class="caption">Camera: ${values.getCameraState?.streaming ? 'Streaming' : values.getCameraState?.enabled ? 'Ready' : 'Off'} · Mic: ${values.getMicrophoneState?.playing ? 'Active' : values.getMicrophoneState?.enabled ? 'Ready' : 'Off'}</span>
          <//>

          <h3 class="ds-section-h3">Console view scaling & image enhancement</h3>
          <${SettingRow} label="Viewport scaling" hint="Applies to Console and Expanded Preview in this browser">
            <select aria-label="Viewport scaling" value=${viewPrefs.value.videoScaling}
              onChange=${e => patchViewPref({ videoScaling: e.currentTarget.value })}>
              <option value="fit">Fit to frame</option>
              <option value="actual">Actual size (1:1 scroll)</option>
            </select>
          <//>
          <${SettingRow} label=${'Brightness (' + viewPrefs.value.videoBrightness + '%)'}>
            <input type="range" aria-label="Video brightness" min="50" max="150" value=${viewPrefs.value.videoBrightness}
              onInput=${e => patchViewPref({ videoBrightness: Number(e.currentTarget.value) })} />
          <//>
          <${SettingRow} label=${'Contrast (' + viewPrefs.value.videoContrast + '%)'}>
            <input type="range" aria-label="Video contrast" min="50" max="150" value=${viewPrefs.value.videoContrast}
              onInput=${e => patchViewPref({ videoContrast: Number(e.currentTarget.value) })} />
          <//>
          <${SettingRow} label=${'Saturation (' + viewPrefs.value.videoSaturation + '%)'}>
            <input type="range" aria-label="Video saturation" min="0" max="200" value=${viewPrefs.value.videoSaturation}
              onInput=${e => patchViewPref({ videoSaturation: Number(e.currentTarget.value) })} />
          <//>
          ${(viewPrefs.value.videoBrightness !== 100 || viewPrefs.value.videoContrast !== 100 || viewPrefs.value.videoSaturation !== 100) && html`
            <div class="row ds-form-actions">
              <span class="caption">Custom view enhancement active</span>
              <span class="spacer"></span>
              <button type="button" class="control compact-btn" onClick=${() => patchViewPref({ videoBrightness: 100, videoContrast: 100, videoSaturation: 100 })}>Reset sliders</button>
            </div>
          `}
        `}

        ${tab === 'mouse' && html`
          <h3 class="ds-section-h3">Pointer emulation & cursor</h3>
          <${SettingRow} label="USB mouse mode" hint="Absolute mode is required for remote click-through and MCP click/drag tools">
            <select aria-label="USB mouse mode" disabled=${!canAdmin}
              value=${values.getUsbDevices?.absolute_mouse === false ? 'relative' : 'absolute'}
              onChange=${e => {
                const abs = e.currentTarget.value === 'absolute'
                const next = { ...(values.getUsbDevices || {}), absolute_mouse: abs, relative_mouse: true }
                onCallRpc('setUsbDevices', { devices: next }, abs ? 'Switched to Absolute USB mouse' : 'Switched to Relative USB mouse', 'mouse')
              }}>
              <option value="absolute">Absolute positioning (Recommended)</option>
              <option value="relative">Relative motion only</option>
            </select>
          <//>
          <${SettingRow} label="Hide local cursor over interactive host screen">
            <input type="checkbox" aria-label="Hide local cursor over interactive host screen"
              checked=${!!viewPrefs.value.hideCursor}
              onChange=${e => patchViewPref({ hideCursor: e.currentTarget.checked })} />
          <//>
          <${SettingRow} label="Invert scroll wheel direction" hint="Reverse wheel delta for natural-scroll targets">
            <input type="checkbox" aria-label="Invert scroll wheel direction"
              checked=${!!viewPrefs.value.invertScroll}
              onChange=${e => patchViewPref({ invertScroll: e.currentTarget.checked })} />
          <//>
          <${SettingRow} label="Scroll throttling" hint="Minimum interval between wheel events">
            <select aria-label="Scroll throttling" value=${String(viewPrefs.value.scrollThrottling)}
              onChange=${e => patchViewPref({ scrollThrottling: Number(e.currentTarget.value) })}>
              <option value="0">Off (Every event)</option>
              <option value="25">Low (25 ms)</option>
              <option value="50">Medium (50 ms)</option>
              <option value="100">High (100 ms)</option>
            </select>
          <//>

          <h3 class="ds-section-h3">USB Mouse Jiggler</h3>
          <${SettingRow} label="Enable Mouse Jiggler" hint="Nudges USB pointer periodically to keep host awake">
            <input type="checkbox" aria-label="Enable Mouse Jiggler" disabled=${!canControl}
              checked=${values.getJigglerState !== undefined ? !!values.getJigglerState : !!d.jigglerEnabled}
              onChange=${e => onCallRpc('setJigglerState', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Enabled Mouse Jiggler' : 'Disabled Mouse Jiggler', 'mouse')} />
          <//>
          <form onSubmit=${e => {
            e.preventDefault()
            onCallRpc('setJigglerConfig', {
              jigglerConfig: {
                inactivity_limit_seconds: Number(jigLimit.value) || 60,
                jitter_percentage: Number(jigJitter.value) || 0,
                schedule_cron_tab: jigCron.value.trim(),
                timezone: jigTz.value
              }
            }, 'Saved Jiggler schedule & timing', 'mouse')
          }}>
            <${SettingRow} label="Inactivity interval (seconds)" hint="Seconds between jiggle pulses">
              <input type="number" aria-label="Inactivity interval in seconds" min="5" max="3600" disabled=${!canAdmin}
                value=${jigLimit.value} onInput=${e => { jigLimit.value = e.currentTarget.value }} />
            <//>
            <${SettingRow} label="Timing jitter (%)" hint="Randomizes jiggle interval (0–100%)">
              <input type="number" aria-label="Timing jitter percentage" min="0" max="100" disabled=${!canAdmin}
                value=${jigJitter.value} onInput=${e => { jigJitter.value = e.currentTarget.value }} />
            <//>
            <${SettingRow} label="Cron schedule" hint="5-field cron window when jiggler runs (blank for always)">
              <input type="text" class="ds-mono-input" aria-label="Cron schedule" disabled=${!canAdmin}
                value=${jigCron.value} onInput=${e => { jigCron.value = e.currentTarget.value }} />
            <//>
            <${SettingRow} label="Schedule timezone">
              <select aria-label="Schedule timezone" disabled=${!canAdmin} value=${jigTz.value} onChange=${e => { jigTz.value = e.currentTarget.value }}>
                ${(Array.isArray(values.getTimezones) && values.getTimezones.length ? values.getTimezones : ['UTC', 'America/New_York', 'America/Los_Angeles', 'Europe/London']).map(tz => html`
                  <option key=${tz} value=${tz}>${tz}</option>
                `)}
              </select>
            <//>
            <div class="row ds-form-actions">
              <span class="spacer"></span>
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save jiggler schedule</button>
            </div>
          </form>
        `}

        ${tab === 'keyboard' && html`
          <h3 class="ds-section-h3">Layout & target system</h3>
          <${SettingRow} label="Target keyboard layout" hint="Used by Type Text and character-mode keystrokes">
            <select aria-label="Target keyboard layout" disabled=${!canAdmin}
              value=${values.getKeyboardLayout || 'en-US'}
              onChange=${e => onCallRpc('setKeyboardLayout', { layout: e.currentTarget.value }, 'Set keyboard layout to ' + e.currentTarget.value, 'keyboard')}>
              ${(Array.isArray(values.getKeyboardLayouts) && values.getKeyboardLayouts.length
                ? values.getKeyboardLayouts
                : [{ id: 'en-US', name: 'English (US)' }, { id: 'en-GB', name: 'English (UK)' }, { id: 'de-DE', name: 'German' }]
              ).map(l => html`<option key=${l.id} value=${l.id}>${l.name} (${l.id})</option>`)}
            </select>
          <//>
          <${SettingRow} label="Target operating system" hint="Adapts modifier keys and dead-key compose rules">
            <select aria-label="Target operating system" disabled=${!canAdmin}
              value=${values.getKeyboardTargetSystem || 'macos'}
              onChange=${e => onCallRpc('setKeyboardTargetSystem', { system: e.currentTarget.value }, 'Set keyboard target OS to ' + e.currentTarget.value, 'keyboard')}>
              <option value="macos">macOS</option>
              <option value="windows">Windows</option>
              <option value="linux">Linux</option>
            </select>
          <//>
          <${SettingRow} label="Host keyboard LEDs" hint="Live USB HID indicator state reported by host">
            <span class="caption">
              Caps Lock: <strong>${values.getKeyboardLedState?.caps_lock ? 'On' : 'Off'}</strong> ·
              Num Lock: <strong>${values.getKeyboardLedState?.num_lock ? 'On' : 'Off'}</strong> ·
              Scroll Lock: <strong>${values.getKeyboardLedState?.scroll_lock ? 'On' : 'Off'}</strong>
            </span>
          <//>
          <${SettingRow} label="Type by character in interactive mode" hint="Maps typed characters through target layout instead of physical scan codes">
            <input type="checkbox" aria-label="Type by character in interactive mode"
              checked=${!!viewPrefs.value.typeByCharacter}
              onChange=${e => patchViewPref({ typeByCharacter: e.currentTarget.checked })} />
          <//>
          <${SettingRow} label="Show pressed keys readout in Console">
            <input type="checkbox" aria-label="Show pressed keys readout in Console"
              checked=${!!viewPrefs.value.showPressedKeys}
              onChange=${e => patchViewPref({ showPressedKeys: e.currentTarget.checked })} />
          <//>

          <h3 class="ds-section-h3">On-device keyboard macros (${(values.getKeyboardMacros || []).length})</h3>
          ${(values.getKeyboardMacros || []).length === 0 && html`<p class="quiet compact-p">No macros stored on this KVM yet.</p>`}
          ${(values.getKeyboardMacros || []).map((m, idx) => {
            const summary = (m.steps || []).map(s => [...(s.modifiers || []), ...(s.keys || [])].join('+')).join(' → ')
            return html`<div class="ds-row" key=${m.id || idx}>
              <div class="ds-label">
                <span>${m.name}</span>
                <small>${summary || 'Key sequence'}</small>
              </div>
              <div class="ds-inline">
                <button type="button" class="control compact-btn" disabled=${!canControl}
                  onClick=${() => onCallRpc('runKeyboardMacro', { id: m.id }, 'Ran macro ' + m.name, '')}>Run</button>
                <button type="button" class="control compact-btn" disabled=${!canAdmin} aria-label=${'Delete macro ' + m.name} title=${'Delete macro ' + m.name}
                  onClick=${() => {
                    const next = (values.getKeyboardMacros || []).filter((_, i) => i !== idx)
                    onCallRpc('setKeyboardMacros', { params: { macros: next } }, 'Deleted macro ' + m.name, 'keyboard')
                  }}>${icon('trash', 13)}</button>
              </div>
            </div>`
          })}

          <form class="ds-subform" onSubmit=${e => {
            e.preventDefault()
            const name = macroName.value.trim()
            if (!name) return
            const next = [
              ...(values.getKeyboardMacros || []),
              {
                id: 'm-' + Date.now(),
                name,
                sortOrder: (values.getKeyboardMacros || []).length,
                steps: [{ modifiers: macroMods.value, keys: [macroKey.value], delay: Number(macroDelay.value) || 80 }]
              }
            ]
            macroName.value = ''
            macroMods.value = []
            onCallRpc('setKeyboardMacros', { params: { macros: next } }, 'Saved macro ' + name, 'keyboard')
          }}>
            <div class="ds-row">
              <div class="ds-label"><span>Add on-device macro</span><small>Stored persistently on the JetKVM</small></div>
              <div class="ds-inline ds-wrap">
                <input type="text" aria-label="New macro name" placeholder="Macro name (e.g. Reboot BIOS)" value=${macroName.value} onInput=${e => { macroName.value = e.currentTarget.value }} />
                <select aria-label="Primary key" value=${macroKey.value} onChange=${e => { macroKey.value = e.currentTarget.value }}>
                  ${['Escape', 'Enter', 'Space', 'Tab', 'Backspace', 'Delete', 'F1', 'F2', 'F8', 'F10', 'F11', 'F12', 'KeyA', 'KeyC', 'KeyL', 'KeyQ', 'KeyR', 'KeyT', 'KeyV'].map(k => html`<option key=${k} value=${k}>${k}</option>`)}
                </select>
                <input type="number" class="ds-num-sm" aria-label="Step delay in milliseconds" min="10" max="2000" value=${macroDelay.value} onInput=${e => { macroDelay.value = e.currentTarget.value }} />
              </div>
            </div>
            <div class="row ds-mod-bar">
              ${[['ControlLeft', 'Ctrl'], ['AltLeft', 'Alt'], ['ShiftLeft', 'Shift'], ['MetaLeft', 'Cmd / Super']].map(([code, lbl]) => html`
                <label class="mask-toggle" key=${code}>
                  <input type="checkbox" checked=${macroMods.value.includes(code)}
                    onChange=${e => {
                      macroMods.value = e.currentTarget.checked
                        ? [...macroMods.value, code]
                        : macroMods.value.filter(x => x !== code)
                    }} /> ${lbl}
                </label>
              `)}
              <span class="spacer"></span>
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin || !macroName.value.trim()}>Add macro</button>
            </div>
          </form>
        `}

        ${tab === 'media' && html`
          <h3 class="ds-section-h3">Mounted virtual drive</h3>
          ${values.getVirtualMediaState?.source
            ? html`<${SettingRow} label=${values.getVirtualMediaState.filename || values.getVirtualMediaState.url || 'Mounted image'}
                hint=${values.getVirtualMediaState.source + ' · ' + (values.getVirtualMediaState.mode || 'CDROM') + (values.getVirtualMediaState.size ? ' · ' + fmtBytes(values.getVirtualMediaState.size) : '')}>
                <button type="button" class="primary compact-btn" disabled=${!canControl}
                  onClick=${() => onCallRpc('unmountImage', {}, 'Unmounted virtual media', 'media')}>Unmount</button>
              <//>`
            : html`<p class="quiet compact-p">No disk or ISO image is currently mounted to the host computer.</p>`}

          <h3 class="ds-section-h3">Mount from HTTP / HTTPS URL</h3>
          <form onSubmit=${e => {
            e.preventDefault()
            if (!httpUrl.value.trim()) return
            onCallRpc('mountWithHTTP', { url: httpUrl.value.trim(), mode: httpMode.value }, 'Mounted HTTP virtual media', 'media')
          }}>
            <${SettingRow} label="Image URL" hint="Streams byte ranges over HTTP(S) without TF upload (e.g. https://example.com/ubuntu.iso)">
              <input type="url" class="ds-wide-input" aria-label="Image URL"
                value=${httpUrl.value} onInput=${e => { httpUrl.value = e.currentTarget.value; httpCheck.value = null }} />
            <//>
            <${SettingRow} label="Emulation mode">
              <div class="ds-inline">
                <select aria-label="Emulation mode" value=${httpMode.value} onChange=${e => { httpMode.value = e.currentTarget.value }}>
                  <option value="CDROM">CD-ROM (ISO boot)</option>
                  <option value="Disk">USB Flash Disk (IMG)</option>
                </select>
                <button type="button" class="control compact-btn" disabled=${!canControl || !httpUrl.value.trim()} onClick=${async () => {
                  const res = await onCallRpc('checkMountUrl', { url: httpUrl.value.trim() }, '', '')
                  if (res?.result) httpCheck.value = res.result
                }}>Check URL</button>
                <button type="submit" class="primary compact-btn" disabled=${!canControl || !httpUrl.value.trim()}>Mount URL</button>
              </div>
            <//>
            ${httpCheck.value && html`<p class="caption">${httpCheck.value.usable ? 'URL verified · Range requests supported (' + fmtBytes(httpCheck.value.size) + ')' : 'URL unusable: ' + (httpCheck.value.reason || 'Range requests not supported')}</p>`}
          </form>

          <h3 class="ds-section-h3">On-device storage (${isMini ? 'TF Card' : 'Internal / microSD'})</h3>
          ${values.getStorageState?.cardPresent === false
            ? html`<p class="quiet compact-p">No TF card detected in the slot.</p>`
            : html`
              ${values.getStorageSpace && html`<${SettingRow} label="Storage capacity"
                hint=${fmtBytes(values.getStorageSpace.bytesUsed) + ' used, ' + fmtBytes(values.getStorageSpace.bytesFree) + ' free'}>
                <span class="caption">${fmtBytes((values.getStorageSpace.bytesUsed || 0) + (values.getStorageSpace.bytesFree || 0))} total</span>
              <//>`}
              ${(values.listStorageFiles?.files || []).length === 0
                ? html`<p class="quiet compact-p">No disk images stored on the card.</p>`
                : (values.listStorageFiles?.files || []).map(f => {
                    const isMounted = values.getVirtualMediaState?.filename === f.filename
                    return html`<div class="ds-row" key=${f.filename}>
                      <div class="ds-label">
                        <span>${f.filename}</span>
                        <small>${fmtBytes(f.size)}${isMounted ? ' · Mounted' : ''}</small>
                      </div>
                      <div class="ds-inline">
                        ${isMounted
                          ? html`<button type="button" class="primary compact-btn" disabled=${!canControl}
                              onClick=${() => onCallRpc('unmountImage', {}, 'Ejected ' + f.filename, 'media')}>Eject</button>`
                          : html`
                            <button type="button" class="control compact-btn" disabled=${!canControl}
                              onClick=${() => onCallRpc('mountWithStorage', { filename: f.filename, mode: 'CDROM' }, 'Mounted ' + f.filename + ' as CD-ROM', 'media')}>Mount CD</button>
                            <button type="button" class="control compact-btn" disabled=${!canControl}
                              onClick=${() => onCallRpc('mountWithStorage', { filename: f.filename, mode: 'Disk' }, 'Mounted ' + f.filename + ' as Disk', 'media')}>Mount Disk</button>
                          `}
                        <button type="button" class="control compact-btn ds-del-btn" disabled=${!canAdmin || isMounted} aria-label=${'Delete ' + f.filename} title=${'Delete ' + f.filename}
                          onClick=${() => onCallRpc('deleteStorageFile', { filename: f.filename }, 'Deleted ' + f.filename, 'media')}>${icon('trash', 13)}</button>
                      </div>
                    </div>`
                  })}

              <form onSubmit=${e => {
                e.preventDefault()
                if (!dlUrl.value.trim()) return
                onCallRpc('startStorageDownload', { url: dlUrl.value.trim() }, 'Started download to device storage', 'media')
                dlUrl.value = ''
              }}>
                <${SettingRow} label="Download URL to storage" hint="Device pulls image directly onto its TF card (e.g. https://example.com/rescue.iso)">
                  <div class="ds-inline">
                    <input type="url" class="ds-wide-input" aria-label="Download image URL to storage"
                      value=${dlUrl.value} onInput=${e => { dlUrl.value = e.currentTarget.value }} />
                    <button type="submit" class="control compact-btn" disabled=${!canControl || !dlUrl.value.trim()}>Download</button>
                  </div>
                <//>
              </form>
              ${(values.getStorageDownloadState?.status === 'downloading' || values.getStorageDownloadState?.state === 'downloading') && html`
                <${SettingRow} label=${'Downloading ' + (values.getStorageDownloadState.filename || 'image')}
                  hint=${fmtBytes(values.getStorageDownloadState.received || values.getStorageDownloadState.bytes) + ' of ' + fmtBytes(values.getStorageDownloadState.size || values.getStorageDownloadState.total)}>
                  <button type="button" class="control compact-btn" onClick=${() => onCallRpc('cancelStorageDownload', {}, 'Cancelled storage download', 'media')}>Cancel</button>
                <//>
              `}
              <${SettingRow} label="Built-in OS Services installer" hint="Mounts JetKVM companion installer ISO to host">
                <button type="button" class="control compact-btn" disabled=${!canControl}
                  onClick=${() => onCallRpc('mountBuiltinInstaller', {}, 'Mounted OS Services installer ISO', 'media')}>Mount installer ISO</button>
              <//>
              <${SettingRow} label="Format storage card" hint="Erases all images on the TF card">
                ${confirmAct.value === 'format'
                  ? html`<div class="ds-inline">
                      <button type="button" class="primary compact-btn" disabled=${!canAdmin} onClick=${() => { confirmAct.value = ''; onCallRpc('formatStorage', {}, 'Formatted storage card', 'media') }}>Confirm erase</button>
                      <button type="button" class="control compact-btn" onClick=${() => { confirmAct.value = '' }}>Cancel</button>
                    </div>`
                  : html`<button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${() => { confirmAct.value = 'format' }}>Format card…</button>`}
              <//>
            `}
        `}

        ${tab === 'os-services' && html`
          <h3 class="ds-section-h3">Companion link over USB</h3>
          <${SettingRow} label="Companion status"
            hint=${values.getVideoState?.osServices?.connected
              ? 'Connected · version ' + (values.getVideoState.osServices.sender?.version || d.osServicesVersion || 'active') + ' · Displays: ' + ((values.getVideoState.osServices.sender?.displays || ['1']).join(', '))
              : 'OS Services companion is not connected on the host computer'}>
            <div class="ds-inline">
              ${values.getVideoState?.guestUpdate?.available && html`
                <button type="button" class="primary compact-btn" disabled=${!canAdmin}
                  onClick=${() => onCallRpc('guestUpdateStart', {}, 'Started OS Services companion update', 'os-services')}>Update companion</button>
              `}
              <button type="button" class="control compact-btn" disabled=${!canControl}
                onClick=${() => onCallRpc('mountBuiltinInstaller', {}, 'Mounted OS Services installer ISO', 'media')}>Mount installer ISO</button>
            </div>
          <//>
          <${SettingRow} label="Host telemetry (Service 7)"
            hint=${(values.getVideoState?.osServices?.status || d.osServicesStatusReady)
              ? ('Active over USB' + (d.hostCpuPct != null ? ' · CPU ' + Math.round(d.hostCpuPct) + '%' : '') + (d.hostMemPct != null ? ' · RAM ' + d.hostMemPct + '%' : '') + (d.hostSessionLocked ? ' · Host locked' : '') + (d.hostSensitiveContext ? ' · Secure input' : ''))
              : 'Not advertised by the connected companion (requires Service ID 7)'}>
            <span class="caption">${(values.getVideoState?.osServices?.status || d.osServicesStatusReady) ? 'Ready' : 'Off'}</span>
          <//>

          <h3 class="ds-section-h3">Desktop capture & USB channels</h3>
          <${SettingRow} label="Capture desktop via OS Services" hint="Streams higher resolutions or headless hosts without HDMI">
            <input type="checkbox" aria-label="Capture desktop via OS Services" disabled=${!canAdmin}
              checked=${!!values.getOsServicesSettings?.video_enabled}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { video_enabled: e.currentTarget.checked } }, e.currentTarget.checked ? 'Enabled OS Services video capture' : 'Disabled OS Services video capture', 'os-services')} />
          <//>
          <${SettingRow} label="Target display">
            <select aria-label="Target display" disabled=${!canAdmin}
              value=${values.getOsServicesSettings?.capture_display ?? ''}
              onChange=${e => {
                const disp = e.currentTarget.value
                onCallRpc('setOsServicesSettings', { settings: { capture_display: disp } }, disp ? 'Selected Display ' + disp : 'Selected Automatic display', 'os-services')
              }}>
              <option value="">Automatic (active display)</option>
              ${Array.from(new Set([...(values.getVideoState?.osServices?.sender?.displays || d.osServicesAvailableDisplays || ['1', '2']), values.getOsServicesSettings?.capture_display].filter(Boolean))).map(id => html`
                <option key=${id} value=${id}>Display ${id}</option>
              `)}
            </select>
          <//>
          <${SettingRow} label="Display arrangement">
            <select aria-label="Display arrangement" disabled=${!canAdmin}
              value=${values.getOsServicesSettings?.display_mode || 'mirror'}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { display_mode: e.currentTarget.value } }, 'Updated OS Services display mode', 'os-services')}>
              <option value="mirror">Mirror primary display</option>
              <option value="extend">Extend virtual display</option>
            </select>
          <//>
          <${SettingRow} label="Preferred capture resolution">
            <select aria-label="Preferred capture resolution" disabled=${!canAdmin}
              value=${values.getOsServicesSettings?.resolution || '1920x1080'}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { resolution: e.currentTarget.value } }, 'Set OS Services resolution to ' + e.currentTarget.value, 'os-services')}>
              <option value="1280x720">1280 × 720</option>
              <option value="1920x1080">1920 × 1080</option>
              <option value="2560x1440">2560 × 1440</option>
              <option value="3840x2160">3840 × 2160</option>
            </select>
          <//>
          <${SettingRow} label="Clipboard sharing" hint="Enables host clipboard sync and MCP paste_text / copy_text">
            <input type="checkbox" aria-label="Clipboard sharing" disabled=${!canAdmin}
              checked=${values.getOsServicesSettings?.clipboard_enabled !== false}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { clipboard_enabled: e.currentTarget.checked } }, 'Updated OS Services clipboard sharing', 'os-services')} />
          <//>
          <${SettingRow} label="USB shell terminal" hint="Enables host shell commands in SSH -> USB OS Shell and MCP terminal">
            <input type="checkbox" aria-label="USB shell terminal" disabled=${!canAdmin}
              checked=${values.getOsServicesSettings?.terminal_enabled !== false}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { terminal_enabled: e.currentTarget.checked } }, 'Updated OS Services shell terminal', 'os-services')} />
          <//>
          <${SettingRow} label="File drop over USB" hint="Allows transferring files directly to the host desktop">
            <input type="checkbox" aria-label="File drop over USB" disabled=${!canAdmin}
              checked=${values.getOsServicesSettings?.files_enabled !== false}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { files_enabled: e.currentTarget.checked } }, 'Updated OS Services file drop', 'os-services')} />
          <//>
          <${SettingRow} label="Screen elements for AI agents" hint="Appends accessibility window and control coordinates to MCP screenshots">
            <input type="checkbox" aria-label="Screen elements for AI agents" disabled=${!canAdmin}
              checked=${!!values.getOsServicesSettings?.accessibility_enabled}
              onChange=${e => onCallRpc('setOsServicesSettings', { settings: { accessibility_enabled: e.currentTarget.checked } }, 'Updated OS Services screen elements', 'os-services')} />
          <//>
        `}

        ${tab === 'hardware' && html`
          <h3 class="ds-section-h3">Physical on-device display</h3>
          <${SettingRow} label="Mounting orientation">
            <select aria-label="Mounting orientation" disabled=${!canAdmin}
              value=${String(values.getDisplayRotation?.rotation ?? d.displayRotation ?? '270')}
              onChange=${e => onCallRpc('setDisplayRotation', { params: { rotation: e.currentTarget.value } }, 'Rotated display to ' + e.currentTarget.value + '°', 'hardware')}>
              <option value="0">0° · Cables left</option>
              <option value="90">90° · Cables bottom</option>
              <option value="180">180° · Cables right</option>
              <option value="270">270° · Cables top (Default)</option>
            </select>
          <//>
          <form onSubmit=${e => {
            e.preventDefault()
            onCallRpc('setBacklightSettings', {
              params: {
                max_brightness: Number(blBright.value),
                dim_after: Number(blDim.value),
                off_after: Number(blOff.value)
              }
            }, 'Saved physical display backlight settings', 'hardware')
          }}>
            <${SettingRow} label=${'Backlight brightness (' + blBright.value + ' / 255)'}>
              <input type="range" aria-label="Backlight brightness" min="0" max="255" disabled=${!canAdmin}
                value=${blBright.value} onInput=${e => { blBright.value = Number(e.currentTarget.value) }} />
            <//>
            <${SettingRow} label="Dim display after inactivity">
              <select aria-label="Dim display after inactivity" disabled=${!canAdmin} value=${String(blDim.value)} onChange=${e => { blDim.value = Number(e.currentTarget.value) }}>
                <option value="0">Never dim</option>
                <option value="30">30 seconds</option>
                <option value="60">1 minute</option>
                <option value="120">2 minutes</option>
                <option value="300">5 minutes</option>
              </select>
            <//>
            <${SettingRow} label="Turn display off after inactivity">
              <select aria-label="Turn display off after inactivity" disabled=${!canAdmin} value=${String(blOff.value)} onChange=${e => { blOff.value = Number(e.currentTarget.value) }}>
                <option value="0">Never turn off</option>
                <option value="60">1 minute</option>
                <option value="300">5 minutes</option>
                <option value="600">10 minutes</option>
                <option value="1800">30 minutes</option>
              </select>
            <//>
            <div class="row ds-form-actions">
              <span class="spacer"></span>
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save backlight</button>
            </div>
          </form>

          ${values.getDisplaySchedule && html`
            <h3 class="ds-section-h3">Display dim & off schedule</h3>
            <form onSubmit=${e => {
              e.preventDefault()
              onCallRpc('setDisplaySchedule', {
                params: {
                  timezone: schedTz.value,
                  dim: { enabled: schedDimOn.value, start: schedDimStart.value, end: schedDimEnd.value },
                  off: { enabled: schedOffOn.value, start: schedOffStart.value, end: schedOffEnd.value }
                }
              }, 'Saved display schedule', 'hardware')
            }}>
              <${SettingRow} label="Schedule timezone">
                <select aria-label="Display schedule timezone" disabled=${!canAdmin} value=${schedTz.value} onChange=${e => { schedTz.value = e.currentTarget.value }}>
                  ${(values.getDisplayScheduleTimezones || ['UTC', 'America/New_York', 'America/Los_Angeles', 'Europe/London']).map(tz => html`<option key=${tz} value=${tz}>${tz}</option>`)}
                </select>
              <//>
              <${SettingRow} label="Scheduled dim window">
                <div class="ds-inline">
                  <input type="checkbox" aria-label="Enable scheduled dim window" disabled=${!canAdmin} checked=${schedDimOn.value} onChange=${e => { schedDimOn.value = e.currentTarget.checked }} />
                  <input type="time" aria-label="Dim start time" disabled=${!canAdmin} value=${schedDimStart.value} onInput=${e => { schedDimStart.value = e.currentTarget.value }} />
                  <span>to</span>
                  <input type="time" aria-label="Dim end time" disabled=${!canAdmin} value=${schedDimEnd.value} onInput=${e => { schedDimEnd.value = e.currentTarget.value }} />
                </div>
              <//>
              <${SettingRow} label="Scheduled turn-off window">
                <div class="ds-inline">
                  <input type="checkbox" aria-label="Enable scheduled turn-off window" disabled=${!canAdmin} checked=${schedOffOn.value} onChange=${e => { schedOffOn.value = e.currentTarget.checked }} />
                  <input type="time" aria-label="Turn-off start time" disabled=${!canAdmin} value=${schedOffStart.value} onInput=${e => { schedOffStart.value = e.currentTarget.value }} />
                  <span>to</span>
                  <input type="time" aria-label="Turn-off end time" disabled=${!canAdmin} value=${schedOffEnd.value} onInput=${e => { schedOffEnd.value = e.currentTarget.value }} />
                </div>
              <//>
              <div class="row ds-form-actions">
                <span class="spacer"></span>
                <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save schedule</button>
              </div>
            </form>
          `}

          ${isMini && (caps.includes('display_deck') || Boolean(values.getDisplayDeck)) && values.getDisplayDeck && (() => {
            const deck = values.getDisplayDeck
            const deckViews = (Array.isArray(deck.views) ? deck.views : ['overview']).map(canonicalMiniDeckSlug)
            const deckOpts = {
              autoSwitch: deck.options?.autoSwitch !== false,
              portBar: deck.options?.portBar || 'always',
              portBarStyle: deck.options?.portBarStyle || 'port_labels',
              autoCycleSec: deck.options?.autoCycleSec || 0,
              traceScale: deck.options?.traceScale || '60s',
              traceRange: deck.options?.traceRange || '60s',
              contrast: deck.options?.contrast || 'standard',
              eventMask: Number.isInteger(deck.options?.eventMask) ? deck.options.eventMask : 255
            }
            const deckThemes = { ...(deck.themes || {}) }
            const deckViewOpts = { ...(deck.viewOpts || {}) }
            const activeSlug = canonicalMiniDeckSlug(deck.transientView || deck.activeView || deckViews[0])
            const updateDeck = async (patch, msg) => {
              if (patch.reset) {
                await onCallRpc('setDisplayDeck', { expectedRevision: deck.revision, reset: true }, msg, 'hardware')
                return
              }
              const nextViews = patch.views ? patch.views.map(canonicalMiniDeckSlug) : deckViews
              const candidateActive = patch.activeView ? canonicalMiniDeckSlug(patch.activeView) : canonicalMiniDeckSlug(deck.activeView || nextViews[0])
              const nextActive = nextViews.includes(candidateActive) ? candidateActive : nextViews[0]
              const payload = {
                expectedRevision: deck.revision,
                views: nextViews,
                activeView: nextActive,
                defaultTheme: patch.defaultTheme || deck.defaultTheme || 'classic',
                themes: patch.themes ? { ...deckThemes, ...patch.themes } : deckThemes,
                viewOpts: deckViewOpts,
                options: patch.options ? { ...deckOpts, ...patch.options } : deckOpts
              }
              const res = await onCallRpc('setDisplayDeck', payload, msg, 'hardware')
              if (res && res.error && res.error.code === -32009) {
                await onCallRpc('getDisplayDeck', {}, 'Deck changed on Mini — reloaded', 'hardware')
              }
            }
            const hiddenEntries = MINI_DECK_CATALOG.filter(v => !deckViews.includes(v.slug))
            return html`
              <h3 class="ds-section-h3">Mini Dashboard Deck & Themes</h3>
              <${MiniDeckPreview} deck=${deck} isLive=${isLive} />
              <${SettingRow} label="Active dashboard" hint="Cycles with Bottom tap; hold Bottom on Mini to customize on-device">
                <select aria-label="Active Mini dashboard" disabled=${!canControl} value=${deckViews.includes(activeSlug) ? activeSlug : deckViews[0]}
                  onChange=${e => updateDeck({ activeView: e.currentTarget.value }, 'Switched Mini dashboard')}>
                  ${deckViews.map((slug, idx) => html`<option key=${slug} value=${slug}>${idx + 1}. ${miniViewMeta(slug).label}</option>`)}
                </select>
              <//>
              <${SettingRow} label="Default theme" hint="Inherited by dashboards without a per-view override">
                <select aria-label="Default Mini theme" disabled=${!canControl} value=${deck.defaultTheme || 'classic'}
                  onChange=${e => updateDeck({ defaultTheme: e.currentTarget.value }, 'Updated default Mini theme')}>
                  ${['classic', 'swiftui', 'material', 'cyberpunk', 'vice_coast', 'blueprint', 'pixel_grove'].map(t => html`
                    <option key=${t} value=${t}>${MINI_THEME_LABELS[t]}</option>
                  `)}
                </select>
              <//>
              <${SettingRow} label="Status strip" hint="HDMI, USB, and viewer connection bar treatment and visibility">
                <div class="ds-inline">
                  <select aria-label="Status strip style" disabled=${!canControl} value=${deckOpts.portBarStyle || 'port_labels'}
                    onChange=${e => updateDeck({ options: { portBarStyle: e.currentTarget.value } }, 'Updated status strip style')}>
                    ${Object.entries(MINI_PORT_STYLES).map(([k, lbl]) => html`<option key=${k} value=${k}>${lbl}</option>`)}
                  </select>
                  <select aria-label="Status strip visibility" disabled=${!canControl} value=${deckOpts.portBar || 'always'}
                    onChange=${e => updateDeck({ options: { portBar: e.currentTarget.value } }, 'Updated status strip visibility')}>
                    <option value="always">Always</option>
                    <option value="auto">Auto</option>
                    <option value="hidden">Hidden</option>
                  </select>
                </div>
              <//>
              <${SettingRow} label="Auto-cycle & chart range" hint="Idle dashboard rotation and sparkline history window">
                <div class="ds-inline">
                  <select aria-label="Auto-cycle interval" disabled=${!canControl} value=${String(deckOpts.autoCycleSec || 0)}
                    onChange=${e => updateDeck({ options: { autoCycleSec: Number(e.currentTarget.value) } }, 'Updated auto-cycle')}>
                    <option value="0">Off</option>
                    <option value="10">10s</option>
                    <option value="30">30s</option>
                    <option value="60">60s</option>
                  </select>
                  <select aria-label="Chart time range" disabled=${!canControl} value=${deckOpts.traceRange || '60s'}
                    onChange=${e => updateDeck({ options: { traceRange: e.currentTarget.value } }, 'Updated chart range')}>
                    <option value="60s">60s</option>
                    <option value="30s">30s</option>
                    <option value="15s">15s</option>
                  </select>
                  <select aria-label="Contrast preset" disabled=${!canControl} value=${deckOpts.contrast || 'standard'}
                    onChange=${e => updateDeck({ options: { contrast: e.currentTarget.value } }, 'Updated contrast')}>
                    <option value="standard">Std</option>
                    <option value="high">High</option>
                    <option value="night">Night</option>
                  </select>
                </div>
              <//>
              <${SettingRow} label="Enabled dashboards (${deckViews.length}/${MINI_DECK_CATALOG.length})" hint="Per-dashboard theme and order">
                <div style="display:flex;flex-direction:column;gap:4px;width:100%;">
                  ${deckViews.map((slug, idx) => {
                    const meta = miniViewMeta(slug)
                    const compat = compatibleMiniThemes(slug)
                    return html`<div key=${slug} class="ds-inline" style="justify-content:space-between;">
                      <span style="font-size:12px;">${idx + 1}. ${meta.label} <small style="opacity:0.6;">(${MINI_FAMILY_LABELS[meta.family]})</small></span>
                      <div class="ds-inline">
                        <select aria-label=${`Theme for ${meta.label}`} disabled=${!canControl} value=${deckThemes[slug] || 'default'}
                          onChange=${e => updateDeck({ themes: { [slug]: e.currentTarget.value } }, `Set ${meta.label} theme`)}>
                          <option value="default">Default</option>
                          ${compat.map(t => html`<option key=${t} value=${t}>${MINI_THEME_LABELS[t]}</option>`)}
                        </select>
                        <button type="button" class="compact-btn" disabled=${!canControl || idx === 0}
                          onClick=${() => {
                            const next = [...deckViews]
                            const [item] = next.splice(idx, 1)
                            next.splice(idx - 1, 0, item)
                            updateDeck({ views: next }, `Moved ${meta.label} up`)
                          }}>↑</button>
                        <button type="button" class="compact-btn" disabled=${!canControl || deckViews.length <= 1}
                          onClick=${() => {
                            const next = deckViews.filter(v => v !== slug)
                            updateDeck({ views: next }, `Hid ${meta.label}`)
                          }}>Hide</button>
                      </div>
                    </div>`
                  })}
                </div>
              <//>
              ${hiddenEntries.length > 0 && html`<${SettingRow} label="Add hidden dashboard" hint="Restores preserved theme and options">
                <select aria-label="Add hidden dashboard" disabled=${!canControl} value=""
                  onChange=${e => {
                    const val = e.currentTarget.value
                    if (!val) return
                    e.currentTarget.value = ''
                    updateDeck({ views: [...deckViews, val] }, `Added ${miniViewMeta(val).label}`)
                  }}>
                  <option value="">Choose dashboard to add...</option>
                  ${hiddenEntries.map(v => html`<option key=${v.slug} value=${v.slug}>${MINI_FAMILY_LABELS[v.family]}: ${v.label}</option>`)}
                </select>
              <//>`}
              <div class="row ds-form-actions">
                <span class="spacer"></span>
                <button type="button" class="compact-btn" disabled=${!canControl}
                  onClick=${() => updateDeck({ reset: true }, 'Restored default Mini dashboard deck')}>Reset deck defaults</button>
              </div>
            `
          })()}

          <h3 class="ds-section-h3">USB composite devices & identity</h3>
          <${SettingRow} label="USB gadget emulation" hint="Connects or detaches all virtual USB endpoints from host">
            <input type="checkbox" aria-label="USB gadget emulation" disabled=${!canAdmin}
              checked=${typeof values.getUsbEmulationState === 'object' ? !!values.getUsbEmulationState?.enabled : values.getUsbEmulationState !== false}
              onChange=${e => onCallRpc('setUsbEmulationState', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Attached virtual USB' : 'Detached virtual USB', 'hardware')} />
          <//>
          ${[
            ['keyboard', 'USB Keyboard'],
            ['absolute_mouse', 'Absolute Mouse / Tablet'],
            ['relative_mouse', 'Relative Mouse'],
            ['mass_storage', 'Virtual Media Mass Storage'],
            ['audio', 'USB Speaker / Audio Sink'],
            ['microphone', 'USB Microphone'],
            ['camera', 'USB Webcam'],
            ['serial_console', 'CDC-ACM Serial Console']
          ].map(([key, label]) => values.getUsbDevices && key in values.getUsbDevices && html`
            <${SettingRow} key=${key} label=${label}>
              <input type="checkbox" aria-label=${label} disabled=${!canAdmin}
                checked=${!!values.getUsbDevices[key]}
                onChange=${e => {
                  const next = { ...values.getUsbDevices, [key]: e.currentTarget.checked }
                  onCallRpc('setUsbDevices', { devices: next }, (e.currentTarget.checked ? 'Enabled ' : 'Disabled ') + label, 'hardware')
                }} />
            <//>
          `)}

          <form onSubmit=${e => {
            e.preventDefault()
            onCallRpc('setUsbConfig', {
              usbConfig: {
                configuration: usbPreset.value,
                vendor_id: usbVid.value.trim(),
                product_id: usbPid.value.trim(),
                manufacturer: usbMfg.value.trim(),
                product: usbProd.value.trim(),
                serial_number: usbSerial.value.trim()
              }
            }, 'Updated USB device descriptor', 'hardware')
          }}>
            <${SettingRow} label="USB identity preset" hint="Spoof standard keyboard/receiver VID & PID for strict BIOSes">
              <select aria-label="USB identity preset" disabled=${!canAdmin} value=${usbPreset.value}
                onChange=${e => {
                  const p = e.currentTarget.value
                  usbPreset.value = p
                  if (USB_PRESETS[p]) {
                    usbVid.value = USB_PRESETS[p].vendor_id
                    usbPid.value = USB_PRESETS[p].product_id
                    usbMfg.value = USB_PRESETS[p].manufacturer
                    usbProd.value = USB_PRESETS[p].product
                  }
                }}>
                <option value="default">JetKVM Default (0x1d6b:0x0104)</option>
                <option value="logitech">Logitech Receiver (0x046d:0xc52b)</option>
                <option value="apple">Apple Keyboard (0x05ac:0x024f)</option>
                <option value="dell">Dell Keyboard (0x413c:0x2113)</option>
                <option value="custom">Custom VID / PID</option>
              </select>
            <//>
            <${SettingRow} label="Vendor ID & Product ID">
              <div class="ds-inline">
                <input type="text" class="ds-mono-input ds-num-sm" aria-label="USB Vendor ID" disabled=${!canAdmin} value=${usbVid.value} onInput=${e => { usbVid.value = e.currentTarget.value; usbPreset.value = 'custom' }} />
                <input type="text" class="ds-mono-input ds-num-sm" aria-label="USB Product ID" disabled=${!canAdmin} value=${usbPid.value} onInput=${e => { usbPid.value = e.currentTarget.value; usbPreset.value = 'custom' }} />
              </div>
            <//>
            <${SettingRow} label="Manufacturer & Product">
              <div class="ds-inline">
                <input type="text" aria-label="USB Manufacturer" disabled=${!canAdmin} value=${usbMfg.value} onInput=${e => { usbMfg.value = e.currentTarget.value }} />
                <input type="text" aria-label="USB Product" disabled=${!canAdmin} value=${usbProd.value} onInput=${e => { usbProd.value = e.currentTarget.value }} />
              </div>
            <//>
            <${SettingRow} label="USB Serial Number">
              <input type="text" class="ds-mono-input" aria-label="USB Serial Number" disabled=${!canAdmin} value=${usbSerial.value} onInput=${e => { usbSerial.value = e.currentTarget.value }} />
            <//>
            <div class="row ds-form-actions">
              <span class="spacer"></span>
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save USB identity</button>
            </div>
          </form>

          <h3 class="ds-section-h3">Saved Wake-on-LAN targets</h3>
          ${(values.getWakeOnLanDevices || d.wolDevices || []).map((w, idx) => html`
            <div class="ds-row" key=${w.macAddress + idx}>
              <div class="ds-label">
                <span>${w.name}</span>
                <small><span class="ds-mono">${w.macAddress}</span>${w.broadcastIP ? ' · ' + w.broadcastIP : ''}</small>
              </div>
              <div class="ds-inline">
                <button type="button" class="control compact-btn" disabled=${!canControl}
                  onClick=${() => {
                    if (isLive) sendLiveWOL(d.id, w.macAddress, w.broadcastIP || '')
                    else onCallRpc('sendWOLMagicPacket', { macAddress: w.macAddress }, 'Sent Wake-on-LAN packet to ' + w.name, '')
                  }}>Wake</button>
                <button type="button" class="control compact-btn" disabled=${!canAdmin} aria-label=${'Remove WOL target ' + w.name} title=${'Remove WOL target ' + w.name}
                  onClick=${() => {
                    const next = (values.getWakeOnLanDevices || []).filter((_, i) => i !== idx)
                    onCallRpc('setWakeOnLanDevices', { params: { devices: next } }, 'Removed WOL target ' + w.name, 'hardware')
                  }}>${icon('trash', 13)}</button>
              </div>
            </div>
          `)}
          <form onSubmit=${e => {
            e.preventDefault()
            if (!wolName.value.trim() || !wolMac.value.trim()) return
            const entry = { name: wolName.value.trim(), macAddress: wolMac.value.trim() }
            if (wolBcast.value.trim()) entry.broadcastIP = wolBcast.value.trim()
            const next = [...(values.getWakeOnLanDevices || []), entry]
            wolName.value = ''
            wolMac.value = ''
            wolBcast.value = ''
            onCallRpc('setWakeOnLanDevices', { params: { devices: next } }, 'Saved Wake-on-LAN target', 'hardware')
          }}>
            <${SettingRow} label="Add WOL target" hint="Sends Layer-2 magic packet from the KVM's local LAN">
              <div class="ds-inline ds-wrap">
                <input type="text" aria-label="WOL target name" placeholder="Host name" value=${wolName.value} onInput=${e => { wolName.value = e.currentTarget.value }} />
                <input type="text" class="ds-mono-input" aria-label="WOL MAC address" placeholder="AA:BB:CC:DD:EE:FF" value=${wolMac.value} onInput=${e => { wolMac.value = e.currentTarget.value }} />
                <button type="submit" class="primary compact-btn" disabled=${!canAdmin || !wolName.value.trim() || !wolMac.value.trim()}>Add</button>
              </div>
            <//>
          </form>

          ${hasExtensions && html`
            <h3 class="ds-section-h3">Extension port (RJ11 / JST)</h3>
            <${SettingRow} label="Active extension module">
              <select aria-label="Active extension module" disabled=${!canAdmin}
                value=${values.getActiveExtension || ''}
                onChange=${e => onCallRpc('setActiveExtension', { extensionId: e.currentTarget.value }, 'Selected extension ' + (e.currentTarget.value || 'None'), 'hardware')}>
                <option value="">None</option>
                <option value="atx-power">ATX Power Control</option>
                <option value="dc-power">DC Barrel Power Control</option>
                <option value="serial-console">RS-232 / UART Serial Console</option>
              </select>
            <//>
            ${values.getActiveExtension === 'atx-power' && html`
              <${SettingRow} label=${'ATX header (' + (values.getATXState?.power ? 'Power LED on' : 'Power off') + ')'}>
                <div class="ds-inline">
                  <button type="button" class="control compact-btn" disabled=${!canControl} onClick=${() => onCallRpc('setATXPowerAction', { action: 'power-short' }, 'Sent ATX short power press', 'hardware')}>Power press</button>
                  <button type="button" class="control compact-btn" disabled=${!canControl} onClick=${() => onCallRpc('setATXPowerAction', { action: 'reset' }, 'Sent ATX reset pulse', 'hardware')}>Reset</button>
                  <button type="button" class="control compact-btn" disabled=${!canControl} onClick=${() => onCallRpc('setATXPowerAction', { action: 'power-long' }, 'Sent ATX 5s force-off hold', 'hardware')}>Force off (5s)</button>
                </div>
              <//>
            `}
            ${values.getActiveExtension === 'dc-power' && html`
              <${SettingRow} label="DC power pass-through">
                <input type="checkbox" aria-label="DC power pass-through" disabled=${!canControl}
                  checked=${!!values.getDCPowerState?.isOn}
                  onChange=${e => onCallRpc('setDCPowerState', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Turned DC power on' : 'Turned DC power off', 'hardware')} />
              <//>
            `}
            ${values.getActiveExtension === 'serial-console' && html`
              <${SettingRow} label="Serial baud rate">
                <div class="ds-inline">
                  <select aria-label="Serial baud rate" disabled=${!canAdmin}
                    value=${String(values.getSerialSettings?.baudRate || 115200)}
                    onChange=${e => onCallRpc('setSerialSettings', { settings: { ...(values.getSerialSettings || { dataBits: 8, stopBits: 1, parity: 'none' }), baudRate: Number(e.currentTarget.value) } }, 'Set serial baud rate', 'hardware')}>
                    ${[9600, 19200, 38400, 57600, 115200].map(b => html`<option key=${b} value=${String(b)}>${b} bps</option>`)}
                  </select>
                  <input type="text" class="ds-mono-input" aria-label="Serial command" placeholder="Send UART line…" value=${serialCmd.value} onInput=${e => { serialCmd.value = e.currentTarget.value }} />
                  <button type="button" class="control compact-btn" disabled=${!canControl || !serialCmd.value} onClick=${() => { onCallRpc('sendCustomCommand', { command: serialCmd.value + '\r\n' }, 'Sent serial command', ''); serialCmd.value = '' }}>Send</button>
                </div>
              <//>
            `}
          `}
        `}

        ${tab === 'network' && html`
          <h3 class="ds-section-h3">Live interface & lease</h3>
          <${SettingRow} label="Active interface & MAC">
            <span><span class="ds-readout">${values.getNetworkState?.interface_name || d.networkInterface || 'eth0'}</span> · <span class="ds-mono">${values.getNetworkState?.mac_address || d.macAddress || 'Unknown'}</span></span>
          <//>
          <${SettingRow} label="LAN IPv4 & gateway"
            hint=${dnsList.length ? 'DNS: ' + dnsList.join(', ') : ''}>
            <div class="ds-inline">
              <span class="ds-readout">${ipv4Cidr}${gatewayIp ? ' · gw ' + gatewayIp : ''}</span>
              <button type="button" class="control compact-btn" disabled=${!canAdmin}
                onClick=${() => onCallRpc('renewDHCPLease', {}, 'Renewed DHCP lease', 'network')}>Renew DHCP</button>
            </div>
          <//>
          ${(values.getNetworkState?.ipv6_addresses?.length > 0 || d.ipv6Address) && html`
            <${SettingRow} label="IPv6 address">
              <span class="ds-readout">${values.getNetworkState?.ipv6_addresses?.[0]?.address || d.ipv6Address}</span>
            <//>
          `}
          <${SettingRow} label="Public egress IP" hint=${publicIps.value ? 'Reported: ' + publicIps.value.map(p => p.ip).join(', ') : 'Queried on demand by the device'}>
            <button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${async () => {
              const res = await onCallRpc('getPublicIPAddresses', { refresh: true }, '', '')
              if (Array.isArray(res?.result)) publicIps.value = res.result
            }}>Check public IP</button>
          <//>

          ${values.getMacAddressSettings?.available && html`
            <${SettingRow} label="Hardware MAC source" hint=${'BuildJet: ' + (values.getMacAddressSettings.default_mac || '') + ' · Espressif: ' + (values.getMacAddressSettings.espressif_mac || '')}>
              <select aria-label="Hardware MAC source" disabled=${!canAdmin}
                value=${values.getMacAddressSettings.source || 'default'}
                onChange=${e => onCallRpc('setMacAddressSettings', { source: e.currentTarget.value }, 'Updated MAC address source', 'network')}>
                <option value="default">BuildJet OUI (Default)</option>
                <option value="espressif">Espressif Factory MAC</option>
              </select>
            <//>
          `}

          <h3 class="ds-section-h3">IP, mDNS & time synchronization</h3>
          <form onSubmit=${e => {
            e.preventDefault()
            const settings = {
              ...(values.getNetworkSettings || {}),
              hostname: netHostname.value.trim() || null,
              domain: netDomain.value.trim() || null,
              http_proxy: netProxy.value.trim() || null,
              ipv4_mode: netIpv4Mode.value,
              ipv6_mode: netIpv6Mode.value,
              mdns_mode: netMdns.value,
              lldp_mode: netLldp.value,
              time_sync_mode: netTimeMode.value,
              time_sync_ntp_servers: netNtp.value.split(',').map(s => s.trim()).filter(Boolean),
              time_sync_http_urls: netHttpTime.value.split(',').map(s => s.trim()).filter(Boolean)
            }
            if (netIpv4Mode.value === 'static') {
              settings.ipv4_static = {
                address: netStaticIp.value.trim(),
                netmask: netStaticMask.value.trim(),
                gateway: netStaticGw.value.trim(),
                dns: netStaticDns.value.split(',').map(s => s.trim()).filter(Boolean)
              }
            }
            onCallRpc('setNetworkSettings', { settings }, 'Saved network settings', 'network')
          }}>
            <${SettingRow} label="Hostname & local domain" hint="Answers to <hostname>.local via mDNS">
              <div class="ds-inline">
                <input type="text" aria-label="Device hostname" placeholder="jetkvm" disabled=${!canAdmin} value=${netHostname.value} onInput=${e => { netHostname.value = e.currentTarget.value }} />
                <input type="text" class="ds-num-sm" aria-label="Local domain" placeholder="lan" disabled=${!canAdmin} value=${netDomain.value} onInput=${e => { netDomain.value = e.currentTarget.value }} />
              </div>
            <//>
            <${SettingRow} label="IPv4 configuration">
              <select aria-label="IPv4 configuration" disabled=${!canAdmin} value=${netIpv4Mode.value} onChange=${e => { netIpv4Mode.value = e.currentTarget.value }}>
                <option value="dhcp">Automatic (DHCP)</option>
                <option value="static">Static IPv4</option>
              </select>
            <//>
            ${netIpv4Mode.value === 'static' && html`
              <${SettingRow} label="Static IPv4 & netmask">
                <div class="ds-inline">
                  <input type="text" class="ds-mono-input" aria-label="Static IPv4 address" placeholder="192.168.1.50" value=${netStaticIp.value} onInput=${e => { netStaticIp.value = e.currentTarget.value }} />
                  <input type="text" class="ds-mono-input" aria-label="IPv4 netmask" placeholder="255.255.255.0" value=${netStaticMask.value} onInput=${e => { netStaticMask.value = e.currentTarget.value }} />
                </div>
              <//>
              <${SettingRow} label="Gateway & DNS servers">
                <div class="ds-inline">
                  <input type="text" class="ds-mono-input" aria-label="IPv4 gateway" placeholder="192.168.1.1" value=${netStaticGw.value} onInput=${e => { netStaticGw.value = e.currentTarget.value }} />
                  <input type="text" class="ds-mono-input" aria-label="DNS servers" placeholder="1.1.1.1, 9.9.9.9" value=${netStaticDns.value} onInput=${e => { netStaticDns.value = e.currentTarget.value }} />
                </div>
              <//>
            `}
            <${SettingRow} label="IPv6 mode">
              <select aria-label="IPv6 mode" disabled=${!canAdmin} value=${netIpv6Mode.value} onChange=${e => { netIpv6Mode.value = e.currentTarget.value }}>
                <option value="slaac">SLAAC</option>
                <option value="dhcpv6">DHCPv6</option>
                <option value="slaac_and_dhcpv6">SLAAC + DHCPv6</option>
                <option value="link_local">Link-local only</option>
                <option value="disabled">Disabled</option>
              </select>
            <//>
            <${SettingRow} label="Bonjour / mDNS advertisement">
              <select aria-label="Bonjour mDNS advertisement" disabled=${!canAdmin} value=${netMdns.value} onChange=${e => { netMdns.value = e.currentTarget.value }}>
                <option value="auto">IPv4 & IPv6 (Auto)</option>
                <option value="ipv4_only">IPv4 only</option>
                <option value="ipv6_only">IPv6 only</option>
                <option value="disabled">Disabled</option>
              </select>
            <//>
            <${SettingRow} label="Time synchronization">
              <select aria-label="Time synchronization" disabled=${!canAdmin} value=${netTimeMode.value} onChange=${e => { netTimeMode.value = e.currentTarget.value }}>
                <option value="ntp_and_http">NTP with HTTP fallback</option>
                <option value="ntp_only">NTP servers only</option>
                <option value="http_only">HTTP Date only</option>
              </select>
            <//>
            <${SettingRow} label="NTP servers" hint="Comma-separated NTP hostnames">
              <input type="text" class="ds-wide-input" aria-label="NTP servers" disabled=${!canAdmin} value=${netNtp.value} onInput=${e => { netNtp.value = e.currentTarget.value }} />
            <//>
            <div class="row ds-form-actions">
              <span class=${'caption' + (netDirty && canAdmin ? ' warn-text' : '')}>${!canAdmin ? 'Read-only network settings' : netDirty ? 'Unsaved draft edits' : 'Matches live device configuration'}</span>
              <span class="spacer"></span>
              ${netDirty && canAdmin && html`<button type="button" class="control compact-btn" onClick=${() => syncNetFields()}>Reset</button>`}
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin || !netDirty}>Save network settings</button>
            </div>
          </form>

          <h3 class="ds-section-h3">Wi-Fi & Hotspot</h3>
          ${!hasWifi
            ? html`<p class="quiet compact-p">This unit uses wired Ethernet (${ver.sku || d.sku || 'ethernet'}) and has no Wi-Fi radio.</p>`
            : html`
              <${SettingRow} label="Connected Wi-Fi network"
                hint=${values.getWifiSettings?.connected
                  ? (values.getWifiSettings.ssid || d.wifiSSID) + ' · ' + (values.getWifiSettings.rssi ?? d.wifiRSSI ?? '') + ' dBm · ch ' + (values.getWifiSettings.channel || 'auto')
                  : 'Not associated with a Wi-Fi network'}>
                <button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${async () => {
                  const res = await onCallRpc('scanWifiNetworks', { refresh: true }, 'Scanned nearby Wi-Fi networks', '')
                  if (res?.result?.networks) wifiScanList.value = res.result.networks
                }}>Scan Wi-Fi</button>
              <//>
              <${SettingRow} label="Preferred frequency band">
                <select aria-label="Preferred frequency band" disabled=${!canAdmin}
                  value=${values.getWifiSettings?.band || 'auto'}
                  onChange=${e => onCallRpc('setWifiBand', { band: e.currentTarget.value }, 'Set Wi-Fi band to ' + e.currentTarget.value, 'network')}>
                  <option value="auto">Automatic (2.4 / 5 GHz)</option>
                  <option value="5ghz">5 GHz preferred</option>
                  <option value="2.4ghz">2.4 GHz only</option>
                </select>
              <//>
              ${(values.getWifiSettings?.networks || []).map(n => html`
                <div class="ds-row" key=${n.ssid}>
                  <div class="ds-label">
                    <span>${n.ssid}</span>
                    <small>${n.connected ? 'Connected' : 'Saved network'}${n.secure ? ' · WPA2/WPA3' : ''}</small>
                  </div>
                  <div class="ds-inline">
                    ${!n.connected && html`<button type="button" class="control compact-btn" disabled=${!canAdmin}
                      onClick=${() => onCallRpc('connectWifiNetwork', { ssid: n.ssid }, 'Connecting to ' + n.ssid, 'network')}>Connect</button>`}
                    <button type="button" class="control compact-btn" disabled=${!canAdmin}
                      onClick=${() => onCallRpc('removeWifiNetwork', { ssid: n.ssid }, 'Removed ' + n.ssid, 'network')}>Forget</button>
                  </div>
                </div>
              `)}
              ${Array.isArray(wifiScanList.value) && wifiScanList.value.length > 0 && html`
                <div class="ds-row">
                  <div class="ds-label"><span>Discovered nearby networks</span></div>
                  <div class="ds-inline ds-wrap">
                    ${wifiScanList.value.map(sn => html`
                      <button type="button" class="control compact-btn" key=${sn.ssid}
                        onClick=${() => { wifiJoinSsid.value = sn.ssid }}>
                        ${sn.ssid} (${sn.rssi} dBm)
                      </button>
                    `)}
                  </div>
                </div>
              `}
              <form onSubmit=${e => {
                e.preventDefault()
                if (!wifiJoinSsid.value.trim()) return
                onCallRpc('saveWifiNetwork', {
                  ssid: wifiJoinSsid.value.trim(),
                  password: wifiJoinPass.value,
                  connect: true
                }, 'Saved & connecting to ' + wifiJoinSsid.value.trim(), 'network')
                wifiJoinPass.value = ''
              }}>
                <${SettingRow} label="Join or save Wi-Fi network">
                  <div class="ds-inline ds-wrap">
                    <input type="text" aria-label="Wi-Fi SSID" placeholder="SSID" disabled=${!canAdmin} value=${wifiJoinSsid.value} onInput=${e => { wifiJoinSsid.value = e.currentTarget.value }} />
                    <input type="password" aria-label="Wi-Fi password" placeholder="Password" autocomplete="off" disabled=${!canAdmin} value=${wifiJoinPass.value} onInput=${e => { wifiJoinPass.value = e.currentTarget.value }} />
                    <button type="submit" class="primary compact-btn" disabled=${!canAdmin || !wifiJoinSsid.value.trim()}>Join</button>
                  </div>
                <//>
              </form>
              <${SettingRow} label="Hotspot / Access Point mode"
                hint=${values.getWifiAccessPoint?.active
                  ? 'Active · SSID ' + (values.getWifiAccessPoint.ssid || '') + ' · ' + (values.getWifiAccessPoint.address || '192.168.4.1') + ' · ' + (values.getWifiAccessPoint.stations || 0) + ' clients'
                  : 'Hosts a fallback local Wi-Fi AP when no infrastructure Wi-Fi is reachable'}>
                <input type="checkbox" aria-label="Hotspot Access Point mode" disabled=${!canAdmin}
                  checked=${!!values.getWifiAccessPoint?.enabled}
                  onChange=${e => onCallRpc('setWifiAccessPoint', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Enabled Wi-Fi hotspot' : 'Disabled Wi-Fi hotspot', 'network')} />
              <//>
            `}
        `}

        ${tab === 'tailscale' && (() => {
          const hasLocalAccess = typeof values.getLocalAccess?.enabled === 'boolean'
          const supportsTailscaleOnlyRpc = hasLocalAccess
            || typeof values.getTailscaleOnlyAccess?.enabled === 'boolean'
            || (Array.isArray(values.getDeviceCapabilities) && values.getDeviceCapabilities.includes('tailscale_only'))
          const localAccessOff = hasLocalAccess ? !values.getLocalAccess.enabled : !!values.getTailscaleOnlyAccess?.enabled
          return html`
          <h3 class="ds-section-h3">On-device Tailscale client</h3>
          <${SettingRow} label="Daemon status"
            hint=${values.getTailscaleStatus?.self?.dnsName ? values.getTailscaleStatus.self.dnsName + ' · ' + (values.getTailscaleStatus.self.tailscaleIPs || [d.ip]).join(', ') : d.host}>
            <span>${values.getTailscaleStatus?.loggedIn ? 'Logged in (' + (values.getTailscaleStatus.backendState || 'Running') + ')' : (values.getTailscaleStatus?.backendState || 'Disconnected')}</span>
          <//>
          ${values.getTailscaleStatus?.authURL && html`
            <${SettingRow} label="Interactive login URL">
              <a class="link" href=${values.getTailscaleStatus.authURL} target="_blank" rel="noopener noreferrer">Authorize in Tailscale ↗</a>
            <//>
          `}
          <${SettingRow} label="Enable Tailscale on device"
            hint=${localAccessOff ? 'Turn off "Tailscale-only access" below before disabling Tailscale' : 'Connects this KVM directly to your WireGuard tailnet'}>
            <input type="checkbox" aria-label="Enable Tailscale on device"
              disabled=${!canAdmin || localAccessOff}
              checked=${values.getTailscaleStatus?.enabled !== false}
              onChange=${e => onCallRpc('setTailscaleConfig', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Enabled Tailscale' : 'Disabled Tailscale', 'tailscale')} />
          <//>
          ${supportsTailscaleOnlyRpc ? html`
          <${SettingRow} label="Web interface & API through Tailscale only" hint="Blocks plain LAN HTTP/WebRTC requests outside Tailscale">
            <input type="checkbox" aria-label="Web interface and API through Tailscale only"
              disabled=${!canAdmin || !values.getTailscaleStatus?.loggedIn}
              checked=${localAccessOff}
              onChange=${e => {
                const restrict = e.currentTarget.checked
                if (hasLocalAccess) {
                  onCallRpc('setLocalAccess', { enabled: !restrict }, restrict ? 'Restricted access to VPN only' : 'Allowed LAN & VPN access', 'tailscale')
                } else {
                  onCallRpc('setTailscaleOnlyAccess', { enabled: restrict }, restrict ? 'Restricted access to Tailscale only' : 'Allowed LAN & Tailscale access', 'tailscale')
                }
              }} />
          <//>
          ` : html`
          <${SettingRow} label="Local LAN access restriction" hint="Managed in device Web UI > Access (Web UI session required)">
            <span>Web UI only</span>
          <//>
          `}
          <form onSubmit=${e => {
            e.preventDefault()
            if (!tsAuthKey.value.trim()) return
            onCallRpc('setTailscaleConfig', { enabled: true, authKey: tsAuthKey.value.trim() }, 'Submitted Tailscale auth key', 'tailscale')
            tsAuthKey.value = ''
          }}>
            <${SettingRow} label="Authenticate with auth key" hint="tskey-auth-… pre-authorized key">
              <div class="ds-inline">
                <input type="password" aria-label="Tailscale auth key" autocomplete="off" placeholder="tskey-auth-…" disabled=${!canAdmin}
                  value=${tsAuthKey.value} onInput=${e => { tsAuthKey.value = e.currentTarget.value }} />
                <button type="submit" class="control compact-btn" disabled=${!canAdmin || !tsAuthKey.value.trim()}>Connect key</button>
              </div>
            <//>
          </form>
          <form onSubmit=${e => {
            e.preventDefault()
            onCallRpc('setTailscaleControlURL', { controlURL: tsControlUrl.value.trim() }, 'Saved Tailscale control server URL', 'tailscale')
          }}>
            <${SettingRow} label="Control server URL" hint="Leave blank for official Tailscale coordination server, or enter Headscale URL">
              <div class="ds-inline">
                <input type="url" class="ds-mono-input" aria-label="Tailscale control server URL" placeholder="https://controlplane.tailscale.com" disabled=${!canAdmin}
                  value=${tsControlUrl.value} onInput=${e => { tsControlUrl.value = e.currentTarget.value }} />
                <button type="submit" class="control compact-btn" disabled=${!canAdmin}>Save URL</button>
              </div>
            <//>
          </form>
          <${SettingRow} label="Log out from tailnet" hint=${localAccessOff ? 'Locked while Tailscale-only access is active to prevent device lockout' : 'Expires node key on this device'}>
            <button type="button" class="control compact-btn"
              disabled=${!canAdmin || !values.getTailscaleStatus?.loggedIn || localAccessOff}
              onClick=${() => onCallRpc('logoutTailscale', {}, 'Logged device out of Tailscale', 'tailscale')}>Log out</button>
          <//>
          `
        })()}

        ${tab === 'mqtt' && html`
          <h3 class="ds-section-h3">MQTT & Home Assistant integration</h3>
          <${SettingRow} label="Broker connection status">
            <span>${values.getMqttStatus?.connected ? 'Connected' : values.getMqttStatus?.error ? 'Error: ' + values.getMqttStatus.error : 'Disconnected'}</span>
          <//>
          <form onSubmit=${e => {
            e.preventDefault()
            const settings = {
              enabled: mqttEnabled.value,
              broker: mqttBroker.value.trim(),
              port: Number(mqttPort.value) || 1883,
              username: mqttUser.value.trim(),
              password: mqttPass.value,
              base_topic: mqttTopic.value.trim() || 'jetkvm',
              use_tls: mqttTls.value,
              tls_insecure: mqttInsecure.value,
              enable_ha_discovery: mqttHa.value,
              enable_actions: mqttActions.value,
              enable_keyboard_macros: mqttMacros.value,
              debounce_ms: Number(mqttDebounce.value) || 500
            }
            onCallRpc('setMqttSettings', { settings }, 'Saved MQTT configuration', 'mqtt')
            mqttPass.value = ''
          }}>
            <${SettingRow} label="Enable MQTT client">
              <input type="checkbox" aria-label="Enable MQTT client" disabled=${!canAdmin} checked=${mqttEnabled.value} onChange=${e => { mqttEnabled.value = e.currentTarget.checked }} />
            <//>
            <${SettingRow} label="Broker host & port">
              <div class="ds-inline">
                <input type="text" class="ds-mono-input" aria-label="MQTT broker host" placeholder="mqtt://homeassistant.local" disabled=${!canAdmin} value=${mqttBroker.value} onInput=${e => { mqttBroker.value = e.currentTarget.value }} />
                <input type="number" class="ds-num-sm" aria-label="MQTT broker port" min="1" max="65535" disabled=${!canAdmin} value=${mqttPort.value} onInput=${e => { mqttPort.value = e.currentTarget.value }} />
              </div>
            <//>
            <${SettingRow} label="Username & password" hint=${values.getMqttSettings?.passwordConfigured ? 'Password saved on device · leave blank to keep' : ''}>
              <div class="ds-inline">
                <input type="text" aria-label="MQTT username" placeholder="Username" disabled=${!canAdmin} value=${mqttUser.value} onInput=${e => { mqttUser.value = e.currentTarget.value }} />
                <input type="password" aria-label="MQTT password" autocomplete="off" placeholder="Password" disabled=${!canAdmin} value=${mqttPass.value} onInput=${e => { mqttPass.value = e.currentTarget.value }} />
              </div>
            <//>
            <${SettingRow} label="Base topic & telemetry debounce (ms)">
              <div class="ds-inline">
                <input type="text" class="ds-mono-input" aria-label="MQTT base topic" disabled=${!canAdmin} value=${mqttTopic.value} onInput=${e => { mqttTopic.value = e.currentTarget.value }} />
                <input type="number" class="ds-num-sm" aria-label="MQTT debounce milliseconds" min="100" max="10000" disabled=${!canAdmin} value=${mqttDebounce.value} onInput=${e => { mqttDebounce.value = e.currentTarget.value }} />
              </div>
            <//>
            <${SettingRow} label="TLS encryption">
              <div class="ds-inline">
                <label class="mask-toggle"><input type="checkbox" disabled=${!canAdmin} checked=${mqttTls.value} onChange=${e => { mqttTls.value = e.currentTarget.checked }} /> Use TLS</label>
                <label class="mask-toggle"><input type="checkbox" disabled=${!canAdmin || !mqttTls.value} checked=${mqttInsecure.value} onChange=${e => { mqttInsecure.value = e.currentTarget.checked }} /> Skip cert verify</label>
              </div>
            <//>
            <${SettingRow} label="Home Assistant discovery & remote actions"
              hint=${'Display cards subscribe to ' + (mqttTopic.value.trim() || 'jetkvm') + '/<device_id>/display/card/set and fleet ' + (mqttTopic.value.trim() || 'jetkvm') + '/display/card/set when remote actions are enabled'}>
              <div class="ds-inline ds-wrap">
                <label class="mask-toggle"><input type="checkbox" disabled=${!canAdmin} checked=${mqttHa.value} onChange=${e => { mqttHa.value = e.currentTarget.checked }} /> HA Auto-Discovery</label>
                <label class="mask-toggle"><input type="checkbox" disabled=${!canAdmin} checked=${mqttActions.value} onChange=${e => { mqttActions.value = e.currentTarget.checked }} /> Allow wake, jiggler & display cards</label>
                <label class="mask-toggle"><input type="checkbox" disabled=${!canAdmin} checked=${mqttMacros.value} onChange=${e => { mqttMacros.value = e.currentTarget.checked }} /> Allow macro triggers</label>
              </div>
            <//>
            ${mqttTestMsg.value && html`<p class="caption">${mqttTestMsg.value}</p>`}
            <div class="row ds-form-actions">
              <button type="button" class="control compact-btn" disabled=${!canAdmin || !mqttBroker.value.trim()} onClick=${async () => {
                const settings = {
                  enabled: true,
                  broker: mqttBroker.value.trim(),
                  port: Number(mqttPort.value) || 1883,
                  username: mqttUser.value.trim(),
                  password: mqttPass.value,
                  base_topic: mqttTopic.value.trim() || 'jetkvm',
                  use_tls: mqttTls.value,
                  tls_insecure: mqttInsecure.value
                }
                const res = await onCallRpc('testMqttConnection', { settings }, '', '')
                mqttTestMsg.value = res?.result?.success ? 'Broker test succeeded' : ('Broker test failed: ' + (res?.result?.error || res?.error || 'unreachable'))
              }}>Test connection</button>
              <span class="spacer"></span>
              <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save MQTT settings</button>
            </div>
          </form>
        `}

        ${tab === 'access' && html`
          <h3 class="ds-section-h3">Local device password protection</h3>
          <${SettingRow} label="Protection status"
            hint=${values.localAuth?.isSetup === false
              ? 'Device awaits initial local setup (/device/setup)'
              : values.localAuth?.authMode === 'password'
              ? 'Password required for direct local browser sessions'
              : values.localAuth?.authMode === 'noPassword'
              ? 'No local password set (open on local network unless Tailscale-only is active)'
              : 'Probing /device/status…'}>
            <span>${values.localAuth?.isSetup === false ? 'Setup required' : values.localAuth?.authMode === 'password' ? 'Password active' : 'No password'}</span>
          <//>

          ${values.localAuth?.isSetup === false ? html`
            <form onSubmit=${e => {
              e.preventDefault()
              onLocalAuth('setup', { mode: setupMode.value, password: localPwNext.value })
              localPwNext.value = ''
            }}>
              <${SettingRow} label="Initial device authentication mode">
                <div class="ds-inline ds-wrap">
                  <select aria-label="Initial authentication mode" value=${setupMode.value} onChange=${e => { setupMode.value = e.currentTarget.value }}>
                    <option value="password">Protect with local password</option>
                    <option value="noPassword">No local password</option>
                  </select>
                  ${setupMode.value === 'password' && html`
                    <input type="password" aria-label="Initial local password" autocomplete="new-password" placeholder="New local password"
                      value=${localPwNext.value} onInput=${e => { localPwNext.value = e.currentTarget.value }} />
                  `}
                  <button type="submit" class="primary compact-btn">Complete setup</button>
                </div>
              <//>
            </form>
          ` : values.localAuth?.authMode === 'password' ? html`
            <form onSubmit=${e => {
              e.preventDefault()
              onLocalAuth('update', { oldPassword: localPwCurrent.value, newPassword: localPwNext.value })
              localPwCurrent.value = ''
              localPwNext.value = ''
            }}>
              <${SettingRow} label="Change or disable local password">
                <div class="ds-inline ds-wrap">
                  <input type="password" aria-label="Current local password" autocomplete="current-password" placeholder="Current password"
                    value=${localPwCurrent.value} onInput=${e => { localPwCurrent.value = e.currentTarget.value }} />
                  <input type="password" aria-label="New local password" autocomplete="new-password" placeholder="New password"
                    value=${localPwNext.value} onInput=${e => { localPwNext.value = e.currentTarget.value }} />
                  <button type="submit" class="primary compact-btn" disabled=${!localPwCurrent.value || !localPwNext.value}>Change</button>
                  <button type="button" class="control compact-btn" disabled=${!localPwCurrent.value}
                    onClick=${() => { onLocalAuth('delete', { password: localPwCurrent.value }); localPwCurrent.value = '' }}>Disable protection</button>
                </div>
              <//>
            </form>
          ` : html`
            <form onSubmit=${e => {
              e.preventDefault()
              onLocalAuth('create', { password: localPwNext.value })
              localPwNext.value = ''
            }}>
              <${SettingRow} label="Set local device password">
                <div class="ds-inline">
                  <input type="password" aria-label="New local device password" autocomplete="new-password" placeholder="Create password"
                    value=${localPwNext.value} onInput=${e => { localPwNext.value = e.currentTarget.value }} />
                  <button type="submit" class="primary compact-btn" disabled=${!localPwNext.value}>Enable password</button>
                </div>
              <//>
            </form>
          `}

          <${SettingRow} label="Local login idle timeout (minutes)" hint="0 keeps local sessions signed in until logout (max 1440)">
            <div class="ds-inline">
              <input type="number" class="ds-num-sm" aria-label="Local login idle timeout in minutes" min="0" max="1440" disabled=${!canAdmin}
                value=${sessionTimeout.value} onInput=${e => { sessionTimeout.value = e.currentTarget.value }} />
              <button type="button" class="control compact-btn" disabled=${!canAdmin}
                onClick=${() => onCallRpc('setLocalAuthSessionTimeout', { timeoutMinutes: Number(sessionTimeout.value) || 0 }, 'Updated session timeout', 'access')}>Save</button>
            </div>
          <//>

          <h3 class="ds-section-h3">HTTPS / TLS & allowed hostnames</h3>
          <form onSubmit=${e => {
            e.preventDefault()
            const state = { mode: tlsMode.value }
            if (tlsMode.value === 'custom') {
              state.certificate = tlsCert.value.trim()
              state.privateKey = tlsKey.value.trim()
            }
            onCallRpc('setTLSState', { state }, 'Updated HTTPS / TLS mode', 'access')
            tlsKey.value = ''
          }}>
            <${SettingRow} label="TLS listener mode">
              <div class="ds-inline">
                <select aria-label="TLS listener mode" disabled=${!canAdmin} value=${tlsMode.value} onChange=${e => { tlsMode.value = e.currentTarget.value }}>
                  <option value="disabled">HTTP only (Recommended over Tailscale)</option>
                  <option value="self-signed">HTTPS with device self-signed certificate</option>
                  <option value="custom">HTTPS with custom PEM certificate</option>
                </select>
                ${tlsMode.value !== 'custom' && html`<button type="submit" class="control compact-btn" disabled=${!canAdmin}>Apply</button>`}
              </div>
            <//>
            ${tlsMode.value === 'custom' && html`
              <${SettingRow} label="Certificate PEM">
                <textarea class="ds-textarea" aria-label="TLS Certificate PEM" rows="3" placeholder="-----BEGIN CERTIFICATE-----" value=${tlsCert.value} onInput=${e => { tlsCert.value = e.currentTarget.value }}></textarea>
              <//>
              <${SettingRow} label="Private Key PEM" hint=${values.getTLSState?.privateKeyConfigured ? 'Private key stored on device · paste to replace' : ''}>
                <textarea class="ds-textarea" aria-label="TLS Private Key PEM" rows="3" placeholder="Paste PEM private key (never echoed back)" value=${tlsKey.value} onInput=${e => { tlsKey.value = e.currentTarget.value }}></textarea>
              <//>
              <div class="row ds-form-actions">
                <span class="spacer"></span>
                <button type="submit" class="primary compact-btn" disabled=${!canAdmin}>Save custom TLS</button>
              </div>
            `}
          </form>

          <${SettingRow} label="Extra allowed HTTP Host headers" hint="Comma-separated custom DNS names accepted by the device">
            <div class="ds-inline">
              <input type="text" class="ds-mono-input" aria-label="Extra allowed hostnames" placeholder="kvm.home.arpa" disabled=${!canAdmin}
                value=${extraHosts.value} onInput=${e => { extraHosts.value = e.currentTarget.value }} />
              <button type="button" class="control compact-btn" disabled=${!canAdmin}
                onClick=${() => onCallRpc('setExtraHostnames', { hostnames: extraHosts.value.split(',').map(s => s.trim()).filter(Boolean) }, 'Saved extra hostnames', 'access')}>Save</button>
            </div>
          <//>

          <h3 class="ds-section-h3">JetKVM Cloud</h3>
          <${SettingRow} label="Cloud adoption state" hint=${values.getCloudState?.url || ''}>
            <div class="ds-inline">
              <span>${values.getCloudState?.connected ? 'Connected to Cloud' : 'Not adopted in Cloud'}</span>
              ${values.getCloudState?.connected && html`
                <button type="button" class="control compact-btn" disabled=${!canAdmin}
                  onClick=${() => onCallRpc('deregisterDevice', {}, 'Deregistered device from JetKVM Cloud', 'access')}>Deregister</button>
              `}
            </div>
          <//>
          <form onSubmit=${e => {
            e.preventDefault()
            onCallRpc('setCloudUrl', { apiUrl: cloudApiUrl.value.trim(), appUrl: cloudAppUrl.value.trim() }, 'Updated Cloud coordinator URLs', 'access')
          }}>
            <${SettingRow} label="Cloud API & App URLs" hint="Override for self-hosted JetKVM Cloud">
              <div class="ds-inline ds-wrap">
                <input type="url" class="ds-mono-input" aria-label="Cloud API URL" disabled=${!canAdmin} value=${cloudApiUrl.value} onInput=${e => { cloudApiUrl.value = e.currentTarget.value }} />
                <input type="url" class="ds-mono-input" aria-label="Cloud App URL" disabled=${!canAdmin} value=${cloudAppUrl.value} onInput=${e => { cloudAppUrl.value = e.currentTarget.value }} />
                <button type="submit" class="control compact-btn" disabled=${!canAdmin}>Save</button>
              </div>
            <//>
          </form>
        `}

        ${tab === 'advanced' && html`
          <h3 class="ds-section-h3">Update channel & diagnostics</h3>
          <${SettingRow} label="Pre-release / Dev firmware channel" hint="Receive development builds before general rollout">
            <input type="checkbox" aria-label="Pre-release Dev firmware channel" disabled=${!canAdmin}
              checked=${!!values.getDevChannelState}
              onChange=${e => onCallRpc('setDevChannelState', { enabled: e.currentTarget.checked }, e.currentTarget.checked ? 'Switched to Dev update channel' : 'Switched to Stable update channel', 'advanced')} />
          <//>
          <${SettingRow} label="Custom Update API URL">
            <div class="ds-inline">
              <input type="url" class="ds-mono-input" aria-label="Custom Update API URL" disabled=${!canAdmin}
                value=${updateApiUrl.value} onInput=${e => { updateApiUrl.value = e.currentTarget.value }} />
              <button type="button" class="control compact-btn" disabled=${!canAdmin}
                onClick=${() => onCallRpc('setUpdateApiUrl', { url: updateApiUrl.value.trim() }, 'Saved Update API URL', 'advanced')}>Save</button>
            </div>
          <//>
          <${SettingRow} label="USB Serial / JTAG debugging state" hint="Firmware restricts changing setUsbDebuggingState to physical/WebRTC local sessions">
            <span>${values.getUsbDebuggingState?.active || values.getUsbDebuggingState?.enabled ? 'Enabled' : 'Disabled'}</span>
          <//>
          ${values.getVideoLogStatus && html`
            <${SettingRow} label="Encoder pipeline status">
              <span class="ds-mono">${typeof values.getVideoLogStatus === 'string' ? values.getVideoLogStatus : JSON.stringify(values.getVideoLogStatus)}</span>
            <//>
          `}
          ${caps.length > 0 && html`
            <${SettingRow} label=${'Negotiated firmware flags (' + caps.length + ')'}>
              <span class="caption">${caps.join(', ')}</span>
            <//>
          `}

          ${(!isMini || caps.includes('shell') || caps.includes('log_level') || caps.includes('local_loopback')) && html`
            <h3 class="ds-section-h3">Linux KVM developer controls</h3>
            ${caps.includes('shell') && html`
              <${SettingRow} label="Developer SSH mode">
                <input type="checkbox" aria-label="Developer SSH mode" disabled=${!canAdmin}
                  checked=${!!values.getDevModeState?.enabled}
                  onChange=${e => onCallRpc('setDevModeState', { enabled: e.currentTarget.checked }, 'Updated Developer mode', 'advanced')} />
              <//>
              <${SettingRow} label="SSH authorized_keys">
                <div class="ds-inline">
                  <input type="text" class="ds-mono-input" aria-label="SSH authorized key" placeholder="ssh-ed25519 AAAA…" disabled=${!canAdmin}
                    value=${sshAuthorizedKey.value} onInput=${e => { sshAuthorizedKey.value = e.currentTarget.value }} />
                  <button type="button" class="control compact-btn" disabled=${!canAdmin}
                    onClick=${() => onCallRpc('setSSHKeyState', { sshKey: sshAuthorizedKey.value.trim() }, 'Saved SSH key', 'advanced')}>Save key</button>
                </div>
              <//>
            `}
            ${caps.includes('local_loopback') && html`
              <${SettingRow} label="Bind web listener to loopback only (127.0.0.1)">
                <input type="checkbox" aria-label="Bind web listener to loopback only" disabled=${!canAdmin}
                  checked=${!!values.getLocalLoopbackOnly}
                  onChange=${e => onCallRpc('setLocalLoopbackOnly', { enabled: e.currentTarget.checked }, 'Updated loopback listener setting', 'advanced')} />
              <//>
            `}
            ${caps.includes('log_level') && html`
              <${SettingRow} label="Default firmware log level">
                <select aria-label="Default firmware log level" disabled=${!canAdmin}
                  value=${values.getDefaultLogLevel || 'INFO'}
                  onChange=${e => onCallRpc('setDefaultLogLevel', { level: e.currentTarget.value }, 'Set log level to ' + e.currentTarget.value, 'advanced')}>
                  ${['TRACE', 'DEBUG', 'INFO', 'WARN', 'ERROR'].map(lvl => html`<option key=${lvl} value=${lvl}>${lvl}</option>`)}
                </select>
              <//>
            `}
          `}

          <h3 class="ds-section-h3">Reset & maintenance</h3>
          <${SettingRow} label="Reboot JetKVM" hint="Restarts firmware; active sessions reconnect in ~8 seconds">
            <button type="button" class="control compact-btn" disabled=${!canAdmin}
              onClick=${() => onCallRpc('reboot', { force: true }, 'Rebooting JetKVM…', '')}>Reboot now</button>
          <//>
          <${SettingRow} label="Factory reset" hint="Erases all network settings, tokens, macros, and passwords on this JetKVM">
            ${confirmAct.value === 'factory'
              ? html`<div class="ds-inline ds-wrap">
                  <input type="text" class="ds-num-sm" aria-label="Type RESET to confirm factory reset" placeholder="Type RESET"
                    value=${resetPhrase.value} onInput=${e => { resetPhrase.value = e.currentTarget.value }} />
                  <button type="button" class="primary compact-btn" disabled=${!canAdmin || resetPhrase.value.trim() !== 'RESET'}
                    onClick=${() => { confirmAct.value = ''; resetPhrase.value = ''; onCallRpc('factoryReset', {}, 'Triggered factory reset', '') }}>Erase & reset</button>
                  <button type="button" class="control compact-btn" onClick=${() => { confirmAct.value = ''; resetPhrase.value = '' }}>Cancel</button>
                </div>`
              : html`<button type="button" class="control compact-btn" disabled=${!canAdmin} onClick=${() => { confirmAct.value = 'factory' }}>Factory reset…</button>`}
          <//>
        `}
      </div>
    </div>
  </section>`
}
