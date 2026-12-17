export const WIDGET_TONES = [
  { tone: 1, label: 'Green', hex: '#4ade80' },
  { tone: 2, label: 'Sky', hex: '#38bdf8' },
  { tone: 3, label: 'Violet', hex: '#c084fc' },
  { tone: 4, label: 'Amber', hex: '#fbbf24' },
  { tone: 5, label: 'Alert', hex: '#f87171' }
]

export function deskToneHex(tone) {
  const hit = WIDGET_TONES.find(t => t.tone === Number(tone))
  return hit ? hit.hex : '#38bdf8'
}

export const SPARK_PRESETS = [
  ['pulse', 'Pulse', [58, 62, 60, 66, 71, 68, 74, 77, 73, 79, 83, 80, 86, 84, 89, 87]],
  ['climb', 'Climb', [22, 26, 31, 35, 40, 45, 51, 56, 61, 66, 72, 77, 82, 86, 91, 95]],
  ['steady', 'Steady', [64, 65, 64, 66, 65, 65, 64, 65, 66, 65, 64, 65, 65, 66, 65, 65]],
  ['none', 'Off', []]
]

export const WIDGET_PRESET_GROUPS = [
  {
    label: 'Homelab & Studio (Desk Hub 15s)',
    requiresHub: true,
    items: [
      ['deskhub:auto', 'Auto (Host & Active Print)'],
      ['deskhub:array', 'Alexandria · Unraid Array'],
      ['deskhub:dock', 'Alexandria · Docker Fleet'],
      ['deskhub:ram', 'Mac mini · Memory & CPU'],
      ['deskhub:ssd', 'SupaFast · NVMe Scratch'],
      ['deskhub:print', 'Bambu X2D · Print Job'],
      ['deskhub:spools', 'AMS 2 Pro · Filament Spools'],
      ['deskhub:orb', 'Mac mini · OrbStack'],
      ['deskhub:site', 'Cloudflare · corbet.app Edge'],
      ['deskhub:tail', 'Tailscale · Mesh Status'],
      ['deskhub:sync', 'GitHub · Repo Autosync']
    ]
  },
  {
    label: 'On-Device KVM (Live 15s)',
    requiresHub: false,
    items: [
      ['ondevice:link', 'KVM · Video & USB Link'],
      ['ondevice:mcp', 'KVM · MCP & Agent Guard']
    ]
  },
  {
    label: 'Custom',
    requiresHub: false,
    items: [
      ['custom:custom', 'Custom Dashboard Card']
    ]
  }
]

