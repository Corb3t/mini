import { formatUptime } from './model.js'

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
      ['ondevice:mcp', 'This Mini · MCP & Audit Guard']
    ]
  },
  {
    label: 'Composite (Mix Live Data Points)',
    requiresHub: false,
    items: [
      ['composite:custom', 'Composite (Live Mix)']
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
    ttlSec: 900
  },
  dock: {
    title: 'Docker',
    tag: 'SIM',
    value: '46/82',
    tone: 2,
    bars: [56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56],
    rows: [['Stopped', '36'], ['CPU', '17.8%'], ['Memory', '18.1/31.3 GB']],
    ttlSec: 300
  },
  ram: {
    title: 'Mac mini',
    tag: 'SIM',
    value: '12.0 GB',
    tone: 3,
    bars: [74, 75, 75, 74, 75, 76, 75, 75, 76, 75, 75, 74, 75, 75, 75, 75],
    rows: [['CPU', '35%'], ['Battery', 'AC'], ['RAM', '16 GB']],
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
    value: '68%',
    tone: 1,
    bars: [12, 18, 24, 30, 35, 40, 44, 48, 52, 55, 58, 61, 63, 65, 67, 68],
    rows: [['State', 'RUNNING'], ['Layer', '184/270'], ['Left', '41m']],
    ttlSec: 60
  },
  nozzle: {
    title: 'Mother Mary Temp',
    tag: 'SIM',
    value: '220C',
    tone: 4,
    bars: [42, 55, 68, 79, 86, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88],
    rows: [['Nozzle', '220C'], ['Bed', '60C'], ['Chamber', '37C']],
    ttlSec: 60
  },
  spools: {
    title: 'AMS 2 Pro',
    tag: 'SIM',
    value: '83%',
    tone: 1,
    bars: [84, 84, 84, 84, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83, 83],
    rows: [['A1 PLA', '100%'], ['A2 PLA', '100%'], ['A3 PLA', '100%']],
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

const KVM_POINT_SPECS = [
  ['kvm:res', 'Video Resolution'],
  ['kvm:fps', 'Video Frame Rate'],
  ['kvm:usb', 'USB HID State'],
  ['kvm:rtt', 'Tailscale RTT'],
  ['kvm:path', 'WireGuard Path'],
  ['kvm:lan', 'LAN IPv4'],
  ['kvm:tsip', 'Tailscale IP'],
  ['kvm:wifi', 'Wi-Fi / Link'],
  ['kvm:viewers', 'Active Streams'],
  ['kvm:mcp', 'Active MCP Agents'],
  ['kvm:agent', 'Last MCP Agent'],
  ['kvm:op', 'Last MCP Operation'],
  ['kvm:role', 'API Token Role'],
  ['kvm:audit', 'MicroSD Audit Ledger'],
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
    if (parts[2] === 'row' && parts.length >= 4) {
      const idx = Number(parts[3])
      const pair = card.rows?.[idx]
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

  const field = parts.length >= 2 ? parts[1] : pointId
  const rttBars = d.isLive
    ? (Array.isArray(d.rttHistory) ? d.rttHistory : [])
    : [88, 89, 90, 89, 91, 90, 90, 91, 92, 90, 91, 91]
  const mcpBars = d.isLive
    ? (Array.isArray(d.mcpHistory) ? d.mcpHistory : [])
    : [16, 16, 16, 44, 44, 16, 16, 44, 16, 16, 16, 44]
  const liveAgents = Array.isArray(d.liveAgents) ? d.liveAgents : []
  const mcpCount = d.isLive ? liveAgents.length : Number(d.mcp || (d.agent ? 1 : 0))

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
      const rows = Array.isArray(c.rows) ? c.rows : []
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
  opts.push(['kvm:mcp', (d?.name || 'Mini') + ' · MCP'])
  opts.push(['none', 'Off (No chart)'])
  return opts
}

export function recipeForPreset(d, presetKey, liveDeskHubCards = {}) {
  const [mode, rawFace] = String(presetKey || 'deskhub:auto').split(':')
  if (mode === 'ondevice') {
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

export function evaluateWidgetRecipe(recipe, d, liveDeskHubCards = {}) {
  const cards = effectiveHubCards(d, liveDeskHubCards)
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
