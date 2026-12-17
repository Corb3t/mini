const defaultMedia = {
  mac: [
    { id: 'mac-rec', filename: 'macos-recovery-27.img', size: '1.8 GB', source: 'TF Card', mounted: false },
    { id: 'mac-ubu', filename: 'ubuntu-24.04.2-arm64.iso', size: '2.6 GB', source: 'TF Card', mounted: false }
  ],
  unraid: [
    { id: 'unr-res', filename: 'unraid-7.0.1-usb-rescue.img', size: '820 MB', source: 'TF Card', mounted: false },
    { id: 'unr-mem', filename: 'memtest86-pro-11.iso', size: '148 MB', source: 'TF Card', mounted: false }
  ],
  windows: [
    { id: 'win-pe', filename: 'win11-24h2-pe-recovery.iso', size: '4.9 GB', source: 'microSD', mounted: false },
    { id: 'win-vio', filename: 'virtio-win-0.1.266.iso', size: '708 MB', source: 'microSD', mounted: true }
  ],
  server: [
    { id: 'pve-iso', filename: 'proxmox-ve_8.3-1.iso', size: '1.5 GB', source: 'microSD', mounted: false },
    { id: 'deb-net', filename: 'debian-12.9-netinst.iso', size: '630 MB', source: 'microSD', mounted: false }
  ],
  linux: [
    { id: 'lnx-ubu', filename: 'ubuntu-24.04.2-live.iso', size: '2.7 GB', source: 'microSD', mounted: false }
  ]
}

export function device(id, name, screen, ip, age, fields = {}) {
  const model = fields.model || (['mac', 'unraid'].includes(screen) ? 'JetKVM Mini' : 'JetKVM')
  const latency = fields.latency !== undefined ? fields.latency : 9
  const relay = !!fields.relay
  const fault = fields.fault || null
  const tailscaleIP = '100.101.20.' + ip
  const lanIP = '192.168.1.' + ip
  const ladder = fields.ladder || (
    fault === 'Offline'
      ? [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Failed', detail: 'Peer handshake timed out' },
          { id: 't2', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Failed', detail: 'No local mDNS reply' }
        ]
      : relay
      ? [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Failed', detail: 'UDP NAT hole-punch blocked' },
          { id: 't2', tier: 'Tailscale DERP (nyc)', endpoint: 'derp-nyc.tailscale.com', state: 'Selected', detail: (latency || 44) + ' ms relayed stream' },
          { id: 't3', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Skipped', detail: 'Remote subnet' }
        ]
      : [
          { id: 't1', tier: 'Tailscale Direct UDP', endpoint: tailscaleIP + ':41641', state: 'Selected', detail: (latency || 7) + ' ms WireGuard direct' },
          { id: 't2', tier: 'LAN Bonjour (_jetkvm._tcp)', endpoint: lanIP + ':443', state: 'Standby', detail: '1 ms local mDNS ready' },
          { id: 't3', tier: 'Tailscale DERP (ord)', endpoint: 'derp-ord.tailscale.com', state: 'Skipped', detail: 'Direct path active' }
        ]
  )

  return {
    id,
    name,
    screen,
    age,
    model,
    ip: tailscaleIP,
    lanIP,
    host: id + '-kvm.demo.invalid',
    ssh: fields.ssh !== undefined ? fields.ssh : id + '.demo.invalid',
    latency,
    layout: 'US',
    quality: 'Auto',
    agent: null,
    role: null,
    fault,
    lcdPage: 0,
    tempC: model === 'JetKVM Mini' ? 41 : 39,
    firmware: model === 'JetKVM Mini' ? '0.4.8-p4' : '0.5.3-rv',
    bitrateMbps: model === 'JetKVM Mini' ? 3.4 : 4.8,
    fps: model === 'JetKVM Mini' ? 30 : 60,
    media: (defaultMedia[screen] || []).map(m => ({ ...m })),
    ladder,
    pendingApproval: null,
    ...fields
  }
}

export const isAuthFault = d => !!d && ['Needs token', 'Token invalid', 'API off'].includes(d.fault)
export const isUsbDetached = d => !!d?.isLive && (d.usbState || '').toLowerCase() === 'not attached'
export function suggestedOsDisplay(d) {
  if (!d?.isLive || d.fault !== 'No HDMI' || !d.osServicesConnected || d.tokenRole !== 'Admin') return null
  const list = d.osServicesAvailableDisplays || []
  if (!list.length) return null
  if (!d.osServicesVideoEnabledSetting || !list.includes(d.osServicesCaptureDisplay || '')) {
    return list[0]
  }
  return null
}
export const online = d => !!d && d.fault !== 'Offline'
export const connected = d => online(d) && d.agent && !d.expired && !d.paused
export const available = d => !!d && !d.fault
export const controlled = d => connected(d) && d.role === 'Control' && !d.taken
export const status = d => d.fault || 'Online'
export const platform = d => ({ mac: 'macOS', unraid: 'Unraid OS', windows: 'Windows', linux: 'Linux', server: 'Proxmox VE' })[d.screen] || 'Linux'

export function deriveFleetBadge({ total = 0, online: onlineCount = 0, faults = 0, activeMCP = 0 }) {
  if (total === 0) {
    return { text: '', isAlert: false, isMCP: false, label: 'JetKVM Command Center: No devices configured' }
  }
  if (faults > 0) {
    const text = faults === 1 ? '1 issue' : faults + ' issues'
    return { text, isAlert: true, isMCP: false, label: 'JetKVM Command Center alert: ' + text }
  }
  if (activeMCP > 0) {
    return {
      text: activeMCP + ' MCP',
      isAlert: false,
      isMCP: true,
      label: 'JetKVM Command Center: ' + onlineCount + ' online, ' + activeMCP + ' active MCP sessions'
    }
  }
  return {
    text: String(onlineCount),
    isAlert: false,
    isMCP: false,
    label: 'JetKVM Command Center: ' + onlineCount + ' online'
  }
}

export function age(d) {
  if (d.age == null) return 'No capture'
  const s = d.age
  return s < 1 ? 'Just now' : s < 60 ? s + 's ago' : s < 3600 ? Math.floor(s / 60) + 'm ago' : Math.floor(s / 3600) + 'h ago'
}

export function warning(d) {
  if (!d || !d.fault) return ''
  if (d.fault === 'Token invalid') return d.authError || 'API token rejected (401). Paste a valid jk_… token in Settings.'
  if (d.fault === 'API off') return d.authError || 'API access is off or role insufficient (403). Paste an Admin or Control token in Settings.'
  if (d.isLive && d.fault === 'No HDMI') {
    const nextDisp = suggestedOsDisplay(d)
    if (nextDisp) {
      return d.osServicesVideoEnabledSetting
        ? 'OS Services capture is set to Display ' + (d.osServicesCaptureDisplay || '1') + ', but host reports Display ' + nextDisp + '.'
        : 'No physical HDMI · OS Services connected (Display ' + nextDisp + ' ready).'
    }
    if (isUsbDetached(d)) {
      return 'No HDMI signal & USB detached. Check cables or connect via SSH.'
    }
    if (d.osServicesConnected) {
      return 'No HDMI signal · OS Services ' + (d.osServicesVersion || '') + ' active over USB.'
    }
  }
  return ({
    'Needs token': 'API token required to read screen & telemetry. Click Connect token.',
    Offline: 'KVM offline. Check its Tailscale connection and retry.',
    Busy: 'KVM busy. This snapshot is stale. Retry in a few seconds.',
    'No HDMI': 'No HDMI signal. Wake the host over USB or check the video cable.'
  })[d.fault] || d.fault
}
