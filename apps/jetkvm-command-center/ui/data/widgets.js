import { formatUptime } from './model.js'
import { MAC_FACE_META, isMacFaceLayout, normalizeMacFaceId, demoMacTelemetry, normalizeMacTelemetry } from '../mac_faces.js'
import {
  BAMBU_FACE_META,
  UNRAID_FACE_META,
  isBambuFaceLayout,
  isUnraidFaceLayout,
  normalizeBambuFaceId,
  normalizeUnraidFaceId,
  demoBambuTelemetry,
  demoUnraidTelemetry,
  normalizeBambuTelemetry,
  normalizeUnraidTelemetry
} from '../homelab_faces.js'

export const WIDGET_TONES = [
  { tone: 0, label: 'Auto', hex: 'conic-gradient(#4ade80,#38bdf8,#c084fc,#fbbf24,#f87171,#4ade80)' },
  { tone: 1, label: 'Green', hex: '#4ade80' },
  { tone: 2, label: 'Sky', hex: '#38bdf8' },
  { tone: 3, label: 'Violet', hex: '#c084fc' },
  { tone: 4, label: 'Amber', hex: '#fbbf24' },
  { tone: 5, label: 'Alert', hex: '#f87171' }
]

export function deskToneHex(tone) {
  const hit = WIDGET_TONES.find(t => t.tone === Number(tone) && t.tone > 0)
  return hit ? hit.hex : '#38bdf8'
}

export const DESK_HUB_FACE_ORDER = [
  ['array', 'Alexandria · Unraid Array'],
  ['dock', 'Alexandria · Docker Fleet'],
  ['ram', 'Mac mini · Memory & CPU'],
  ['ssd', 'SupaFast · NVMe Scratch'],
  ['orb', 'Mac mini · OrbStack'],
  ['print', 'Mother Mary · Print Job'],
  ['nozzle', 'Mother Mary · Thermal'],
  ['spools', 'AMS 2 Pro · Spools'],
  ['site', 'Cloudflare · corbet.app'],
  ['tunnel', 'Cloudflare · Edge Tunnel'],
  ['tail', 'Tailscale · Mesh Latency'],
  ['kvm', 'Homelab · JetKVM Fleet'],
  ['sync', 'GitHub · Repo Autosync'],
  ['draw', 'Draw Things · Studio API']
]

export const WIDGET_PRESET_GROUPS = [
  {
    label: 'Mac mini · 240×240 Telemetry (Live 2s)',
    requiresHub: false,
    items: MAC_FACE_META.map(f => ['macface:' + f.id, f.num + ' ' + f.name + ' · ' + f.summary])
  },
  {
    label: 'Unraid Homelab · 240×240 Unified (Live)',
    requiresHub: false,
    items: UNRAID_FACE_META.map(f => ['unraidface:' + f.id, f.num + ' ' + f.name + ' · ' + f.summary])
  },
  {
    label: 'Bambu Lab X2D · 240×240 Unified (Live)',
    requiresHub: false,
    items: BAMBU_FACE_META.map(f => ['bambuface:' + f.id, f.num + ' ' + f.name + ' · ' + f.summary])
  },
  {
    label: 'Homelab & Studio (Desk Hub 15s)',
    requiresHub: true,
    items: [
      ['deskhub:auto', 'Auto (Active Host Feed)'],
      ...DESK_HUB_FACE_ORDER.map(([fid, lbl]) => ['deskhub:' + fid, lbl])
    ]
  },
  {
    label: 'This Mini Hardware (Live 15s)',
    requiresHub: false,
    items: [
      ['ondevice:link', 'This Mini · Video & USB Link'],
      ['ondevice:health', 'This Mini · System Health & Traffic'],
      ['ondevice:mcp', 'This Mini · MCP & Audit Guard']
    ]
  },
  {
    label: 'Composite (Mix Live Data Points)',
    requiresHub: false,
    items: [
      ['composite:homelab', 'Homelab Pulse (NAS + Docker + KVM)', true],
      ['composite:macdesk', 'Mac Studio Desk (RAM + Swap + KVM)', true],
      ['composite:maker', '3D Print Bench (Job + Nozzle + AMS)', true],
      ['composite:custom', 'Custom Composite (Pick Any Points)', false]
    ]
  }
]

