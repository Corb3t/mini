import { html } from 'htm/preact'

export const MINI_DECK_CATALOG = [
  { slug: 'overview', label: 'Overview', family: 'builtin' },
  { slug: 'ai_ops', label: 'AI Ops', family: 'builtin' },
  { slug: 'network', label: 'Network', family: 'builtin' },
  { slug: 'desk_card', label: 'Desk Card', family: 'builtin' },
  { slug: 'pulse', label: 'Mac Pulse', family: 'mac' },
  { slug: 'twin_dials', label: 'Twin Dials', family: 'mac' },
  { slug: 'channels', label: 'Mac Channels', family: 'mac' },
  { slug: 'traffic', label: 'Mac Traffic', family: 'mac' },
  { slug: 'agent_watch', label: 'Agent Watch', family: 'mac' },
  { slug: 'mosaic', label: 'Mac Mosaic', family: 'mac' },
  { slug: 'bambu_build_plate', label: 'Build Plate', family: 'bambu' },
  { slug: 'bambu_time_dial', label: 'Time Dial', family: 'bambu' },
  { slug: 'bambu_thermals', label: 'Thermals', family: 'bambu' },
  { slug: 'bambu_spool_rack', label: 'Spool Rack', family: 'bambu' },
  { slug: 'bambu_layer_stack', label: 'Layer Stack', family: 'bambu' },
  { slug: 'bambu_job_ticket', label: 'Job Ticket', family: 'bambu' },
  { slug: 'unraid_array_bay', label: 'Array Bay', family: 'unraid' },
  { slug: 'unraid_container_wall', label: 'Containers', family: 'unraid' },
  { slug: 'unraid_airwaves', label: 'Airwaves', family: 'unraid' },
  { slug: 'unraid_load_rings', label: 'Load Rings', family: 'unraid' },
  { slug: 'unraid_topology', label: 'Topology', family: 'unraid' },
  { slug: 'unraid_strip_chart', label: 'Strip Chart', family: 'unraid' },
  { slug: 'home_net_overview', label: 'Home Net', family: 'network' },
  { slug: 'home_net_bands', label: 'Wi-Fi Bands', family: 'network' },
  { slug: 'meticulous_machine', label: 'Espresso', family: 'meticulous' },
  { slug: 'meticulous_dial', label: 'Brew Dial', family: 'meticulous' },
  { slug: 'meticulous_cover', label: 'Profile Art', family: 'meticulous' },
  { slug: 'meticulous_graph', label: 'Shot Graph', family: 'meticulous' },
  { slug: 'meticulous_scale', label: 'Cup Scale', family: 'meticulous' },
  { slug: 'meticulous_glance', label: 'At a Glance', family: 'meticulous' }
]

export const MINI_FAMILY_LABELS = {
  builtin: 'JetKVM',
  mac: 'Mac mini',
  bambu: 'Bambu X2D',
  unraid: 'Unraid',
  network: 'Home Network',
  meticulous: 'Meticulous Espresso'
}

export const MINI_THEME_LABELS = {
  default: 'Inherit Default',
  classic: 'Classic',
  swiftui: 'SwiftUI',
  material: 'Material',
  cyberpunk: 'Cyberpunk',
  vice_coast: 'Vice Coast',
  blueprint: 'Blueprint',
  pixel_grove: 'Pixel Grove',
  meticulous: 'Meticulous'
}

export const MINI_PORT_STYLES = {
  port_labels: 'Port Labels',
  twin_ports: 'Twin Ports',
  smart_alert: 'Smart Alert',
  link_stats: 'Link Stats'
}

const THEME_PALETTES = {
  classic: { bg: '#090e15', fg: '#f6f9fc', accent: '#c4ff53', sub: '#63dbff' },
  swiftui: { bg: '#030407', fg: '#ffffff', accent: '#5ad6ff', sub: '#a6fb40' },
  material: { bg: '#faf4e6', fg: '#272120', accent: '#4e3584', sub: '#d7ed9d' },
  cyberpunk: { bg: '#0c0b17', fg: '#f6f6ff', accent: '#faff12', sub: '#55fff3' },
  vice_coast: { bg: '#150e2b', fg: '#fff6e7', accent: '#71f7ec', sub: '#ff9bd6' },
  blueprint: { bg: '#073574', fg: '#f6fcff', accent: '#73ecff', sub: '#c1edff' },
  pixel_grove: { bg: '#121629', fg: '#fff7d6', accent: '#b9fa80', sub: '#75e4f2' },
  meticulous: { bg: '#f5f4ef', fg: '#181819', accent: '#12644b', sub: '#d84429' }
}

