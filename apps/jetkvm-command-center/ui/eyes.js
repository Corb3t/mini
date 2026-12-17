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
  const hasPerson = items.some(x => x.kind === 'person')
  const hasControl = items.some(x => x.isControl)
  const shownIcons = items.slice(0, 3)
  const extraCount = Math.max(0, items.length - shownIcons.length)
  const iconSize = detailed ? 22 : 18

  let labelText = ''
  if (detailed) {
    labelText = items.map(x => x.detailLabel).join(' · ')
  } else if (items.length === 1) {
    labelText = items[0].shortLabel
  } else if (hasPerson && hasAgent) {
    const personItem = items.find(x => x.kind === 'person')
    const firstAgent = items.find(x => x.kind !== 'person')
    const moreAgents = items.filter(x => x.kind !== 'person').length - 1
    labelText = personItem.count + ' + ' + firstAgent.shortLabel + (moreAgents > 0 ? ' +' + moreAgents : '')
  } else {
    labelText = items[0].shortLabel + ' +' + (items.length - 1)
  }

  const cls =
    'viewer-overlay' +
    (hasAgent ? ' mcp-banner' : '') +
    (detailed ? ' detailed' : ' compact') +
    (hasControl ? ' control-mode' : '')

  return html`<span class=${cls} data-viewers=${items.length}>
    <span class="eye-stack" aria-hidden="true">
      ${shownIcons.map(item => html`<${EyeBadge} key=${item.key} kind=${item.kind} size=${iconSize} />`)}
      ${extraCount > 0 && html`<span class="eye-overflow">+${extraCount}</span>`}
    </span>
    <span class="viewer-label">${labelText}</span>
  </span>`
}