const DEMO_DESK_CARDS = {
  array: {
    title: 'Alexandria',
    tag: 'SIM',
    value: '82.2%',
    tone: 1,
    bars: [81, 81, 81, 81, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82, 82],
    rows: [['Array', '89.7/109.1 TB'], ['SSD', '553/952 GB'], ['State', 'STARTED']],
    allRows: [['Array', '89.7/109.1 TB'], ['SSD', '553/952 GB'], ['State', 'STARTED'], ['Bad', '0'], ['Hot', '36C']],
    ttlSec: 900
  },
  dock: {
    title: 'Docker',
    tag: 'SIM',
    value: '46/82',
    tone: 2,
    bars: [56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56],
    rows: [['Stopped', '36'], ['CPU', '17.8%'], ['Memory', '18.1/31.3 GB']],
    allRows: [['Stopped', '36'], ['CPU', '17.8%'], ['Memory', '18.1/31.3 GB'], ['Uptime', '9d 18h']],
    ttlSec: 300
  },
  ram: {
    title: 'Mac mini',
    tag: 'SIM',
    statusTag: 'macOS',
    value: '12.0 GB',
    tone: 3,
    bars: [74, 75, 75, 74, 75, 76, 75, 75, 76, 75, 75, 74, 75, 75, 75, 75],
    rows: [['CPU', '35%'], ['Battery', 'AC'], ['RAM', '16 GB']],
    allRows: [['CPU', '35%'], ['Battery', 'AC'], ['RAM', '16 GB'], ['Press', 'Normal'], ['Swap', '444M']],
    ttlSec: 60
  },
  ssd: {
    title: 'SupaFast',
    tag: 'SIM',
    value: '294 GB',
    tone: 2,
    bars: [68, 68, 68, 69, 69, 69, 69, 69, 69, 69, 69, 69, 69, 69, 69, 69],
    rows: [['Free', '294 GB'], ['Capacity', '931 GB'], ['Used', '69%']],
    ttlSec: 300
  },
  orb: {
    title: 'OrbStack',
    tag: 'SIM',
    value: '6 up',
    tone: 2,
    bars: [85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85],
    rows: [['Running', '6/7'], ['Stopped', '1'], ['Images', '13']],
    ttlSec: 120
  },
  print: {
    title: 'Mother Mary',
    tag: 'SIM',
    statusTag: 'RUNNING',
    value: '68%',
    tone: 1,
    bars: [12, 18, 24, 30, 35, 40, 44, 48, 52, 55, 58, 61, 63, 65, 67, 68],
    rows: [['State', 'RUNNING'], ['Layer', '184/270'], ['Left', '41m']],
    allRows: [['State', 'RUNNING'], ['Layer', '184/270'], ['Left', '41m'], ['Nozzle', '220C'], ['Bed', '60C']],
    ttlSec: 60
  },
  nozzle: {
    title: 'Mother Mary Temp',
    tag: 'SIM',
    value: '220C',
    tone: 4,
    bars: [42, 55, 68, 79, 86, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88],
    rows: [['Nozzle', '220C'], ['Bed', '60C'], ['Chamber', '37C']],
    allRows: [['Nozzle', '220C'], ['Bed', '60C'], ['Chamber', '37C'], ['State', 'RUNNING']],
    ttlSec: 60
  },
  spools: {
    title: 'AMS 2 Pro',
    tag: 'SIM',
    statusTag: 'RH 15%',
    value: '83%',
    tone: 1,
    bars: [84, 84, 84, 84, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83],
    rows: [['A1 PLA', '100%'], ['A2 PLA', '100%'], ['A3 PLA', '100%']],
    allRows: [['A1 PLA', '100%'], ['A2 PLA', '100%'], ['A3 PLA', '100%'], ['A4 PLA', '83%']],
    ttlSec: 300
  },
  site: {
    title: 'corbet.app',
    tag: 'SIM',
    value: '56 ms',
    tone: 1,
    bars: [76, 78, 77, 79, 75, 77, 78, 76, 77, 78, 76, 77, 79, 78, 77, 78],
    rows: [['HTTP', '200'], ['Cache', 'DYNAMIC'], ['POP', 'DTW']],
    ttlSec: 300
  },
  tunnel: {
    title: 'CF Tunnel',
    tag: 'SIM',
    value: '56 ms',
    tone: 1,
    bars: [76, 78, 77, 79, 75, 77, 78, 76, 77, 78, 76, 77, 79, 78, 77, 78],
    rows: [['Edge', '56 ms'], ['HTTP', '200'], ['POP', 'DTW']],
    ttlSec: 300
  },
  tail: {
    title: 'Tailscale',
    tag: 'SIM',
    value: '8 ms',
    tone: 2,
    bars: [90, 91, 92, 91, 92, 90, 92, 91, 92, 93, 91, 92, 92, 91, 92, 92],
    rows: [['MacMini', '11 ms'], ['Alexandria', '6 ms'], ['Peers', '7/9']],
    ttlSec: 180
  },
  kvm: {
    title: 'JetKVM Fleet',
    tag: 'SIM',
    value: '2 up',
    tone: 1,
    bars: [],
    rows: [['MacMini', '11 ms'], ['Alexandria', '6 ms'], ['USB', '0 attached']],
    ttlSec: 180
  },
  sync: {
    title: 'Git sync',
    tag: 'SIM',
    value: 'Clean',
    tone: 1,
    bars: [88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88],
    rows: [['Repos', '31'], ['Clean', '31/31'], ['Dirty', '0']],
    ttlSec: 300
  },
  draw: {
    title: 'Draw Things',
    tag: 'SIM',
    value: 'Idle',
    tone: 3,
    bars: [],
    rows: [['API', ':7865'], ['Status', 'Stopped'], ['Host', 'MacBook']],
    ttlSec: 300
  }
}

function effectiveHubCards(d, liveDeskHubCards = {}) {
  if (d?.isLive) {
    return liveDeskHubCards && typeof liveDeskHubCards === 'object' ? liveDeskHubCards : {}
  }
  return DEMO_DESK_CARDS
}

