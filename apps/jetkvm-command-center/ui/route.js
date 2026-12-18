import { signal } from '@preact/signals'
import { beforeRoute } from './motion.js'
import { hasNativeHost, hasWebBackend } from './bridge.js'

export const SETTINGS_TABS = [
  'general',
  'video',
  'mouse',
  'keyboard',
  'media',
  'os-services',
  'hardware',
  'network',
  'tailscale',
  'mqtt',
  'access',
  'advanced'
]

export const manifest = {
  flow: 'JetKVM Command Center',
  variants: [
    { id: 'a', name: 'Snapshot Grid' },
    { id: 'b', name: 'Quick Switch' }
  ],
  nodes: [
    { id: 'devices', name: 'Devices', variants: ['a', 'b'] },
    { id: 'console', name: 'Console', variants: ['a', 'b'] },
    { id: 'settings', name: 'Device settings', variants: ['a', 'b'] },
    { id: 'agents', name: 'MCP activity', variants: ['a', 'b'] }
  ],
  payloads: ['live', 'empty', 'ideal', 'edge']
}

const choices = (key, v) =>
  key === 'v'
    ? manifest.variants.map(x => x.id)
    : key === 'node'
    ? manifest.nodes.filter(n => n.variants.includes(v)).map(n => n.id)
    : manifest.payloads

const readStoredLayout = () => {
  try {
    const saved = localStorage.getItem('jetkvm-cc-layout')
    if (saved === 'compact' || saved === 'wide') return saved
  } catch {}
  if (typeof window !== 'undefined' && window.innerWidth <= 640 && window.innerHeight <= 520) {
    return 'compact'
  }
  return 'wide'
}

const parse = () => {
  const q = new URLSearchParams(location.protocol === 'file:' && location.hash ? location.hash.slice(1) : location.search)
  const v = choices('v').includes(q.get('v')) ? q.get('v') : 'a'
  const detached = q.get('detached') === '1' ? '1' : ''
  const defaultData = hasNativeHost() || hasWebBackend() ? 'live' : 'ideal'
  const rawLayout = q.get('layout')
  const layout = ['compact', 'wide'].includes(rawLayout) ? rawLayout : (hasNativeHost() ? 'compact' : readStoredLayout())
  const node = detached ? 'console' : choices('node', v).includes(q.get('node')) ? q.get('node') : 'devices'
  const tab = SETTINGS_TABS.includes(q.get('tab')) ? q.get('tab') : 'general'
  return {
    v,
    node,
    data: manifest.payloads.includes(q.get('data')) ? q.get('data') : defaultData,
    id: q.get('id') || '',
    theme: ['dark', 'light'].includes(q.get('theme')) ? q.get('theme') : 'system',
    detached,
    layout,
    tab
  }
}

export const route = signal(parse())
const initialDetachedId = route.peek().detached === '1' ? route.peek().id : ''

export function nav(parts) {
  const prev = route.peek()
  const next = { ...prev, ...parts }
  if (prev.detached === '1' || next.detached === '1') {
    next.detached = '1'
    next.node = 'console'
    if (initialDetachedId) next.id = initialDetachedId
  } else if (!choices('node', next.v).includes(next.node)) {
    next.node = 'devices'
  }
  if (!SETTINGS_TABS.includes(next.tab)) next.tab = 'general'
  if (parts.data && parts.data !== route.peek().data && !parts.id) next.id = ''
  if (parts.layout && ['compact', 'wide'].includes(parts.layout) && !hasNativeHost()) {
    try { localStorage.setItem('jetkvm-cc-layout', parts.layout) } catch {}
  }
  const url = new URL(location.href)
  const entries = Object.entries(next).filter(
    ([k, val]) => val && !(k === 'layout' && hasNativeHost()) && !(k === 'tab' && next.node !== 'settings')
  )
  const query = new URLSearchParams(entries)
  if (url.protocol === 'file:') url.hash = query
  else url.search = query
  history.replaceState(null, '', url)
  beforeRoute(route.peek(), next)
  route.value = next
}
