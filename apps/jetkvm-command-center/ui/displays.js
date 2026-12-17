import { html } from 'htm/preact'
import { useId } from 'preact/hooks'
import { connected, online, isAuthFault } from './data/model.js'
import { deskToneHex } from './data/widgets.js'
import { isMacFaceLayout, renderMacFaceInnerSvg, renderMiniPortBarSvg, demoMacTelemetry } from './mac_faces.js'
import { isHomelabFaceLayout, isBambuFaceLayout, renderHomelabFaceInnerSvg, demoBambuTelemetry, demoUnraidTelemetry } from './homelab_faces.js'

export function sessionCount(d, t) {
  if (d.isLive) {
    return d.streamingViewers != null ? d.streamingViewers : 0
  }
  return 1 + Number(!!connected(d)) + Number((t + Number((d.ip || '0').split('.').at(-1))) % 11 < 5)
}

export const lcdReady = d => online(d) && d.fault !== 'Busy'

// Matches jetkvm_screen.c lines 768-772 RSSI thresholds on the Wi-Fi board.
function wifiSignalColor(rssi, valid = true) {
  if (!valid || rssi == null) return '#808080'
  if (rssi >= -55) return '#22c55e'
  if (rssi >= -67) return '#84cc16'
  if (rssi >= -75) return '#eab308'
  return '#ef4444'
}

function pillarEdge(rotation) {
  const uiDeg = (((Number(rotation ?? 270) % 360) + 360) + 90) % 360
  if (uiDeg === 90) return 'top'
  if (uiDeg === 180) return 'left'
  if (uiDeg === 270) return 'bottom'
  return 'right'
}

function WifiGlyph({ x, y, color }) {
  return html`<g transform=${'translate(' + x + ' ' + y + ')'} fill="none" stroke=${color} stroke-width="2.3" stroke-linecap="round">
    <path d="M1 7a14 14 0 0 1 18 0" />
    <path d="M4.2 10.6a9.5 9.5 0 0 1 11.6 0" />
    <path d="M7.4 14.2a5 5 0 0 1 5.2 0" />
    <circle cx="10" cy="17.5" r="1.5" fill=${color} stroke="none" />
  </g>`
}

function ButtonPillar({ edge, isHome, showQr }) {
  if (edge === 'bottom') {
    return html`<g class="lcd-pillar">
      <rect x="25" y="311" width="268" height="40" rx="12" fill="#111111" />
      ${isHome
        ? html`
            <circle cx="145" cy="327" r="4" fill="#ffffff" />
            <text x="190" y="332" font-size="15.5" font-weight="530" fill="#ffffff" text-anchor="middle">Menu</text>
            ${showQr
              ? html`<text x="235" y="332" font-size="14.5" font-weight="600" fill="#ffffff" text-anchor="middle">QR</text>`
              : html`<circle cx="235" cy="327" r="4" fill="#ffffff" />`}
          `
        : html`
            <text x="145" y="333" font-size="18" font-weight="650" fill="#94a3b8" text-anchor="middle">‹</text>
            <text x="235" y="332" font-size="16" font-weight="650" fill="#94a3b8" text-anchor="middle">↓</text>
          `}
    </g>`
  }
  if (edge === 'top') {
    return html`<g class="lcd-pillar">
      <rect x="87" y="29" width="268" height="40" rx="12" fill="#111111" />
      ${isHome
        ? html`
            <circle cx="145" cy="52" r="4" fill="#ffffff" />
            <text x="190" y="57" font-size="15.5" font-weight="530" fill="#ffffff" text-anchor="middle">Menu</text>
            <circle cx="235" cy="52" r="4" fill="#ffffff" />
          `
        : html`
            <text x="145" y="58" font-size="18" font-weight="650" fill="#94a3b8" text-anchor="middle">‹</text>
            <text x="235" y="57" font-size="16" font-weight="650" fill="#94a3b8" text-anchor="middle">↓</text>
          `}
    </g>`
  }
  if (edge === 'left') {
    return html`<g class="lcd-pillar">
      <rect x="29" y="25" width="40" height="268" rx="12" fill="#111111" />
      ${isHome
        ? html`
            <circle cx="52" cy="145" r="4" fill="#ffffff" />
            <text x="52" y="194" font-size="14" font-weight="540" fill="#ffffff" text-anchor="middle" transform="rotate(90 52 190)">Menu</text>
            <circle cx="52" cy="235" r="4" fill="#ffffff" />
          `
        : html`
            <text x="52" y="151" font-size="18" font-weight="650" fill="#94a3b8" text-anchor="middle">‹</text>
            <text x="52" y="240" font-size="16" font-weight="650" fill="#94a3b8" text-anchor="middle">↓</text>
          `}
    </g>`
  }
  return html`<g class="lcd-pillar">
    <rect x="311" y="87" width="40" height="268" rx="12" fill="#111111" />
    ${isHome
      ? html`
          <circle cx="327" cy="153" r="4" fill="#ffffff" />
          <text x="327" y="196" font-size="14" font-weight="540" fill="#ffffff" text-anchor="middle" transform="rotate(90 327 192)">Menu</text>
          <circle cx="327" cy="231" r="4" fill="#ffffff" />
        `
      : html`
          <text x="327" y="159" font-size="18" font-weight="650" fill="#94a3b8" text-anchor="middle">‹</text>
          <text x="327" y="236" font-size="16" font-weight="650" fill="#94a3b8" text-anchor="middle">↓</text>
        `}
  </g>`
}