export function inferAutoHubFace(d, liveDeskHubCards = {}) {
  const cards = effectiveHubCards(d, liveDeskHubCards)
  if (d?.deskCard?.mode === 'deskhub' && d.deskCard.faceId && d.deskCard.faceId !== 'auto' && cards[d.deskCard.faceId]) {
    return d.deskCard.faceId
  }
  if (d?.deskCard?.title) {
    const match = Object.entries(cards).find(([, c]) => c?.title === d.deskCard.title)
    if (match) return match[0]
  }
  const preferred = d?.screen === 'unraid' ? 'array' : 'ram'
  if (cards[preferred]) return preferred
  const firstKey = Object.keys(cards)[0]
  return firstKey || preferred
}

export function formatRateBps(bps) {
  const n = Number(bps || 0)
  if (!Number.isFinite(n) || n <= 0) return '0 B/s'
  if (n < 1024) return Math.round(n) + ' B/s'
  if (n < 1024 * 1024) {
    const kb = n / 1024
    return (kb < 10 ? kb.toFixed(1) : Math.round(kb)) + ' KB/s'
  }
  const mbps = (n * 8) / 1_000_000
  return (mbps < 10 ? mbps.toFixed(1) : Math.round(mbps)) + ' Mbps'
}

function formatResetReason(raw) {
  const s = String(raw || '').trim().toLowerCase()
  if (!s) return 'Normal'
  if (s.includes('power')) return 'Power-on'
  if (s.includes('sw') || s.includes('soft')) return 'Software'
  if (s.includes('wdt') || s.includes('watch')) return 'Watchdog'
  if (s.includes('brown')) return 'Brownout'
  if (s.includes('panic')) return 'Panic'
  return s.slice(0, 14)
}

const HOST_POINT_SPECS = [
  ['host:cpu', 'Host CPU Usage'],
  ['host:ram', 'Host Memory Usage'],
  ['host:load', 'Host 1m Load'],
  ['host:lock', 'Host Session State']
]

const KVM_POINT_SPECS = [
  ['kvm:res', 'Video Resolution'],
  ['kvm:fps', 'Video Frame Rate'],
  ['kvm:usb', 'USB HID State'],
  ['kvm:rtt', 'Tailscale RTT'],
  ['kvm:path', 'WireGuard Path'],
  ['kvm:net', 'Mini Traffic (TX+RX)'],
  ['kvm:tx', 'Mini TX Rate'],
  ['kvm:rx', 'Mini RX Rate'],
  ['kvm:lan', 'LAN IPv4'],
  ['kvm:tsip', 'Tailscale IP'],
  ['kvm:wifi', 'Wi-Fi / Link'],
  ['kvm:viewers', 'Active Streams'],
  ['kvm:mcp', 'Active MCP Agents'],
  ['kvm:agent', 'Last MCP Agent'],
  ['kvm:op', 'Last MCP Operation'],
  ['kvm:role', 'API Token Role'],
  ['kvm:audit', 'MicroSD Audit Ledger'],
  ['kvm:jiggler', 'Mouse Jiggler'],
  ['kvm:os', 'OS Services USB'],
  ['kvm:media', 'Virtual Media'],
  ['kvm:display', 'LCD Backlight & Rot'],
  ['kvm:reset', 'Last Boot Reason'],
  ['kvm:uptime', 'Firmware Uptime'],
  ['kvm:fw', 'Firmware Version']
]