export const DEMO_DESK_CARDS = {
  array: {
    title: 'Alexandria',
    tag: 'SIM',
    value: '82.2%',
    tone: 1,
    bars: [81, 81, 81, 81, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82],
    rows: [['Array', '89.7/109.1 TB'], ['SSD', '553/952 GB'], ['State', 'STARTED']],
    ttlSec: 900
  },
  dock: {
    title: 'Docker Fleet',
    tag: 'SIM',
    value: '24 up',
    tone: 1,
    bars: [92, 92, 92, 96, 96, 96, 96, 96, 96, 96, 96, 96, 96, 96, 96, 96],
    rows: [['Running', '24 / 25'], ['Tunnels', 'Healthy'], ['Unraid', '6.12']],
    ttlSec: 300
  },
  ram: {
    title: 'Mac mini',
    tag: 'SIM',
    value: '12.0 GB',
    tone: 3,
    bars: [74, 75, 75, 74, 75, 76, 75, 75, 76, 75, 75, 74, 75, 75, 75, 75],
    rows: [['CPU', '25%'], ['Power', 'AC'], ['RAM', '16 GB']],
    ttlSec: 60
  },
  ssd: {
    title: 'SupaFast SSD',
    tag: 'SIM',
    value: '1.4 TB free',
    tone: 2,
    bars: [32, 32, 33, 33, 33, 34, 34, 34, 35, 35, 35, 35, 35, 35, 36, 36],
    rows: [['Used', '612 GB / 2 TB'], ['Bus', 'TB4 40Gb'], ['Mount', 'Online']],
    ttlSec: 300
  },
  print: {
    title: 'Bambu X2D',
    tag: 'SIM',
    value: '68% · 41m',
    tone: 1,
    bars: [12, 18, 24, 30, 35, 40, 44, 48, 52, 55, 58, 61, 63, 65, 67, 68],
    rows: [['Nozzle', '220 / 220 C'], ['Bed', '60 C · PEI'], ['Layer', '184 / 270']],
    ttlSec: 60
  },
  spools: {
    title: 'AMS 2 Pro',
    tag: 'SIM',
    value: '18% RH',
    tone: 2,
    bars: [26, 25, 24, 24, 23, 22, 22, 21, 20, 20, 19, 19, 19, 18, 18, 18],
    rows: [['A1 PLA', 'Matte Ash'], ['A2 PETG', 'HF Black'], ['Dryer', 'Idle']],
    ttlSec: 300
  },
  orb: {
    title: 'OrbStack',
    tag: 'SIM',
    value: '4 running',
    tone: 2,
    bars: [28, 30, 29, 31, 30, 32, 31, 30, 29, 31, 33, 32, 30, 31, 32, 31],
    rows: [['Engine', 'Ready'], ['Memory', '1.8 GB'], ['Arch', 'arm64']],
    ttlSec: 120
  },
  site: {
    title: 'corbet.app',
    tag: 'SIM',
    value: '200 OK',
    tone: 1,
    bars: [88, 90, 89, 91, 90, 92, 91, 90, 89, 91, 92, 90, 91, 92, 90, 92],
    rows: [['Edge', 'Cloudflare'], ['Latency', '19 ms'], ['TLS', 'Valid']],
    ttlSec: 300
  },
  tail: {
    title: 'Tailscale',
    tag: 'SIM',
    value: 'Direct UDP',
    tone: 2,
    bars: [84, 85, 86, 85, 87, 86, 88, 87, 86, 88, 87, 89, 88, 87, 89, 88],
    rows: [['Tailnet', 'dog-basilisk'], ['Relay', 'None'], ['Peers', 'Online']],
    ttlSec: 180
  },
  sync: {
    title: 'Git Autosync',
    tag: 'SIM',
    value: 'Clean',
    tone: 1,
    bars: [70, 70, 72, 70, 70, 74, 70, 70, 72, 70, 70, 75, 70, 70, 72, 70],
    rows: [['Cadence', '15m launchd'], ['Dirty', '0 repos'], ['Hub', 'GitHub']],
    ttlSec: 300
  }
}