function PhysicalButtons({ edge }) {
  if (edge === 'bottom') {
    return html`<path d="M126 364v6h38v-6m52 0v6h38v-6" stroke="#8e9095" fill="#25272a" />`
  }
  if (edge === 'top') {
    return html`<path d="M126 11V5h38v6m52 0V5h38v6" stroke="#8e9095" fill="#25272a" />`
  }
  if (edge === 'left') {
    return html`<path d="M11 126H5v38h6m0 52H5v38h6" stroke="#8e9095" fill="#25272a" />`
  }
  return html`<path d="M364 135h6v36h-6m0 77h6v36h-6" stroke="#8e9095" fill="#25272a" />`
}

function fmtCardAge(sec) {
  const s = Math.max(0, Math.floor(Number(sec) || 0))
  if (s < 60) return s + 's'
  if (s < 3600) return Math.floor(s / 60) + 'm'
  if (s < 86400) return Math.floor(s / 3600) + 'h'
  return Math.floor(s / 86400) + 'd'
}

// Matches components/jetkvm_screen/jetkvm_screen_activity.c View 4/4 Desk Hub layout on 240x240 ST7789.
function DeskHubCardFace({ card, contentW }) {
  const tone = Math.max(1, Math.min(5, Number(card.tone || 2)))
  const toneHex = deskToneHex(tone)
  const titleText = String(card.title || 'Desk Hub').slice(0, 24)
  const valText = String(card.value ?? '--').slice(0, 18)
  const tagUpper = String(card.tag || 'LIVE').toUpperCase()
  const ttlSec = Math.max(5, Number(card.ttlSec ?? card.ttl_sec ?? 120))
  const ageSec = Math.max(0, Number(card.ageSec ?? card.age_sec ?? 0))
  const expired = ageSec > ttlSec
  const alertTone = tone >= 4
  const stateLabel = tagUpper === 'SIM'
    ? (expired ? 'Sim ' + fmtCardAge(ageSec) : 'Sim')
    : tagUpper === 'CUSTOM'
    ? (expired ? fmtCardAge(ageSec) : 'Pinned')
    : (expired ? fmtCardAge(ageSec) : ageSec >= 60 ? fmtCardAge(ageSec) : 'Live')
  const stateFill = expired ? '#94a3b8' : (tagUpper === 'SIM' ? '#c084fc' : '#4ade80')
  const bars = Array.isArray(card.bars) ? card.bars.slice(-16) : []
  const rows = Array.isArray(card.rows) ? card.rows.slice(0, 3) : []
  const slotW = (contentW - 14) / 16
  const barW = Math.max(4, Math.floor(slotW - 3.2))
  const startSlot = Math.max(0, 16 - bars.length)
  const valSize = valText.length > 12 ? (contentW < 250 ? '21.5' : '23.5') : valText.length > 8 ? '27' : '31'

  return html`<g fill="#ffffff">
    <text x="0" y="16" font-size="18" font-weight="680" fill=${toneHex}>${titleText}</text>
    <text x=${contentW} y="15" font-size="15.5" font-weight="560" fill="#94a3b8" text-anchor="end">4/4</text>

    <text x="0" y="48" font-size=${valSize} font-weight="730" letter-spacing="-.6" fill="#ffffff">${valText}</text>
    <text x=${contentW} y="46" font-size="15.5" font-weight="600" fill=${stateFill} text-anchor="end">${stateLabel}</text>

    <rect x="0" y="60" width=${contentW} height="42" rx="7" fill="#0b1220" stroke="#1e293b" stroke-width="1.3" />
    ${Array.from({ length: 16 }, (_, slotIdx) => {
      const bx = (7 + slotIdx * slotW + (slotW - barW) / 2).toFixed(1)
      const dataIdx = slotIdx - startSlot
      const filled = bars.length > 0 && dataIdx >= 0 && dataIdx < bars.length
      if (!filled) {
        return html`<rect key=${slotIdx} x=${bx} y="93" width=${barW} height="3" rx="1.5" fill="#1e293b" />`
      }
      const pct = Math.max(0, Math.min(100, Number(bars[dataIdx]) || 0))
      const bh = Math.max(3, Math.round(3 + (pct * 28) / 100))
      const by = 96 - bh
      const isLatest = dataIdx === bars.length - 1
      const fill = expired && !alertTone
        ? (isLatest ? '#64748b' : '#475569')
        : (isLatest && !alertTone ? '#4ade80' : toneHex)
      return html`<rect key=${slotIdx} x=${bx} y=${by} width=${barW} height=${bh} rx="2" fill=${fill} opacity=${isLatest ? '1' : '.84'} />`
    })}

    ${rows.map((pair, idx) => {
      const k = String(pair?.[0] ?? '').slice(0, 12)
      const v = String(pair?.[1] ?? '').slice(0, 16)
      const ry = 128 + idx * 25
      return html`<g key=${idx}>
        <text x="0" y=${ry} font-size="16.8" font-weight="480" fill="#94a3b8">${k}</text>
        <text x=${contentW} y=${ry} font-size="16.8" font-weight="610" fill="#e2e8f0" text-anchor="end">${v}</text>
      </g>`
    })}
  </g>`
}

