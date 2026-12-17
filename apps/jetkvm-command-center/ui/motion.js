// One transition coordinator for the local page and the SwiftUI web view.
// Keep state and input synchronous. Only the projected selection or image moves.
const time = { short: 160, select: 246, navigate: 310, expand: 342, return: 225, capture: 660 }
const settle = 'cubic-bezier(.2,.82,.18,1)'
const spring = 'cubic-bezier(.23,.91,.25,1.048)'
const reduced = matchMedia('(prefers-reduced-motion: reduce)')
const active = new Map()
const $ = s => document.querySelector(s)
const frame = el => el?.getBoundingClientRect()
const shot = id => $('.popover [data-shot="' + CSS.escape(id || '') + '"]')
const ring = () => $('.popover .bezel,.popover .row-highlight')
const shown = el => {
  const rect = frame(el)
  const clip = frame(el?.closest('.scroll,.body'))
  return rect?.width && (!clip || (rect.top >= clip.top - 1 && rect.bottom <= clip.bottom + 1))
}

function stop(el) {
  const a = active.get(el)
  if (a) {
    active.delete(el)
    a.cancel()
    a.release?.()
  }
}

function play(el, frames, duration, easing = settle, release) {
  if (!el || document.hidden || reduced.matches || !el.animate) {
    release?.()
    return
  }
  stop(el)
  const a = el.animate(frames, { duration, easing })
  a.release = release
  active.set(el, a)
  a.onfinish = () => {
    if (active.get(el) === a) {
      active.delete(el)
      release?.()
    }
  }
  return a
}

export function endAll() {
  for (const el of Array.from(active.keys())) stop(el)
}

reduced.addEventListener('change', endAll)
window.addEventListener('pagehide', endAll)

function visibility() {
  document.documentElement.toggleAttribute('data-inactive', document.hidden)
  if (document.hidden) endAll()
}

document.addEventListener('visibilitychange', visibility)
visibility()

function offset(old, now) {
  return 'translate(' + (old.left - now.left) + 'px,' + (old.top - now.top) + 'px) scale(' + old.width / now.width + ',' + old.height / now.height + ')'
}

function match(el, old, duration, easing = settle, release) {
  const now = frame(el)
  if (!old?.width || !now?.width) {
    release?.()
    return
  }
  play(el, [{ transformOrigin: '0 0', transform: offset(old, now) }, { transformOrigin: '0 0', transform: 'none' }], duration, easing, release)
}

function reveal(el, x = 0, y = 0, duration = time.short) {
  play(el, [{ opacity: 0, transform: 'translate(' + x + 'px,' + y + 'px)' }, { opacity: 1, transform: 'none' }], duration)
}

let pending
let moving

export function beforeRoute(prev, next) {
  pending = null
  if (next.data !== prev.data) {
    endAll()
    return
  }
  if (document.hidden || reduced.matches || !$('.popover') || $('dialog')) return
  const layout = prev.node !== next.node || (prev.v !== next.v && next.node === 'devices')
  if (!layout && prev.id === next.id) return
  const id = prev.id || $('[data-unit][aria-pressed=true]')?.dataset.unit || $('.popover .screen')?.dataset.shot
  const image = shot(id)
  const start = moving || image
  const oldImage = shown(start) ? frame(start) : null
  stop(moving)
  pending = {
    layout,
    id,
    previous: prev.node,
    ring: frame(ring()),
    height: frame($('.popover')).height,
    oldImage,
    clone: image?.cloneNode(true)
  }
  stop($('.popover'))
  stop($('.body'))
}

function transfer(from, clip, image) {
  // The temporary inert copy can cross scroll containers without clipping.
  if (!from || !shown(image) || !clip) return
  const r = frame(image)
  moving = clip
  clip.inert = true
  clip.setAttribute('aria-hidden', 'true')
  clip.removeAttribute('data-shot')
  Object.assign(clip.style, {
    position: 'fixed',
    zIndex: 10,
    left: r.left + 'px',
    top: r.top + 'px',
    width: r.width + 'px',
    height: r.height + 'px',
    pointerEvents: 'none',
    overflow: 'hidden'
  })
  clip.querySelector('.stamp')?.remove()
  document.body.appendChild(clip)
  image.style.opacity = '0'
  match(clip, from, time.navigate, settle, () => {
    image.style.removeProperty('opacity')
    clip.remove()
    if (moving === clip) moving = null
  })
}