export function resolveDataPoint(pointId, d, liveDeskHubCards = {}) {
  if (!pointId || pointId === 'none' || !d) return null
  const cards = effectiveHubCards(d, liveDeskHubCards)
  const parts = String(pointId).split(':')

  if (parts[0] === 'dh' && parts.length >= 3) {
    const face = parts[1] === 'auto' ? inferAutoHubFace(d, liveDeskHubCards) : parts[1]
    const card = (parts[1] === 'auto' && d.isLive && d.deskCard?.mode === 'deskhub' ? d.deskCard : null) || cards[face]
    if (!card) {
      return { label: face, value: '--', tone: 4, bars: [], sourceTitle: d.name || 'Mini' }
    }
    if (parts[2] === 'tag' && card.statusTag) {
      return {
        label: face === 'spools' ? 'AMS RH' : 'Status',
        value: String(card.statusTag),
        tone: Number(card.tone || 2),
        bars: Array.isArray(card.bars) ? card.bars : [],
        sourceTitle: String(card.title || d.name)
      }
    }
    if (parts[2] === 'row' && parts.length >= 4) {
      const idx = Number(parts[3])
      const sourceRows = Array.isArray(card.allRows) && card.allRows.length ? card.allRows : card.rows
      const pair = sourceRows?.[idx]
      if (Array.isArray(pair) && pair.length >= 2) {
        return {
          label: String(pair[0]),
          value: String(pair[1]),
          tone: Number(card.tone || 2),
          bars: Array.isArray(card.bars) ? card.bars : [],
          sourceTitle: String(card.title || d.name)
        }
      }
    }
    return {
      label: String(card.title || face),
      value: String(card.value ?? '--'),
      tone: Number(card.tone || 2),
      bars: Array.isArray(card.bars) ? card.bars : [],
      sourceTitle: String(card.title || d.name)
    }
  }

  const rttBars = d.isLive
    ? (Array.isArray(d.rttHistory) ? d.rttHistory : [])
    : [88, 89, 90, 89, 91, 90, 90, 91, 92, 90, 91, 91]

  if (parts[0] === 'host') {
    const hf = parts[1] || ''
    if (hf === 'cpu') {
      const val = d.hostCpuPct != null ? Math.round(d.hostCpuPct) + '%' : (!d.isLive ? '14%' : '--')
      return { label: 'Host CPU', value: val, tone: (d.hostCpuPct != null && d.hostCpuPct >= 85) ? 4 : 1, bars: rttBars, sourceTitle: d.name }
    }
    if (hf === 'ram') {
      const val = d.hostMemPct != null ? d.hostMemPct + '%' : (!d.isLive ? '58%' : '--')
      return { label: 'Host RAM', value: val, tone: (d.hostMemPct != null && d.hostMemPct >= 90) ? 4 : 1, bars: rttBars, sourceTitle: d.name }
    }
    if (hf === 'load') {
      const val = d.hostLoad1m != null ? Number(d.hostLoad1m).toFixed(1) : (!d.isLive ? '1.2' : '--')
      return { label: 'Load 1m', value: val, tone: 2, bars: rttBars, sourceTitle: d.name }
    }
    if (hf === 'lock') {
      const val = d.hostSensitiveContext
        ? 'Secure input'
        : d.hostSessionLocked === true
        ? 'Locked'
        : d.hostSessionLocked === false
        ? 'Unlocked'
        : (!d.isLive ? 'Unlocked' : '--')
      return { label: 'Session', value: val, tone: (d.hostSensitiveContext || d.hostSessionLocked) ? 4 : 1, bars: [], sourceTitle: d.name }
    }
    return null
  }

  const field = parts.length >= 2 ? parts[1] : pointId
  const mcpBars = d.isLive
    ? (Array.isArray(d.mcpHistory) ? d.mcpHistory : [])
    : [16, 16, 16, 44, 44, 16, 16, 44, 16, 16, 16, 44]
  const netBars = d.isLive
    ? (Array.isArray(d.netHistory) ? d.netHistory : [])
    : [22, 28, 35, 42, 38, 48, 44, 52, 46, 40, 44, 50]
  const liveAgents = Array.isArray(d.liveAgents) ? d.liveAgents : []
  const mcpCount = d.isLive ? liveAgents.length : Number(d.mcp || (d.agent ? 1 : 0))
  const txBps = d.isLive ? (d.netTxBps ?? 0) : Math.round((d.bitrateMbps || 3.2) * 125000)
  const rxBps = d.isLive ? (d.netRxBps ?? 0) : 14200

  switch (field) {
    case 'res': {
      const r = String(d.resolutionLabel || (!d.isLive ? (d.fault === 'No HDMI' ? 'No HDMI' : d.qualityLabel || '1920 × 1080') : 'No HDMI'))
      const ok = r !== 'No HDMI' && r !== '—'
      return { label: 'Video', value: r, tone: ok ? 2 : 4, bars: rttBars, sourceTitle: d.name }
    }
    case 'fps':
      return { label: 'FPS', value: d.fps != null ? d.fps + ' fps' : (!d.isLive ? '30 fps' : '--'), tone: 2, bars: rttBars, sourceTitle: d.name }
    case 'usb': {
      const raw = String(d.usbState || (d.isLive ? 'Unknown' : 'Configured'))
      const ready = raw.toLowerCase() === 'configured'
      return { label: 'USB HID', value: ready ? 'HID ready' : raw, tone: ready ? 1 : 4, bars: rttBars, sourceTitle: d.name }
    }
    case 'rtt': {
      const rtt = Number(d.latency ?? 0)
      return { label: 'Tailscale', value: rtt > 0 ? rtt + ' ms' : 'Direct', tone: rtt >= 80 ? 4 : 2, bars: rttBars, sourceTitle: d.name }
    }
    case 'path': {
      const p = d.relay ? ('Relay ' + (d.relayCode || '')).trim() : 'Direct UDP'
      return { label: 'Path', value: p, tone: d.relay ? 4 : 2, bars: rttBars, sourceTitle: d.name }
    }
    case 'net':
      return { label: 'Traffic', value: formatRateBps(txBps + rxBps), tone: 2, bars: netBars, sourceTitle: d.name }
    case 'tx':
      return { label: 'TX Rate', value: formatRateBps(txBps), tone: 2, bars: netBars, sourceTitle: d.name }
    case 'rx':
      return { label: 'RX Rate', value: formatRateBps(rxBps), tone: 2, bars: netBars, sourceTitle: d.name }
    case 'jiggler':
      return { label: 'Jiggler', value: d.jigglerEnabled ? 'Active' : 'Off', tone: d.jigglerEnabled ? 1 : 2, bars: rttBars, sourceTitle: d.name }
    case 'os':
      return { label: 'OS Svc', value: d.osServicesConnected ? ('v' + (d.osServicesVersion || 'On')).slice(0, 16) : 'Off', tone: d.osServicesConnected ? 1 : 2, bars: rttBars, sourceTitle: d.name }
    case 'media': {
      const mounted = (d.media || []).find(m => m.mounted)
      const val = mounted ? String(mounted.filename || 'Mounted').slice(0, 16) : ((d.media || []).length ? d.media.length + ' on SD' : 'None')
      return { label: 'Media', value: val, tone: mounted ? 3 : 2, bars: [], sourceTitle: d.name }
    }
    case 'display': {
      const bl = d.backlightBrightness === 0 ? 'Off' : 'BL ' + (d.backlightBrightness ?? 35)
      return { label: 'Display', value: bl + ' · ' + (d.displayRotation || '270') + '°', tone: 2, bars: [], sourceTitle: d.name }
    }
    case 'reset':
      return { label: 'Boot', value: formatResetReason(d.resetReason), tone: 1, bars: [], sourceTitle: d.name }
    case 'lan':
      return { label: 'LAN IP', value: String(d.lanIP || d.ip || '--'), tone: 2, bars: rttBars, sourceTitle: d.name }
    case 'tsip':
      return { label: 'Tailnet', value: String(d.ip || '--'), tone: 2, bars: rttBars, sourceTitle: d.name }
    case 'wifi': {
      if (d.wifiConnected) {
        const ssid = d.wifiSSID || 'Wi-Fi'
        const rssi = d.wifiRSSI != null ? ' ' + d.wifiRSSI + 'dB' : ''
        return { label: 'Wi-Fi', value: ssid + rssi, tone: 1, bars: rttBars, sourceTitle: d.name }
      }
      return { label: 'Link', value: String(d.networkInterface || 'Ethernet'), tone: 1, bars: rttBars, sourceTitle: d.name }
    }
    case 'viewers': {
      const vw = d.streamingViewers != null ? d.streamingViewers : (!d.isLive ? 1 : 0)
      return { label: 'Streams', value: vw + ' active', tone: 2, bars: rttBars, sourceTitle: d.name }
    }
    case 'mcp':
      return { label: 'MCP', value: mcpCount + ' active', tone: mcpCount > 0 ? 3 : 1, bars: mcpBars, sourceTitle: d.name + ' MCP' }
    case 'agent': {
      const actor = String(liveAgents[0]?.agent || d.lastAgentName || d.agent || 'Idle')
      return { label: 'Agent', value: actor, tone: actor === 'Idle' ? 1 : 3, bars: mcpBars, sourceTitle: d.name + ' MCP' }
    }
    case 'op': {
      const op = String(liveAgents[0]?.action || d.agentAction || (d.auditChainIntact ? 'Audit verified' : 'Read-only ready'))
      return { label: 'Last op', value: op, tone: 1, bars: mcpBars, sourceTitle: d.name + ' MCP' }
    }
    case 'role': {
      const role = String(d.tokenRole || d.role || (d.isLive ? 'None' : 'Control'))
      return { label: 'Role', value: role, tone: role === 'None' ? 4 : 1, bars: mcpBars, sourceTitle: d.name }
    }
    case 'audit': {
      const val = d.auditChainIntact === true ? 'Verified' : (d.auditCardAvailable ? 'Unverified' : (!d.isLive ? 'Verified' : 'No SD'))
      return { label: 'Audit SD', value: val, tone: val === 'Verified' ? 1 : 2, bars: mcpBars, sourceTitle: d.name }
    }
    case 'uptime':
      return { label: 'Uptime', value: formatUptime(d.uptimeSeconds) || (!d.isLive ? '4d 11h' : '--'), tone: 1, bars: rttBars, sourceTitle: d.name }
    case 'fw':
      return { label: 'Firmware', value: String(d.firmware || (!d.isLive ? '0.99.26' : '--')), tone: 2, bars: [], sourceTitle: d.name }
    default:
      return null
  }
}