function LiveMiniDisplay({ d, prefix, t = 0, previewCard = null, demoCount = null }) {
  const rotLabel = d.displayRotation || '270'
  const edge = pillarEdge(rotLabel)
  const page = previewCard ? 0 : (d.lcdPage || 0) % 4
  const activeCard = previewCard || (page === 0 ? d.deskCard : null)
  const isMacFace = page === 0 && activeCard && isMacFaceLayout(activeCard.layout)
  const isHomelabFace = page === 0 && activeCard && isHomelabFaceLayout(activeCard.layout)
  const isNativeFace = isMacFace || isHomelabFace
  const macExpired = isNativeFace && (Number(activeCard.ageSec ?? activeCard.age_sec ?? 0) > Math.max(5, Number(activeCard.ttlSec ?? activeCard.ttl_sec ?? 120)))
  const macTel = isMacFace
    ? (macExpired ? { missing: true } : (activeCard.telemetry || (!d.isLive ? demoMacTelemetry(t) : { missing: true })))
    : isHomelabFace
    ? (macExpired
        ? { missing: true }
        : (activeCard.telemetry || (!d.isLive ? (isBambuFaceLayout(activeCard.layout) ? demoBambuTelemetry(t) : demoUnraidTelemetry(t)) : { missing: true })))
    : null
  const authPending = d.isLive ? (!d.tokenConfigured || isAuthFault(d)) : false
  const isWifiBoard = d.sku === 'jetkvm-mini-wireless' || !!d.wifiConnected || !!d.wifiHotspotActive
  const isEthernetBoard = d.sku === 'jetkvm-mini-ethernet'
  const telemetryPending = d.isLive && !authPending && online(d) && d.streamingViewers == null && d.usbState == null

  const headerRight = !online(d)
    ? 'Offline'
    : !d.isLive && demoCount != null
    ? demoCount + ' active'
    : authPending
    ? 'Tailnet'
    : d.wifiHotspotActive
    ? 'Hotspot'
    : d.streamingViewers == null
    ? 'Checking…'
    : d.streamingViewers + ' active'

  const address = d.lanIP || d.ip || '—'
  const macLower = (d.macAddress || '—').toLowerCase()
  const usbKnown = !authPending && d.usbState != null
  const usbConnected = usbKnown && d.usbState.toLowerCase() === 'configured'
  const hdmiKnown = !authPending && online(d) && (d.streamingViewers != null || d.fault != null)
  const hdmiConnected = hdmiKnown && !d.osServicesVideoActive && !d.fault && (d.resolutionLabel != null || d.liveImage != null)
  const deskExpired = page === 0 && activeCard && !isNativeFace &&
    (Number(activeCard.ageSec ?? activeCard.age_sec ?? 0) > Math.max(5, Number(activeCard.ttlSec ?? activeCard.ttl_sec ?? 120)))
  const portStatus = !online(d)
    ? { video: null, usb: null, sessions: null, issue: 'offline' }
    : !d.isLive
    ? { video: true, usb: true, sessions: demoCount ?? sessionCount(d, t), issue: macExpired || deskExpired ? 'stale' : null }
    : {
        video: hdmiKnown ? hdmiConnected : null,
        usb: usbKnown ? usbConnected : null,
        sessions: d.streamingViewers != null ? d.streamingViewers : null,
        issue: macExpired || deskExpired ? 'stale' : null
      }

  const usbText = authPending ? 'Auth req.' : !usbKnown ? '—' : usbConnected ? (d.isLive ? (d.usbDebuggingActive ? 'HID+USB' : 'HID') : 'Connected') : (d.isLive ? 'Off' : 'Disconnected')
  const hdmiText = !online(d) ? 'Offline' : authPending ? 'Auth req.' : !hdmiKnown ? '—' : hdmiConnected ? (d.isLive ? (d.resolutionLabel || 'Active') : 'Connected') : (d.isLive ? 'No Sync' : 'Disconnected')
  const green = '#22c55e'
  const gray = '#808080'
  const blOff = !authPending && d.backlightBrightness === 0

  // Shift content away from the active 26px button pillar edge (matches STRIP_CLEAR in jetkvm_screen_buttons.c).
  const padX = edge === 'left' ? 80 : 54
  const padY = edge === 'top' ? 78 : 54
  const contentW = edge === 'left' || edge === 'right' ? 242 : 272
  const rowGap = edge === 'bottom' || edge === 'top' ? 0 : 6

  const boardLabel = isWifiBoard
    ? 'Mini Wi-Fi (ESP32-P4)'
    : isEthernetBoard
    ? 'Mini Ethernet (ESP32-P4)'
    : 'JetKVM Mini (ESP32-P4)'

  const cloudText = d.cloudConnected
    ? (d.cloudDomain ? d.cloudDomain.replace(/^https?:\/\//, '') : 'Connected')
    : d.tokenRole === 'Admin'
    ? 'Not connected'
    : 'Admin token req.'

  return html`<svg class="lcd" viewBox="0 0 380 380" data-model="JetKVM Mini" data-connections=${d.streamingViewers ?? demoCount ?? 0} data-page=${page} data-rotation=${rotLabel} data-widget=${activeCard ? '1' : '0'} data-layout=${isNativeFace ? activeCard.layout : ''}
    role="img" aria-label=${isNativeFace
      ? ('JetKVM Mini 240x240 telemetry face, ' + (activeCard.title || activeCard.layout) + ', ' + (activeCard.value || ''))
      : activeCard
      ? ('JetKVM Mini physical display widget, ' + activeCard.title + ', ' + activeCard.value)
      : ('JetKVM Mini physical display, ' + address + ', ' + headerRight + ', USB ' + usbText + ', HDMI ' + hdmiText)}>
    <defs>
      <linearGradient id=${prefix + 'rim'} x1="0" y1="0" x2=".15" y2="1">
        <stop stop-color="#97999c" /><stop offset=".12" stop-color="#373940" /><stop offset=".42" stop-color="#17191c" />
        <stop offset=".82" stop-color="#55575b" /><stop offset="1" stop-color="#18191c" />
      </linearGradient>
      <linearGradient id=${prefix + 'shine'} x1=".1" y1=".85" x2="1" y2=".35">
        <stop stop-color="#030304" /><stop offset=".62" stop-color="#07080a" /><stop offset=".9" stop-color="#16171a" />
        <stop offset="1" stop-color="#27282c" />
      </linearGradient>
      <clipPath id=${prefix + 'glassClip'}>
        <rect x="38" y="38" width="304" height="304" rx="16" />
      </clipPath>
    </defs>

    <${PhysicalButtons} edge=${edge} />
    <rect x="11" y="11" width="354" height="354" rx="32" fill=${'url(#' + prefix + 'rim)'} stroke="#111114" stroke-width="3" />
    <rect x="17" y="17" width="342" height="342" rx="27" fill="#030304" stroke="#080809" stroke-width="3" />
    <rect x="25" y="25" width="326" height="326" rx="18" fill=${'url(#' + prefix + 'shine)'} stroke="#3c3d42" />

    <g aria-hidden="true" clip-path=${'url(#' + prefix + 'glassClip)'} opacity=${blOff ? '.42' : '1'} font-family="-apple-system,BlinkMacSystemFont,'Inter',system-ui,sans-serif">
      ${isMacFace && html`<g transform="translate(38 38) scale(1.2666667)" dangerouslySetInnerHTML=${{ __html: renderMacFaceInnerSvg(activeCard.layout, macTel, t, portStatus) }} />`}
      ${isHomelabFace && html`<g transform="translate(38 38) scale(1.2666667)" dangerouslySetInnerHTML=${{ __html: renderHomelabFaceInnerSvg(activeCard.layout, macTel, portStatus) }} />`}

      ${page === 0 && activeCard && !isNativeFace && html`
        <g transform=${'translate(38 ' + (edge === 'top' ? 69 : 38) + ') scale(1.2666667)'} dangerouslySetInnerHTML=${{ __html: renderMiniPortBarSvg(portStatus, edge === 'left' ? 13 : 0) }} />
        <g transform=${'translate(' + padX + ' ' + (edge === 'top' ? 124 : 96) + ')'}>
          <${DeskHubCardFace} card=${activeCard} contentW=${contentW} />
        </g>
      `}

      ${page === 0 && !activeCard && html`<g transform=${'translate(' + padX + ' ' + padY + ')'} fill="#ffffff">
        <rect width="30" height="30" rx="8.5" fill="#2c78ec" />
        <path d="M8.5 11.4a8.4 8.4 0 1 0 13 0M12.2 7.6h5.6" fill="none" stroke="#ffffff" stroke-linecap="round" stroke-width="2.8" />
        <circle cx="15" cy="15" r="3" fill="#ffffff" />
        <text x="38" y="23" font-size="23.5" font-weight="700" letter-spacing="-.4">JetKVM</text>

        ${!authPending && d.cloudConnected && !d.wifiHotspotActive && html`
          <path transform=${'translate(' + (contentW - 96) + ' 5)'} d="M4 17h13a4.5 4.5 0 0 0 0-9 7.5 7.5 0 0 0-14 0A4.5 4.5 0 0 0 4 17Z" fill="#ffffff" />
        `}
        <text class="viewer-total" x=${contentW} y="22" font-size="19" font-weight="460" fill=${telemetryPending ? gray : '#e5e7eb'} text-anchor="end">${headerRight}</text>

        <text y=${77 + rowGap} font-size=${address.length > 13 ? (contentW < 250 ? '27' : '30') : '34'} font-weight="700" letter-spacing="-.7">${address}</text>

        ${!authPending && d.wifiHotspotActive
          ? html`<g transform=${'translate(0 ' + (94 + rowGap) + ')'}>
              <${WifiGlyph} x="0" y="0" color=${d.wifiHotspotStations > 0 ? green : gray} />
              <text x="27" y="17" font-size="19.5" font-weight="480">${d.wifiHotspotSSID || 'JetKVM Hotspot'}</text>
            </g>`
          : !authPending && isWifiBoard
          ? html`<g transform=${'translate(0 ' + (94 + rowGap) + ')'}>
              <${WifiGlyph} x="0" y="0" color=${wifiSignalColor(d.wifiRSSI, d.wifiConnected)} />
              <text x="27" y="17" font-size="19.5" font-weight="480">${d.wifiConnected ? ((d.wifiSSID || 'Wi-Fi') + (d.wifiRSSI != null ? ' · ' + d.wifiRSSI + ' dBm' : '')) : (d.tokenRole === 'Admin' ? 'Disconnected' : 'Wi-Fi (Admin req.)')}</text>
            </g>`
          : html`<text y=${110 + rowGap} font-size="19.5" font-weight="460" fill="#ffffff">${d.ipv6Address || (authPending ? (d.macAddress || '—') : macLower)}</text>`}

        <rect y=${132 + rowGap * 1.4} width=${contentW} height="1.5" fill="#262626" />

        <g font-size="19.5" font-weight="480">
          <g transform=${'translate(0 ' + (165 + rowGap * 1.8) + ')'}>
            <path d="M3-2l13-13m-5 0h5v5M8-7v-8M10-9h7" stroke="#ffffff" stroke-width="2.3" fill="none" />
            <text x="26" fill="#ffffff">USB</text>
            <text x=${contentW} text-anchor="end" fill=${usbConnected ? green : gray}>${usbText}</text>
          </g>
          <g transform=${'translate(0 ' + (198 + rowGap * 2.1) + ')'}>
            <path d="M0-13h18v6l-3.6 3.8H3.6L0-7ZM3.8-9h10.4" stroke="#ffffff" stroke-width="2.2" fill="none" />
            <text x="26" fill="#ffffff">HDMI</text>
            <text x=${contentW} text-anchor="end" fill=${hdmiConnected ? green : gray}>${hdmiText}</text>
          </g>
        </g>
      </g>`}

      ${page === 1 && html`<g transform=${'translate(' + padX + ' ' + padY + ')'} fill="#ffffff">
        <text x="0" y="21" font-size="21" font-weight="650" fill="#94a3b8">‹</text>
        <text x=${contentW} y="21" font-size="20" font-weight="620" text-anchor="end">Status</text>
        <text y="58" font-size="15.5" fill="#94a3b8">Device ID</text>
        <text y="80" font-size="18.5" font-weight="540">${d.deviceID || d.id}</text>
        <text y="116" font-size="15.5" fill="#94a3b8">Tailscale IP</text>
        <text y="138" font-size="18.5" font-weight="540">${d.ip}</text>
        <text y="174" font-size="15.5" fill="#94a3b8">Cloud Endpoint</text>
        <text y="196" font-size="17.5" font-weight="480">${cloudText}</text>
      </g>`}

      ${page === 2 && html`<g transform=${'translate(' + padX + ' ' + padY + ')'} fill="#ffffff">
        <text x="0" y="21" font-size="21" font-weight="650" fill="#94a3b8">‹</text>
        <text x=${contentW} y="21" font-size="20" font-weight="620" text-anchor="end">About</text>
        <text y="58" font-size="15.5" fill="#94a3b8">System Version</text>
        <text y="80" font-size="19" font-weight="560">${d.firmware || '—'}</text>
        <text y="116" font-size="15.5" fill="#94a3b8">Board Variant</text>
        <text y="138" font-size="18" font-weight="520">${boardLabel}</text>
        <text y="174" font-size="15.5" fill="#94a3b8">MAC · USB Debug</text>
        <text y="196" font-size="16.5" font-weight="480">${macLower + (d.usbDebuggingActive ? ' · JTAG' : '')}</text>
      </g>`}

      ${page === 3 && html`<g transform=${'translate(' + padX + ' ' + padY + ')'} fill="#ffffff">
        <text x="0" y="21" font-size="21" font-weight="650" fill="#94a3b8">‹</text>
        <text x=${contentW} y="21" font-size="20" font-weight="620" text-anchor="end">Settings</text>
        ${(isWifiBoard
          ? ['Set up Wi-Fi', 'Regulatory', 'Hotspot Mode: ' + (d.wifiHotspotActive ? 'On' : 'Off'), 'Status & About']
          : ['Status', 'Advanced' + (d.tailscaleOnlyEnabled ? ' · TS Only' : ''), 'USB Debug: ' + (d.usbDebuggingActive ? 'On' : 'Off'), 'About']
        ).map((item, idx) => html`<g key=${item} transform=${'translate(0 ' + (38 + idx * 42) + ')'}>
          <rect width=${contentW} height="35" rx="8" fill=${idx === 0 ? '#2563eb' : '#18191d'} />
          <text x="12" y="23" font-size="16.5" font-weight="540">${item}</text>
        </g>`)}
      </g>`}

      ${!isNativeFace && html`<${ButtonPillar} edge=${edge} isHome=${page === 0} showQr=${!!d.wifiHotspotActive} />`}
    </g>

    ${blOff && html`<g aria-hidden="true" transform="translate(190 190)">
      <rect x="-58" y="-15" width="116" height="30" rx="8" fill="rgba(10,12,16,.86)" stroke="#444" />
      <text y="5" font-size="15" font-weight="600" fill="#cbd5e1" text-anchor="middle" font-family="system-ui,sans-serif">Backlight Off</text>
    </g>`}
  </svg>`
}

function LiveStandardDisplay({ d, prefix }) {
  const page = (d.lcdPage || 0) % 3
  const authPending = !d.tokenConfigured || isAuthFault(d)
  const address = d.lanIP || d.ip || '—'
  const mac = d.macAddress || '—'
  const headerRight = !online(d)
    ? 'Offline'
    : authPending
    ? 'Tailnet'
    : d.streamingViewers == null
    ? 'Checking…'
    : d.streamingViewers + ' active'

  const usbKnown = !authPending && d.usbState != null
  const usbConnected = usbKnown && d.usbState.toLowerCase() === 'configured'
  const hdmiKnown = !authPending && online(d) && (d.streamingViewers != null || d.fault != null)
  const hdmiConnected = hdmiKnown && !d.osServicesVideoActive && !d.fault && (d.resolutionLabel != null || d.liveImage != null)
  const deskExpired = page === 0 && activeCard && !isNativeFace &&
    (Number(activeCard.ageSec ?? activeCard.age_sec ?? 0) > Math.max(5, Number(activeCard.ttlSec ?? activeCard.ttl_sec ?? 120)))
  const portStatus = !online(d)
    ? { video: null, usb: null, sessions: null, issue: 'offline' }
    : !d.isLive
    ? { video: true, usb: true, sessions: demoCount ?? sessionCount(d, t), issue: macExpired || deskExpired ? 'stale' : null }
    : {
        video: hdmiKnown ? hdmiConnected : null,
        usb: usbKnown ? usbConnected : null,
        sessions: d.streamingViewers != null ? d.streamingViewers : null,
        issue: macExpired || deskExpired ? 'stale' : null
      }

  const usbText = authPending ? 'Auth req.' : !usbKnown ? '—' : usbConnected ? 'Connected' : 'Disconnected'
  const hdmiText = !online(d) ? 'Offline' : authPending ? 'Auth req.' : !hdmiKnown ? '—' : d.waking ? 'EDID sync…' : hdmiConnected ? 'Connected' : 'No signal'
  const green = '#7ee5b0'
  const gray = '#808080'
  const cyan = '#7ec8ff'

  return html`<svg class="lcd" viewBox="0 0 380 380" data-model="JetKVM" data-connections=${d.streamingViewers ?? 0} data-page=${page}
    role="img" aria-label=${'JetKVM physical display, ' + address + ', ' + headerRight + ', USB ' + usbText + ', HDMI ' + hdmiText}>
    <defs>
      <linearGradient id=${prefix + 'rim'} x1="0" y1="0" x2=".15" y2="1">
        <stop stop-color="#97999c" /><stop offset=".12" stop-color="#373940" /><stop offset=".42" stop-color="#17191c" />
        <stop offset=".82" stop-color="#55575b" /><stop offset="1" stop-color="#18191c" />
      </linearGradient>
      <linearGradient id=${prefix + 'metal'}>
        <stop stop-color="#121214" /><stop offset=".07" stop-color="#48484c" /><stop offset=".23" stop-color="#2c2d30" />
        <stop offset=".66" stop-color="#68696c" /><stop offset=".84" stop-color="#8c8e90" /><stop offset=".98" stop-color="#1a1b1c" />
      </linearGradient>
      <linearGradient id=${prefix + 'shine'} x1=".1" y1=".85" x2="1" y2=".4">
        <stop stop-color="#0a0a0b" /><stop offset=".5" stop-color="#101114" /><stop offset=".88" stop-color="#232426" />
        <stop offset="1" stop-color="#38383b" />
      </linearGradient>
    </defs>
    <g aria-hidden="true">
      <path d="M46 93 62 16h256l19 77Z" fill="#44464a" />
      <path d="M9 137 38 54Q46 33 76 33H300Q330 33 342 59L372 148Z" fill=${'url(#' + prefix + 'metal)'} />
      <text x="190" y="60" text-anchor="middle" font-size="19" transform="translate(0 13) scale(1 .72)" font-weight="700" fill="#ceced0">JetKVM</text>
    </g>
    <rect x="11" y="70" width="354" height="294" rx="64" fill=${'url(#' + prefix + 'rim)'} stroke="#111114" stroke-width="3" />
    <rect x="17" y="78" width="342" height="280" rx="58" fill="#040405" stroke="#080809" stroke-width="3" />
    <rect x="33" y="94" width="310" height="249" rx="45" fill=${'url(#' + prefix + 'shine)'} stroke="#424347" />
    <g aria-hidden="true" transform="translate(59 115)" fill="#f6f6f7" font-family="system-ui,sans-serif">
      <rect width="32" height="32" rx="9" fill="#2c78ec" />
      <path d="M9 12a9 9 0 1 0 14 0M13 8h6" fill="none" stroke="white" stroke-linecap="round" stroke-width="3" />
      <circle cx="16" cy="16" r="3.2" />
      <text x="41" y="25" font-size="25" font-weight="700">JetKVM</text>
      ${!authPending && d.cloudConnected && html`<path d="M158 23h14a5 5 0 0 0 0-10 8 8 0 0 0-15 0 5 5 0 0 0 1 10" />`}
      <text class="viewer-total" x="263" y="24" font-size="20.5" text-anchor="end">${headerRight}</text>
      ${page === 0 && html`<g>
        <text y="78" font-size=${address.length > 13 ? '29' : '35'} font-weight="610" letter-spacing="-.8">${address}</text>
        <text y="102" font-size="20">${mac}</text>
      </g>`}
      ${page === 1 && html`<g>
        <text y="78" font-size="31" font-weight="610" letter-spacing="-.6">${d.resolutionLabel || (hdmiKnown ? 'No HDMI' : '—')}</text>
        <text y="102" font-size="20" fill=${cyan}>${d.fps != null ? d.fps + ' fps' : (d.osServicesVideoActive ? 'OS Services video' : '—')}</text>
      </g>`}
      ${page === 2 && html`<g>
        <text y="78" font-size=${(d.ip || '').length > 13 ? '28' : '32'} font-weight="610" letter-spacing="-.6">${d.ip || '—'}</text>
        <text y="102" font-size="20" fill="#c7cad1">${d.firmware ? 'fw ' + d.firmware : 'Firmware unknown'}</text>
      </g>`}
      <path d="M0 122h258" stroke="#888a8e" stroke-width="1.4" />
      <g font-size="20.5" font-weight="500">
        <g transform="translate(0 156)">
          <path d="M3-2l14-14m-5 0h5v5M8-7V-16M10-9h8" stroke="white" stroke-width="2.5" fill="none" />
          <text x="27">USB</text>
          <text x="0" y="26" fill=${usbConnected ? green : gray}>${usbText}</text>
        </g>
        <g transform="translate(144 156)">
          <path d="M0-13h19v6l-4 4H4L0-7ZM4-9h11" stroke="white" stroke-width="2.3" fill="none" />
          <text x="27">HDMI</text>
          <text x="0" y="26" fill=${hdmiConnected ? green : gray}>${hdmiText}</text>
        </g>
      </g>
    </g>
  </svg>`
}

export function Display({ d, t = 0, previewCard = null }) {
  const prefix = 'glass' + useId().replace(/[^A-Za-z0-9]/g, '')
  if (d.isLive) {
    return d.model === 'JetKVM Mini'
      ? html`<${LiveMiniDisplay} d=${d} prefix=${prefix} t=${t} previewCard=${previewCard} />`
      : html`<${LiveStandardDisplay} d=${d} prefix=${prefix} />`
  }

  const mini = d.model === 'JetKVM Mini'
  if (mini && (previewCard || ((d.lcdPage || 0) % 3 === 0 && d.deskCard))) {
    return html`<${LiveMiniDisplay} d=${d} prefix=${prefix} t=${t} previewCard=${previewCard} demoCount=${sessionCount(d, t)} />`
  }
  const green = '#7ee5b0'
  const amber = '#ffbd63'
  const cyan = '#7ec8ff'
  const page = (d.lcdPage || 0) % 3

  const n = Number((d.ip || '0').split('.').at(-1)) || 0
  const address = d.lanIP || ('192.168.1.' + n)
  const mac = d.macAddress || ('02:4C:61:62:00:' + n.toString(16).padStart(2, '0').toUpperCase())
  const count = sessionCount(d, t)
  const viewerBadge = count + ' active'
  const video = d.fault !== 'No HDMI' && online(d)
  const port = d.waking ? 'EDID sync…' : video ? 'Connected' : 'No signal'
  const resLabel = d.quality === '720p' ? '1280×720' : '1920×1080'

  return html`<svg class="lcd" viewBox="0 0 380 380" data-model=${d.model} data-connections=${count} data-page=${page}
    role="img" aria-label=${d.model + ', ' + address + ', ' + viewerBadge + ', USB connected, HDMI ' + port}>
    <defs>
      <linearGradient id=${prefix + 'rim'} x1="0" y1="0" x2=".15" y2="1">
        <stop stop-color="#97999c" /><stop offset=".12" stop-color="#373940" /><stop offset=".42" stop-color="#17191c" />
        <stop offset=".82" stop-color="#55575b" /><stop offset="1" stop-color="#18191c" />
      </linearGradient>
      <linearGradient id=${prefix + 'metal'}>
        <stop stop-color="#121214" /><stop offset=".07" stop-color="#48484c" /><stop offset=".23" stop-color="#2c2d30" />
        <stop offset=".66" stop-color="#68696c" /><stop offset=".84" stop-color="#8c8e90" /><stop offset=".98" stop-color="#1a1b1c" />
      </linearGradient>
      <linearGradient id=${prefix + 'shine'} x1=".1" y1=".85" x2="1" y2=".4">
        <stop stop-color="#0a0a0b" /><stop offset=".5" stop-color="#101114" /><stop offset=".88" stop-color="#232426" />
        <stop offset="1" stop-color="#38383b" />
      </linearGradient>
    </defs>
    ${!mini && html`<g aria-hidden="true">
      <path d="M46 93 62 16h256l19 77Z" fill="#44464a" />
      <path d="M9 137 38 54Q46 33 76 33H300Q330 33 342 59L372 148Z" fill=${'url(#' + prefix + 'metal)'} />
      <text x="190" y="60" text-anchor="middle" font-size="19" transform="translate(0 13) scale(1 .72)" font-weight="700" fill="#ceced0">JetKVM</text>
    </g>`}
    ${mini && html`<path d="M364 135h6v36h-6m0 77h6v36h-6" stroke="#999" fill="#25272a" />`}
    <rect x="11" y=${mini ? 11 : 70} width="354" height=${mini ? 354 : 294} rx=${mini ? 32 : 64} fill=${'url(#' + prefix + 'rim)'} stroke="#111114" stroke-width="3" />
    <rect x="17" y=${mini ? 17 : 78} width="342" height=${mini ? 342 : 280} rx=${mini ? 27 : 58} fill="#040405" stroke="#080809" stroke-width="3" />
    <rect x=${mini ? 25 : 33} y=${mini ? 25 : 94} width=${mini ? 326 : 310} height=${mini ? 326 : 249} rx=${mini ? 18 : 45} fill=${'url(#' + prefix + 'shine)'} stroke="#424347" />
    <g aria-hidden="true" transform=${mini ? 'translate(56 78)' : 'translate(59 115)'} fill="#f6f6f7" font-family="system-ui,sans-serif">
      <rect width="32" height="32" rx="9" fill="#2c78ec" />
      <path d="M9 12a9 9 0 1 0 14 0M13 8h6" fill="none" stroke="white" stroke-linecap="round" stroke-width="3" />
      <circle cx="16" cy="16" r="3.2" />
      <text x="41" y="25" font-size="25" font-weight="700">JetKVM</text>
      <path d="M158 23h14a5 5 0 0 0 0-10 8 8 0 0 0-15 0 5 5 0 0 0 1 10" />
      <text class="viewer-total" key=${viewerBadge} x="263" y="24" font-size="20.5" text-anchor="end">${viewerBadge}</text>
      ${page === 0 && html`<g>
        <text y=${mini ? 85 : 78} font-size="36" font-weight="610" letter-spacing="-.8">${address}</text>
        <text y=${mini ? 117 : 102} font-size="21">${mac}</text>
      </g>`}
      ${page === 1 && html`<g>
        <text y=${mini ? 85 : 78} font-size="33" font-weight="610" letter-spacing="-.6">${video ? resLabel : 'No HDMI'}</text>
        <text y=${mini ? 117 : 102} font-size="20.5" fill=${cyan}>${video ? (d.fps || 30) + ' fps · ' + (d.bitrateMbps || 3.4) + ' Mb/s' : 'TC358743 unlocked'}</text>
      </g>`}
      ${page === 2 && html`<g>
        <text y=${mini ? 85 : 78} font-size="32" font-weight="610" letter-spacing="-.6">${d.ip}</text>
        <text y=${mini ? 117 : 102} font-size="20.5" fill="#c7cad1">${(d.tempC || 41) + ' °C · fw ' + (d.firmware || '0.4.8')}</text>
      </g>`}
      <path d=${mini ? 'M0 144h261' : 'M0 122h258'} stroke="#888a8e" stroke-width="1.4" />
      <g font-size="21" font-weight="500">
        <g transform=${mini ? 'translate(0 181)' : 'translate(0 156)'}>
          <path d="M3-2l14-14m-5 0h5v5M8-7V-16M10-9h8" stroke="white" stroke-width="2.5" fill="none" />
          <text x="27">USB</text>
          <text x=${mini ? 260 : 0} y=${mini ? 0 : 26} text-anchor=${mini ? 'end' : 'start'} fill=${green}>Connected</text>
        </g>
        <g transform=${mini ? 'translate(0 217)' : 'translate(144 156)'}>
          <path d="M0-13h19v6l-4 4H4L0-7ZM4-9h11" stroke="white" stroke-width="2.3" fill="none" />
          <text x="27">HDMI</text>
          <text x=${mini ? 260 : 0} y=${mini ? 0 : 26} text-anchor=${mini ? 'end' : 'start'} fill=${video ? green : amber}>${port}</text>
        </g>
      </g>
    </g>
  </svg>`
}