export function synthesizeClientOnDeviceCard(d, faceId = 'link') {
  if (!d) {
    return {
      title: 'JetKVM Mini',
      tag: 'LIVE',
      value: '--',
      tone: 2,
      bars: [],
      rows: [],
      ttlSec: 120
    }
  }
  const tag = d.isLive ? 'LIVE' : 'SIM'
  if (faceId === 'mcp') {
    const liveAgents = Array.isArray(d.liveAgents) ? d.liveAgents : []
    const count = d.isLive ? liveAgents.length : Number(d.mcp || (d.agent ? 1 : 0))
    const actor = String(liveAgents[0]?.agent || d.lastAgentName || d.agent || 'Idle').slice(0, 16)
    const action = String(liveAgents[0]?.action || d.agentAction || (d.auditChainIntact ? 'Audit verified' : 'Read-only ready')).slice(0, 16)
    const role = String(d.tokenRole || d.role || 'Control').slice(0, 16)
    const level = Math.min(100, Math.max(14, count * 32 + 16))
    return {
      title: String(d.name + ' MCP').slice(0, 24),
      tag,
      value: count === 0 ? '0 active' : count + ' active',
      tone: count > 0 ? 3 : 1,
      bars: [18, 22, 18, 26, 30, 24, 28, 36, 40, 34, 42, 48, 44, 52, 58, level],
      rows: [['Agent', actor], ['Last op', action], ['Role', role]],
      ttlSec: 120
    }
  }
  const res = String(d.resolutionLabel || (d.fault === 'No HDMI' ? 'No HDMI' : d.qualityLabel || '1920 × 1080')).slice(0, 18)
  const usbRaw = String(d.usbState || (d.isLive ? 'Unknown' : 'Configured'))
  const usb = usbRaw.toLowerCase() === 'configured' ? 'HID ready' : usbRaw.slice(0, 16)
  const rtt = Number(d.latency ?? d.ms ?? 0)
  const rttStr = rtt > 0 ? rtt + ' ms' : 'Direct'
  const pathStr = d.relay ? ('Relay ' + (d.relayCode || '')).trim() : 'Direct WireGuard'
  const linkOk = res !== 'No HDMI' && res !== '—'
  const barVal = rtt > 0 ? Math.max(15, Math.min(95, 100 - Math.min(80, rtt))) : 80
  return {
    title: String(d.name || 'JetKVM Mini').slice(0, 24),
    tag,
    value: res,
    tone: linkOk ? 2 : 4,
    bars: [68, 72, 70, 74, 75, 73, 76, 78, 74, 77, 79, 76, 80, 78, 82, barVal],
    rows: [['USB HID', usb], ['Tailscale', rttStr.slice(0, 16)], ['Path', pathStr.slice(0, 16)]],
    ttlSec: 120
  }
}

export function resolvePresetCard(d, presetKey, liveDeskHubCards = {}) {
  const [mode, faceId] = String(presetKey || 'deskhub:auto').split(':')
  if (mode === 'ondevice') {
    return { ...synthesizeClientOnDeviceCard(d, faceId || 'link'), mode: 'ondevice', faceId: faceId || 'link' }
  }
  if (mode === 'deskhub') {
    const pickAutoFace = d?.screen === 'unraid' ? 'array' : 'ram'
    const lookup = faceId === 'auto' ? pickAutoFace : faceId
    if (d?.isLive && faceId === 'auto' && d?.deskCard?.mode === 'deskhub') {
      return {
        ...d.deskCard,
        rows: (d.deskCard.rows || []).map(r => [...r]),
        bars: [...(d.deskCard.bars || [])],
        mode: 'deskhub',
        faceId: 'auto'
      }
    }
    const hubHit = liveDeskHubCards?.[lookup]
    const fallback = d?.isLive ? synthesizeClientOnDeviceCard(d, 'link') : (DEMO_DESK_CARDS[lookup] || DEMO_DESK_CARDS.ram)
    const src = hubHit || fallback
    return {
      title: src.title,
      tag: d?.isLive ? 'LIVE' : 'SIM',
      value: src.value,
      tone: src.tone || 2,
      bars: [...(src.bars || [])],
      rows: (src.rows || []).map(r => [...r]),
      ttlSec: src.ttlSec || 120,
      mode: 'deskhub',
      faceId: faceId || 'auto'
    }
  }
  const existing = d?.deskCard
  if (existing) {
    return {
      title: existing.title || d?.name || 'Custom Card',
      tag: 'CUSTOM',
      value: existing.value || 'Ready',
      tone: existing.tone || 2,
      bars: [...(existing.bars || [])],
      rows: (existing.rows || []).map(r => [...r]),
      ttlSec: 3600,
      mode: 'custom',
      faceId: 'custom'
    }
  }
  return {
    title: String(d?.name || 'Studio Card').slice(0, 24),
    tag: 'CUSTOM',
    value: 'Nominal',
    tone: 1,
    bars: [...SPARK_PRESETS[0][2]],
    rows: [['Host', String(d?.name || 'Mini').slice(0, 16)], ['Link', 'Tailscale'], ['Guard', 'Active']],
    ttlSec: 3600,
    mode: 'custom',
    faceId: 'custom'
  }
}