export function buildDataPointOptionGroups(d, liveDeskHubCards = {}, includeNone = false) {
  const cards = effectiveHubCards(d, liveDeskHubCards)
  const groups = []
  if (includeNone) {
    groups.push({
      label: 'Visibility',
      options: [['none', 'Hidden (Empty row)']]
    })
  }

  const orderedFaces = [
    ...DESK_HUB_FACE_ORDER.map(([fid]) => fid).filter(fid => cards[fid]),
    ...Object.keys(cards).filter(fid => !DESK_HUB_FACE_ORDER.some(([k]) => k === fid) && fid !== 'xjob')
  ]

  if (orderedFaces.length > 0) {
    const hubOpts = []
    for (const fid of orderedFaces) {
      const c = cards[fid]
      if (!c) continue
      const srcName = c.title || fid
      hubOpts.push(['dh:' + fid + ':value', srcName + ' · Primary (' + c.value + ')'])
      if (c.statusTag) {
        hubOpts.push(['dh:' + fid + ':tag', srcName + ' · ' + (fid === 'spools' ? 'Humidity' : 'Tag') + ' (' + c.statusTag + ')'])
      }
      const rows = Array.isArray(c.allRows) && c.allRows.length ? c.allRows : (Array.isArray(c.rows) ? c.rows : [])
      rows.forEach((pair, idx) => {
        if (Array.isArray(pair) && pair.length >= 2 && (pair[0] || pair[1])) {
          hubOpts.push(['dh:' + fid + ':row:' + idx, srcName + ' · ' + pair[0] + ' (' + pair[1] + ')'])
        }
      })
    }
    groups.push({
      label: d?.isLive ? 'Live Homelab & Studio (Desk Hub)' : 'Simulated Homelab & Studio',
      options: hubOpts
    })
  }

  if (!d?.isLive || d.osServicesStatusReady || d.hostCpuPct != null) {
    const hostOpts = HOST_POINT_SPECS.map(([pid, friendly]) => {
      const res = resolveDataPoint(pid, d, liveDeskHubCards)
      return [pid, friendly + ' (' + (res ? res.value : '--') + ')']
    })
    groups.push({
      label: (d?.name || 'Host') + ' OS Telemetry (Service 7)',
      options: hostOpts
    })
  }

  const kvmOpts = KVM_POINT_SPECS.map(([pid, friendly]) => {
    const res = resolveDataPoint(pid, d, liveDeskHubCards)
    return [pid, friendly + ' (' + (res ? res.value : '--') + ')']
  })
  groups.push({
    label: (d?.name || 'This Mini') + ' Hardware Telemetry',
    options: kvmOpts
  })
  return groups
}

