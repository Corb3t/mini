import { html } from 'htm/preact'
import { activeViewerEyes } from './data/model.js'

const eyeArt = {
  person: './assets/eye-person.webp',
  claude: './assets/eye-claude.webp',
  codex: './assets/eye-codex.webp',
  gemini: './assets/eye-gemini.webp',
  mcp: './assets/eye-mcp.webp'
}

export function EyeBadge({ kind = 'mcp', size = 18 }) {
  const src = eyeArt[kind] || eyeArt.mcp
  return html`<img class=${'eye-img eye-' + kind} src=${src} width=${size} height=${size} alt="" draggable="false" />`
}

export function ViewerOverlay({ d, detailed = false }) {
  const items = activeViewerEyes(d)
  if (!items.length) return null

  const hasAgent = items.some(x => x.kind !== 'person')
  const hasControl = items.some(x => x.isControl)
  const totalViewers = items.reduce((sum, x) => sum + (x.count || 1), 0)
  const shownIcons = items.slice(0, 3)
  const iconSize = detailed ? 20 : 16
  const summaryText = items.map(x => x.detailLabel).join(' · ')

  const cls =
    'viewer-overlay' +
    (hasAgent ? ' mcp-banner' : '') +
    (detailed ? ' detailed' : ' compact') +
    (hasControl ? ' control-mode' : '')

  return html`<span class=${cls} data-viewers=${totalViewers} data-icons=${shownIcons.length} title=${summaryText}>
    <svg class="viewer-wedge" viewBox="0 0 100 100" preserveAspectRatio="none" aria-hidden="true" focusable="false">
      <polygon class="wedge-fill" points="0,0 100,0 100,100" />
      <line class="wedge-edge" x1="0" y1="0" x2="100" y2="100" vector-effect="non-scaling-stroke" />
    </svg>
    <span class="viewer-corner-row">
      <span class="viewer-count">${totalViewers}</span>
      <span class="eye-stack" aria-hidden="true">
        ${shownIcons.map(item => html`<${EyeBadge} key=${item.key} kind=${item.kind} size=${iconSize} />`)}
      </span>
    </span>
    <span class="sr">${summaryText}</span>
  </span>`
}