const MINI_SLUG_ALIASES = {
  desk_hub: 'desk_card',
  mac_pulse: 'pulse',
  mac_twin_dials: 'twin_dials',
  mac_channels: 'channels',
  mac_traffic: 'traffic',
  mac_agent_watch: 'agent_watch',
  mac_mosaic: 'mosaic',
  home_net: 'home_net_overview',
  espresso: 'meticulous_machine',
  meticulous: 'meticulous_machine'
}

export function canonicalMiniDeckSlug(slug) {
  const s = String(slug || '').trim().toLowerCase()
  return MINI_SLUG_ALIASES[s] || s
}

export function miniViewMeta(slug) {
  const canon = canonicalMiniDeckSlug(slug)
  return MINI_DECK_CATALOG.find(v => v.slug === canon) || MINI_DECK_CATALOG[0]
}

export function compatibleMiniThemes(slug) {
  const meta = miniViewMeta(slug)
  if (meta.family === 'meticulous') {
    return ['meticulous', 'swiftui', 'material', 'cyberpunk', 'vice_coast', 'blueprint', 'pixel_grove']
  }
  return ['classic', 'swiftui', 'material', 'cyberpunk', 'vice_coast', 'blueprint', 'pixel_grove']
}

export function effectiveMiniTheme(deck, slug) {
  const canon = canonicalMiniDeckSlug(slug)
  const compat = compatibleMiniThemes(canon)
  const explicit = deck?.themes?.[canon] || deck?.themes?.[slug]
  if (explicit && explicit !== 'default' && compat.includes(explicit)) return explicit
  const def = deck?.defaultTheme || 'classic'
  if (miniViewMeta(canon).family === 'meticulous') {
    return def !== 'classic' && compat.includes(def) ? def : 'meticulous'
  }
  return compat.includes(def) ? def : 'classic'
}

export function MiniDeckPreview({ deck, isLive }) {
  const slug = canonicalMiniDeckSlug(deck?.transientView || deck?.activeView || 'overview')
  const meta = miniViewMeta(slug)
  const theme = effectiveMiniTheme(deck, slug)
  const pal = THEME_PALETTES[theme] || THEME_PALETTES.classic
  const showBar = (deck?.options?.portBar || 'always') !== 'hidden'
  const barStyle = MINI_PORT_STYLES[deck?.options?.portBarStyle || 'port_labels'] || 'Port Labels'
  const isCover = slug === 'meticulous_cover' || slug === 'meticulous_glance'
  const heroVal = meta.family === 'meticulous' ? '93.2°C' : meta.family === 'network' ? '428 Mb/s' : '42%'

  return html`<div class="mini-deck-preview" style="display:flex;gap:12px;align-items:center;padding:8px 0;">
    <div style=${`position:relative;width:120px;height:120px;border-radius:10px;overflow:hidden;border:1px solid rgba(148,163,184,0.35);background:${pal.bg};color:${pal.fg};font-family:system-ui,-apple-system,sans-serif;flex-shrink:0;`}>
      ${showBar && html`<div style="height:18px;background:#05070b;border-bottom:1px solid #29323c;display:flex;align-items:center;justify-content:space-between;padding:0 6px;font-size:8px;color:#e2e8f0;">
        <span>${barStyle}</span>
        <span style="color:#4ade80;">●</span>
      </div>`}
      <div style="padding:6px 8px;display:flex;flex-direction:column;gap:4px;">
        <div style=${`font-size:9px;font-weight:700;color:${pal.accent};display:flex;justify-content:space-between;`}>
          <span>${meta.label}</span>
          <span>${MINI_THEME_LABELS[theme]}</span>
        </div>
        ${isCover && html`<img src="assets/covers/lever.webp" alt="Meticulous profile cover" style="width:48px;height:48px;border-radius:4px;object-fit:cover;align-self:center;border:1px solid rgba(255,255,255,0.2);" />`}
        ${!isCover && html`<div style="font-size:22px;font-weight:700;line-height:1.1;margin-top:4px;">${heroVal}</div>`}
        <div style=${`height:5px;border-radius:3px;background:${pal.sub};opacity:0.35;margin-top:2px;`}>
          <div style=${`height:100%;width:64%;border-radius:3px;background:${pal.accent};`}></div>
        </div>
        <div style="font-size:8px;opacity:0.75;margin-top:auto;">
          ${isLive ? 'Simulated preview · Live on Mini' : 'Simulated preview'}
        </div>
      </div>
    </div>
    <div style="font-size:12px;line-height:1.4;opacity:0.9;">
      <div style="font-weight:600;">${meta.label} · ${MINI_THEME_LABELS[theme]}</div>
      <div style="opacity:0.75;">Strip: ${barStyle} (${deck?.options?.portBar || 'always'})</div>
      <div style="opacity:0.65;font-size:11px;margin-top:2px;">Hold Bottom on this Mini to preview themes on live readings.</div>
    </div>
  </div>`
}