export function afterRoute(id, node) {
  const p = pending
  pending = null
  if (!p || reduced.matches || !$('.popover') || $('dialog')) return
  const image = shot(id)
  if (p.layout) {
    const box = $('.popover')
    const height = frame(box).height
    if (Math.abs(p.height - height) > 1) {
      play(box, [{ height: p.height + 'px' }, { height: height + 'px' }], time.navigate)
    }
    if (p.id === id && node !== 'agents' && p.previous !== 'agents') transfer(p.oldImage, p.clone, image)
    reveal($('.body'), node === 'devices' ? -10 : 14, 0, time.select)
    reveal($('.title h1'), 0, 3)
    return
  }
  if (p.id === id) return
  match(ring(), p.ring, time.select, spring)
  reveal($('.target') || $('.console .device-info'), 0, 4)
  if (!image || !image.closest('.large-pick') || !p.clone) return
  // Hold the previous frame as the next host's screen resolves.
  const old = p.clone
  old.inert = true
  old.setAttribute('aria-hidden', 'true')
  old.removeAttribute('data-shot')
  Object.assign(old.style, { position: 'absolute', inset: 0, pointerEvents: 'none' })
  image.parentNode.appendChild(old)
  play(old, [{ opacity: 1 }, { opacity: 0 }], time.short, settle, () => old.remove())
  play(image, [{ transform: 'scale(.982)' }, { transform: 'scale(1)' }], time.select)
}

export function refreshMotion(ids) {
  if (reduced.matches) return
  for (const node of document.querySelectorAll('dialog [data-shot],.popover [data-shot]')) {
    if (!ids.includes(node.dataset.shot) || !shown(node)) continue
    const sheen = document.createElement('span')
    sheen.className = 'capture'
    node.appendChild(sheen)
    play(sheen, [{ transform: 'translateX(-103%)' }, { transform: 'translateX(103%)' }], time.capture, 'cubic-bezier(.42,.05,.18,1)', () => sheen.remove())
  }
}

export function stampMotion(ids) {
  for (const el of document.querySelectorAll('.stamp')) {
    const current = el.closest('[data-shot]') || el.parentElement.querySelector('[data-shot]')
    if (ids.includes(current?.dataset.shot)) reveal(el, 0, -5, time.select)
  }
}

export function previewMotion(dialog, id, finish) {
  if (!dialog || reduced.matches) {
    finish?.()
    return
  }
  stop(moving)
  const thumb = shot(id)
  if (!shown(thumb)) {
    finish?.()
    return
  }
  stop(dialog)
  const origin = frame(thumb)
  const target = frame(dialog.querySelector('.zoom-box'))
  const bounds = frame(dialog)
  const transformOrigin = target.x - bounds.x + 'px ' + (target.y - bounds.y) + 'px'
  const frames = [
    { transformOrigin, transform: offset(origin, target), opacity: 0.18 },
    { opacity: 1, offset: 0.32 },
    { transformOrigin, transform: 'none', opacity: 1 }
  ]
  if (finish) {
    frames[1].offset = 0.68
    play(dialog, frames.reverse(), time.return, 'cubic-bezier(.35,0,.24,1)', finish)
  } else play(dialog, frames, time.expand)
}

export function zoomMotion(screen, old) {
  match(screen, old, time.navigate)
}

export function numberMotion(el) {
  reveal(el, 0, -4, time.select)
}

export function lcdPageMotion(id) {
  if (reduced.matches) return
  for (const svg of document.querySelectorAll('[data-shot="' + CSS.escape(id || '') + '"] .lcd')) {
    play(svg, [{ opacity: 0.72, transform: 'scale(.982)' }, { opacity: 1, transform: 'none' }], time.short, spring)
  }
}