export function buildSparklineOptions(d, liveDeskHubCards = {}) {
  const cards = effectiveHubCards(d, liveDeskHubCards)
  const opts = [['auto', 'Primary metric']]
  const orderedFaces = [
    ...DESK_HUB_FACE_ORDER.map(([fid]) => fid).filter(fid => cards[fid]),
    ...Object.keys(cards).filter(fid => !DESK_HUB_FACE_ORDER.some(([k]) => k === fid) && fid !== 'xjob')
  ]
  for (const fid of orderedFaces) {
    const c = cards[fid]
    if (c && Array.isArray(c.bars) && c.bars.length > 0) {
      opts.push(['dh:' + fid, (c.title || fid) + ' (' + c.bars.length + ')'])
    }
  }
  opts.push(['kvm:rtt', (d?.name || 'Mini') + ' · RTT'])
  opts.push(['kvm:net', (d?.name || 'Mini') + ' · Traffic'])
  opts.push(['kvm:mcp', (d?.name || 'Mini') + ' · MCP'])
  opts.push(['none', 'Off (No chart)'])
  return opts
}

export function recipeForPreset(d, presetKey, liveDeskHubCards = {}) {
  const [mode, rawFace] = String(presetKey || 'deskhub:auto').split(':')
  if (mode === 'macface') {
    const faceId = normalizeMacFaceId(rawFace || 'pulse')
    const meta = MAC_FACE_META.find(f => f.id === faceId) || MAC_FACE_META[0]
    return {
      preset: 'macface:' + faceId,
      title: meta.name,
      tone: 1,
      primaryPoint: 'dh:mac_' + faceId + ':value',
      sparkSource: 'auto',
      rows: []
    }
  }
  if (mode === 'unraidface') {
    const faceId = normalizeUnraidFaceId(rawFace || 'unraid_array_bay')
    const meta = UNRAID_FACE_META.find(f => f.id === faceId) || UNRAID_FACE_META[0]
    return {
      preset: 'unraidface:' + faceId,
      title: meta.name,
      tone: 4,
      primaryPoint: 'dh:' + faceId + ':value',
      sparkSource: 'auto',
      rows: []
    }
  }
  if (mode === 'bambuface') {
    const faceId = normalizeBambuFaceId(rawFace || 'bambu_build_plate')
    const meta = BAMBU_FACE_META.find(f => f.id === faceId) || BAMBU_FACE_META[0]
    return {
      preset: 'bambuface:' + faceId,
      title: meta.name,
      tone: 1,
      primaryPoint: 'dh:' + faceId + ':value',
      sparkSource: 'auto',
      rows: []
    }
  }
  if (mode === 'composite') {
    if (rawFace === 'homelab') {
      return {
        preset: 'composite:homelab',
        title: 'Homelab Pulse',
        tone: 0,
        primaryPoint: 'dh:array:value',
        sparkSource: 'dh:array',
        rows: [
          { point: 'dh:dock:value', label: 'Docker' },
          { point: 'dh:array:row:4', label: 'Hot Disk' },
          { point: 'kvm:rtt', label: 'KVM RTT' }
        ]
      }
    }
    if (rawFace === 'macdesk') {
      return {
        preset: 'composite:macdesk',
        title: 'Mac Studio Desk',
        tone: 0,
        primaryPoint: 'dh:ram:value',
        sparkSource: 'dh:ram',
        rows: [
          { point: 'dh:ram:row:0', label: 'CPU' },
          { point: 'dh:ram:row:4', label: 'Swap' },
          { point: 'kvm:rtt', label: 'KVM RTT' }
        ]
      }
    }
    if (rawFace === 'maker') {
      return {
        preset: 'composite:maker',
        title: '3D Print Bench',
        tone: 0,
        primaryPoint: 'dh:print:value',
        sparkSource: 'dh:nozzle',
        rows: [
          { point: 'dh:nozzle:row:0', label: 'Nozzle' },
          { point: 'dh:spools:tag', label: 'AMS RH' },
          { point: 'dh:spools:value', label: 'Spools' }
        ]
      }
    }
  }
  if (mode === 'ondevice') {
    if (rawFace === 'health') {
      return {
        preset: 'ondevice:health',
        title: '',
        tone: 0,
        primaryPoint: 'kvm:uptime',
        sparkSource: 'kvm:net',
        rows: [
          { point: 'kvm:net', label: '' },
          { point: 'kvm:wifi', label: '' },
          { point: 'kvm:audit', label: '' }
        ]
      }
    }
    if (rawFace === 'mcp') {
      return {
        preset: 'ondevice:mcp',
        title: '',
        tone: 0,
        primaryPoint: 'kvm:mcp',
        sparkSource: 'kvm:mcp',
        rows: [
          { point: 'kvm:agent', label: '' },
          { point: 'kvm:op', label: '' },
          { point: 'kvm:role', label: '' }
        ]
      }
    }
    return {
      preset: 'ondevice:link',
      title: '',
      tone: 0,
      primaryPoint: 'kvm:res',
      sparkSource: 'kvm:rtt',
      rows: [
        { point: 'kvm:usb', label: '' },
        { point: 'kvm:rtt', label: '' },
        { point: 'kvm:path', label: '' }
      ]
    }
  }

  const face = rawFace === 'auto' || !rawFace ? inferAutoHubFace(d, liveDeskHubCards) : rawFace
  const cards = effectiveHubCards(d, liveDeskHubCards)
  if (!cards[face] && d?.isLive) {
    return recipeForPreset(d, 'ondevice:link', liveDeskHubCards)
  }
  const rowCount = Array.isArray(cards[face]?.rows) ? cards[face].rows.length : 3
  return {
    preset: mode === 'deskhub' ? ('deskhub:' + (rawFace || 'auto')) : 'composite:custom',
    title: '',
    tone: 0,
    primaryPoint: 'dh:' + face + ':value',
    sparkSource: 'auto',
    rows: [0, 1, 2].map(idx => ({
      point: idx < rowCount ? ('dh:' + face + ':row:' + idx) : 'none',
      label: ''
    }))
  }
}

function resolveNativeFaceTtl(hubCard, defaultTtl = 45) {
  const cardTtl = Number(hubCard?.ttlSec ?? hubCard?.ttl_sec ?? 0) || 0
  const telTtl = Number(hubCard?.telemetry?.ttl_sec ?? hubCard?.telemetry?.ttlSec ?? 0) || 0
  const best = Math.max(cardTtl, telTtl)
  return Math.max(45, best > 0 ? best : defaultTtl)
}

export function evaluateWidgetRecipe(recipe, d, liveDeskHubCards = {}) {
  const cards = effectiveHubCards(d, liveDeskHubCards)
  const [rawMode, rawFace] = String(recipe?.preset || 'composite:custom').split(':')
  if (rawMode === 'macface' || isMacFaceLayout(rawFace)) {
    const faceId = normalizeMacFaceId(rawFace || 'pulse')
    const meta = MAC_FACE_META.find(f => f.id === faceId) || MAC_FACE_META[0]
    const hubCard = cards['mac_' + faceId] || cards.mac_pulse || (d?.deskCard?.layout && isMacFaceLayout(d.deskCard.layout) ? d.deskCard : null)
    let telemetry
    if (!d?.isLive) {
      telemetry = demoMacTelemetry(0)
      if (d?.mcp != null) telemetry.agents = Math.max(0, Number(d.mcp) || 0)
    } else if (hubCard?.telemetry) {
      const norm = normalizeMacTelemetry(hubCard.telemetry)
      if (norm) {
        telemetry = norm
        if (Array.isArray(d.liveAgents)) {
          telemetry.agents = Math.max(telemetry.agents, d.liveAgents.length)
        }
      } else {
        telemetry = { missing: true }
      }
    } else {
      telemetry = { missing: true }
    }
    const value = telemetry.missing ? 'No data' : Math.round(telemetry.cpu) + '% CPU'
    const rows = telemetry.missing
      ? [['Mac mini', 'Offline']]
      : [
          ['CPU / RAM', Math.round(telemetry.cpu) + '% · ' + Math.round(telemetry.ram) + '%'],
          ['Net ↓/↑', telemetry.down.toFixed(1) + ' / ' + telemetry.up.toFixed(1) + ' MB/s'],
          ['MCP 60s', telemetry.agents + ' ag · ' + telemetry.calls + ' calls']
        ]
    return {
      title: String(recipe?.title || '').trim().slice(0, 24) || meta.name,
      tag: d?.isLive ? 'LIVE' : 'SIM',
      value,
      tone: 1,
      bars: telemetry.missing ? [] : (telemetry.history?.cpu || []).slice(-16),
      rows,
      ttlSec: resolveNativeFaceTtl(hubCard, 45),
      ageSec: Number(hubCard?.ageSec ?? hubCard?.age_sec ?? 0),
      mode: 'macface',
      faceId,
      layout: faceId,
      telemetry
    }
  }
  if (rawMode === 'unraidface' || isUnraidFaceLayout(rawFace)) {
    const faceId = normalizeUnraidFaceId(rawFace || 'unraid_array_bay')
    const meta = UNRAID_FACE_META.find(f => f.id === faceId) || UNRAID_FACE_META[0]
    const hubCard = cards[faceId] || cards.unraid_array_bay || (d?.deskCard?.layout && isUnraidFaceLayout(d.deskCard.layout) ? d.deskCard : null)
    let telemetry
    if (!d?.isLive) {
      telemetry = demoUnraidTelemetry(0)
    } else if (hubCard?.telemetry) {
      telemetry = normalizeUnraidTelemetry(hubCard.telemetry) || { missing: true }
    } else {
      telemetry = { missing: true }
    }
    const value = telemetry.missing ? 'No data' : telemetry.capacity + '% Array'
    const net = telemetry.wlan || telemetry.lan
    const rows = telemetry.missing
      ? [['Unraid', 'Offline']]
      : [
          ['Array', telemetry.used_tb.toFixed(1) + '/' + telemetry.total_tb.toFixed(1) + ' TB'],
          ['Docker', telemetry.running + '/' + telemetry.total],
          ['CPU / RAM', telemetry.cpu + '% · ' + telemetry.ram + '%'],
          ['Net', net ? Number(net.down || 0).toFixed(1) + ' / ' + Number(net.up || 0).toFixed(1) + ' Mb/s' : 'No AP feed']
        ]
    return {
      title: String(recipe?.title || '').trim().slice(0, 24) || meta.name,
      tag: d?.isLive ? 'LIVE' : 'SIM',
      value,
      tone: telemetry.problem ? 5 : 1,
      bars: telemetry.missing ? [] : (telemetry.history?.cpu || []).slice(-16),
      rows: rows.slice(0, 3),
      ttlSec: resolveNativeFaceTtl(hubCard, 900),
      ageSec: Number(hubCard?.ageSec ?? hubCard?.age_sec ?? 0),
      mode: 'unraidface',
      faceId,
      layout: faceId,
      telemetry
    }
  }
  if (rawMode === 'bambuface' || isBambuFaceLayout(rawFace)) {
    const faceId = normalizeBambuFaceId(rawFace || 'bambu_build_plate')
    const meta = BAMBU_FACE_META.find(f => f.id === faceId) || BAMBU_FACE_META[0]
    const hubCard = cards[faceId] || cards.bambu_build_plate || (d?.deskCard?.layout && isBambuFaceLayout(d.deskCard.layout) ? d.deskCard : null)
    let telemetry
    if (!d?.isLive) {
      telemetry = demoBambuTelemetry(0)
    } else if (hubCard?.telemetry) {
      telemetry = normalizeBambuTelemetry(hubCard.telemetry) || { missing: true }
    } else {
      telemetry = { missing: true }
    }
    const value = telemetry.missing ? 'No data' : (telemetry.idle ? 'Idle' : telemetry.pct + '%')
    const rows = telemetry.missing
      ? [['Bambu X2D', 'Offline']]
      : [
          ['Phase', telemetry.phase + ' · ' + telemetry.eta],
          ['Noz / Bed', telemetry.nozzle + '°C · ' + telemetry.bed + '°C'],
          ['Layer / AMS', telemetry.layer + '/' + telemetry.total + ' · ' + telemetry.source]
        ]
    return {
      title: String(recipe?.title || '').trim().slice(0, 24) || meta.name,
      tag: d?.isLive ? 'LIVE' : 'SIM',
      value,
      tone: telemetry.held ? 4 : 1,
      bars: telemetry.missing ? [] : (telemetry.hot || []).slice(-16),
      rows,
      ttlSec: resolveNativeFaceTtl(hubCard, 45),
      ageSec: Number(hubCard?.ageSec ?? hubCard?.age_sec ?? 0),
      mode: 'bambuface',
      faceId,
      layout: faceId,
      telemetry
    }
  }
  const primary = resolveDataPoint(recipe?.primaryPoint, d, liveDeskHubCards)
    || resolveDataPoint('kvm:res', d, liveDeskHubCards)
    || { label: 'Video', value: '--', tone: 2, bars: [], sourceTitle: d?.name || 'Mini' }

  const titleTrimmed = String(recipe?.title || '').trim().slice(0, 24)
  const title = titleTrimmed || String(primary.sourceTitle || d?.name || 'Desk Hub').slice(0, 24)
  const rTone = Number(recipe?.tone || 0)
  const tone = rTone >= 1 && rTone <= 5 ? rTone : Number(primary.tone || 2)
  const spark = String(recipe?.sparkSource || 'auto')

  let bars = []
  if (spark === 'none') {
    bars = []
  } else if (spark === 'auto' || !spark) {
    bars = Array.isArray(primary.bars) ? [...primary.bars] : []
  } else if (spark.startsWith('dh:')) {
    const f = spark.slice(3)
    bars = Array.isArray(cards[f]?.bars) ? [...cards[f].bars] : [...(primary.bars || [])]
  } else if (spark === 'kvm:rtt') {
    bars = resolveDataPoint('kvm:rtt', d, liveDeskHubCards)?.bars || []
  } else if (spark === 'kvm:net') {
    bars = resolveDataPoint('kvm:net', d, liveDeskHubCards)?.bars || []
  } else if (spark === 'kvm:mcp') {
    bars = resolveDataPoint('kvm:mcp', d, liveDeskHubCards)?.bars || []
  } else {
    bars = Array.isArray(primary.bars) ? [...primary.bars] : []
  }

  const rows = []
  for (const item of (recipe?.rows || []).slice(0, 3)) {
    const pt = resolveDataPoint(item?.point, d, liveDeskHubCards)
    if (!pt) continue
    const lbl = String(item?.label || '').trim().slice(0, 12) || String(pt.label || '').slice(0, 12)
    rows.push([lbl, String(pt.value ?? '--').slice(0, 16)])
  }

  const [pMode, pFace] = String(recipe?.preset || 'composite:custom').split(':')
  const mode = pMode === 'deskhub' || pMode === 'ondevice' ? pMode : 'composite'
  const faceId = pFace || (mode === 'deskhub' ? 'auto' : mode === 'ondevice' ? 'link' : 'composite')

  return {
    title,
    tag: d?.isLive ? 'LIVE' : 'SIM',
    value: String(primary.value ?? '--').slice(0, 18),
    tone,
    bars: bars.slice(-16),
    rows,
    ttlSec: 120,
    ageSec: 0,
    mode,
    faceId
  }
}
