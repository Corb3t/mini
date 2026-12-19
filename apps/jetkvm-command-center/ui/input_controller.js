import { signal } from '@preact/signals'
import { dispatchDeviceInput } from './bridge.js'
import { directInputBlockReason } from './data/model.js'

export const capturedDeviceId = signal(null)
export const stageHasFocus = signal(false)
export const queueDepth = signal(0)
export const inputError = signal(null)
export const lastGestureSummary = signal('')

const queues = new Map()
const epochs = new Map()
const draining = new Set()
let clickTimer = null
let pendingTap = null
let activeDrag = null
let deviceResolver = () => null
let guardOptsResolver = () => ({ livePlaying: true, privacyBlur: false })

export function configureInputController({ getDevice, getGuardOpts }) {
  if (typeof getDevice === 'function') deviceResolver = getDevice
  if (typeof getGuardOpts === 'function') guardOptsResolver = getGuardOpts
}

function nextEpoch(deviceId) {
  const cur = (epochs.get(deviceId) || 0) + 1
  epochs.set(deviceId, cur)
  return cur
}

function updateQueueDepth() {
  const id = capturedDeviceId.peek()
  if (!id) {
    queueDepth.value = 0
    return
  }
  queueDepth.value = (queues.get(id)?.length || 0) + (draining.has(id) ? 1 : 0)
}

export function isActivelyCapturing(deviceId) {
  return !!deviceId && capturedDeviceId.value === deviceId && stageHasFocus.value === true
}

export function clearInputError(deviceId = null) {
  const cur = inputError.peek()
  if (!cur) return
  if (!deviceId || cur.deviceId === deviceId) {
    inputError.value = null
  }
}

function resetTap() {
  clearTimeout(clickTimer)
  clickTimer = null
  pendingTap = null
}

function flushTap() {
  if (!pendingTap) return true
  const { deviceId, x, y } = pendingTap
  resetTap()
  if (!isActivelyCapturing(deviceId)) return false
  lastGestureSummary.value = 'Click (' + x + ', ' + y + ')'
  return enqueueInput(deviceId, { kind: 'click', x, y })
}

export function cancelPendingPointerGesture() {
  resetTap()
  activeDrag = null
}

export function isLocalReleaseChord(e) {
  if (!e) return false
  if (e.ctrlKey && e.altKey && !e.metaKey && e.key === 'Escape') return true
  if (e.ctrlKey && !e.altKey && !e.metaKey && !e.shiftKey && e.key === ']') return true
  return false
}

export function armCapture(device, stageEl, guardOpts) {
  if (!device || !stageEl) return false
  const blocked = directInputBlockReason(device, guardOpts || guardOptsResolver())
  if (blocked) {
    releaseCapture('video-blocked')
    return false
  }
  const prev = capturedDeviceId.peek()
  if (prev && prev !== device.id) {
    releaseCapture('target-changed')
  }
  clearInputError(device.id)
  capturedDeviceId.value = device.id
  stageEl.focus({ preventScroll: true })
  stageHasFocus.value = document.activeElement === stageEl
  updateQueueDepth()
  return stageHasFocus.peek()
}

export function syncStageFocus(deviceId, focused) {
  if (!focused) {
    if (capturedDeviceId.peek() === deviceId) {
      releaseCapture('blur')
    } else {
      stageHasFocus.value = false
    }
    return
  }
  if (capturedDeviceId.peek() === deviceId) {
    stageHasFocus.value = true
  }
}

export function releaseCapture(reason = 'manual') {
  const curId = capturedDeviceId.peek()
  cancelPendingPointerGesture()
  if (curId) {
    nextEpoch(curId)
    const q = queues.get(curId)
    if (q) q.length = 0
  }
  capturedDeviceId.value = null
  stageHasFocus.value = false
  queueDepth.value = 0
  if (reason === 'device-disappeared' || reason === 'target-changed') {
    lastGestureSummary.value = ''
  }
}

export function cancelDeviceQueue(deviceId) {
  if (!deviceId) return
  if (capturedDeviceId.peek() === deviceId) {
    releaseCapture('cancelled')
    return
  }
  nextEpoch(deviceId)
  const q = queues.get(deviceId)
  if (q) q.length = 0
  updateQueueDepth()
}

export function mapBrowserKeyToWire(e) {
  if (isLocalReleaseChord(e)) return null
  const mods = []
  if (e.ctrlKey) mods.push('ctrl')
  if (e.altKey) mods.push('alt')
  if (e.shiftKey && (e.key.length > 1 || e.key === ' ' || e.ctrlKey || e.altKey || e.metaKey)) mods.push('shift')
  if (e.metaKey) mods.push('cmd')
  const special = {
    Enter: 'enter',
    Escape: 'esc',
    Tab: 'tab',
    Backspace: 'backspace',
    Delete: 'del',
    ' ': 'space',
    ArrowUp: 'up',
    ArrowDown: 'down',
    ArrowLeft: 'left',
    ArrowRight: 'right',
    Insert: 'insert',
    PrintScreen: 'printscreen',
    Home: 'home',
    End: 'end',
    PageUp: 'pageup',
    PageDown: 'pagedown'
  }
  if (['Control', 'Shift', 'Alt', 'Meta'].includes(e.key)) return null
  if (special[e.key]) return { kind: 'key', keys: [...mods, special[e.key]].join('+'), label: e.key }
  if (/^F([1-9]|1[0-9]|2[0-4])$/.test(e.key)) return { kind: 'key', keys: [...mods, e.key.toLowerCase()].join('+'), label: e.key }
  if (e.key.length === 1) {
    if (mods.length) {
      const physical = /^(Digit[0-9]|Key[A-Z]|Minus|Equal|BracketLeft|BracketRight|Backslash|Semicolon|Quote|Comma|Period|Slash|Backquote)$/.test(e.code)
      const key = physical && !/^[a-z0-9]$/i.test(e.key) ? e.code : e.key.toLowerCase()
      return { kind: 'key', keys: [...mods, key].join('+'), label: [...mods, 'key'].join('+') }
    }
    return { kind: 'text', text: e.key }
  }
  return null
}

export function enqueueInput(deviceId, item, { allowUncaptured = false } = {}) {
  if (!deviceId || !item) return false
  if (!allowUncaptured && !isActivelyCapturing(deviceId)) return false
  const dev = deviceResolver(deviceId)
  if (!dev) {
    releaseCapture('device-disappeared')
    return false
  }
  if (!allowUncaptured && directInputBlockReason(dev, guardOptsResolver())) {
    releaseCapture('video-blocked')
    return false
  }
  if (pendingTap?.deviceId === deviceId && !flushTap()) return false
  let q = queues.get(deviceId)
  if (!q) {
    q = []
    queues.set(deviceId, q)
  }
  if (q.length >= 128) {
    cancelDeviceQueue(deviceId)
    inputError.value = { deviceId, message: 'Input queue full. Unsent actions cancelled. Check the host before resuming.' }
    return false
  }
  const epoch = epochs.get(deviceId) || 0
  q.push({ ...item, epoch, allowUncaptured })
  updateQueueDepth()
  if (!draining.has(deviceId)) {
    drainQueue(deviceId)
  }
  return true
}

async function drainQueue(deviceId) {
  if (draining.has(deviceId)) return
  draining.add(deviceId)
  updateQueueDepth()
  try {
    const q = queues.get(deviceId)
    while (q && q.length > 0) {
      const next = q.shift()
      updateQueueDepth()
      const curEpoch = epochs.get(deviceId) || 0
      if (next.epoch !== curEpoch) continue
      const dev = deviceResolver(deviceId)
      if (!dev) {
        q.length = 0
        releaseCapture('device-disappeared')
        break
      }
      if (!next.allowUncaptured) {
        if (!isActivelyCapturing(deviceId) || directInputBlockReason(dev, guardOptsResolver())) {
          q.length = 0
          releaseCapture('video-blocked')
          break
        }
      }

      let op = ''
      let payload = {}
      let timeoutMs = 15000
      if (next.kind === 'text') {
        op = 'typeHid'
        payload = { text: next.text }
        timeoutMs = Math.max(20000, Math.min(118000, next.text.length * 65 + 8000))
      } else if (next.kind === 'key') {
        op = 'shortcut'
        payload = { label: next.label || next.keys, keys: next.keys }
      } else if (next.kind === 'click') {
        op = 'click'
        payload = { x: next.x, y: next.y, right: !!next.right, double: !!next.double }
      } else if (next.kind === 'drag') {
        op = 'drag'
        payload = {
          from_x: next.from_x,
          from_y: next.from_y,
          to_x: next.to_x,
          to_y: next.to_y,
          x1: next.from_x,
          y1: next.from_y,
          x2: next.to_x,
          y2: next.to_y
        }
      } else if (next.kind === 'scroll') {
        op = 'scroll'
        payload = { x: next.x, y: next.y, direction: next.direction, amount: next.amount }
      } else if (next.kind === 'releaseKeys') {
        op = 'releaseKeys'
        payload = {}
      } else {
        continue
      }

      const res = await dispatchDeviceInput(deviceId, op, payload, { isLive: !!dev.isLive, timeoutMs })
      if ((epochs.get(deviceId) || 0) !== next.epoch) continue
      if (!res.ok) {
        const dropped = q.length
        cancelDeviceQueue(deviceId)
        const reason = res.message || 'Delivery failed'
        inputError.value = {
          deviceId,
          message: dropped > 0
            ? 'Input stopped: ' + reason + ' · ' + dropped + ' unsent ' + (dropped === 1 ? 'action' : 'actions') + ' cancelled'
            : 'Input failed: ' + reason
        }
        break
      }
      if (typeof next.onDelivered === 'function') {
        next.onDelivered()
      }
    }
  } finally {
    draining.delete(deviceId)
    updateQueueDepth()
  }
}

export function computeRenderedImageBox(img) {
  if (!img) return null
  const rect = img.getBoundingClientRect()
  if (!rect.width || !rect.height) return null
  const natW = img.naturalWidth || Number(img.getAttribute('width')) || 1280
  const natH = img.naturalHeight || Number(img.getAttribute('height')) || 720
  if (!natW || !natH) return null
  const fit = getComputedStyle(img).objectFit
  if (fit === 'fill' || fit === 'none') {
    return { left: rect.left, top: rect.top, width: rect.width, height: rect.height, naturalWidth: natW, naturalHeight: natH }
  }
  const imgRatio = natW / natH
  const boxRatio = rect.width / rect.height
  if (fit === 'cover') {
    if (imgRatio > boxRatio) {
      const drawW = rect.height * imgRatio
      return { left: rect.left - (drawW - rect.width) / 2, top: rect.top, width: drawW, height: rect.height, naturalWidth: natW, naturalHeight: natH }
    }
    const drawH = rect.width / imgRatio
    return { left: rect.left, top: rect.top - (drawH - rect.height) / 2, width: rect.width, height: drawH, naturalWidth: natW, naturalHeight: natH }
  }
  if (imgRatio > boxRatio) {
    const drawH = rect.width / imgRatio
    return {
      left: rect.left,
      top: rect.top + (rect.height - drawH) / 2,
      width: rect.width,
      height: drawH,
      naturalWidth: natW,
      naturalHeight: natH
    }
  }
  const drawW = rect.height * imgRatio
  return {
    left: rect.left + (rect.width - drawW) / 2,
    top: rect.top,
    width: drawW,
    height: rect.height,
    naturalWidth: natW,
    naturalHeight: natH
  }
}

export function mapPointToHost(img, clientX, clientY, { clampToEdge = false } = {}) {
  const box = computeRenderedImageBox(img)
  if (!box || box.width <= 0 || box.height <= 0) return null
  const rawX = (clientX - box.left) / box.width
  const rawY = (clientY - box.top) / box.height
  if (!clampToEdge && (rawX < 0 || rawX > 1 || rawY < 0 || rawY > 1)) return null
  const nx = Math.max(0, Math.min(1, rawX))
  const ny = Math.max(0, Math.min(1, rawY))
  const w = box.naturalWidth
  const h = box.naturalHeight
  return {
    x: Math.max(0, Math.min(w - 1, Math.floor(nx * w))),
    y: Math.max(0, Math.min(h - 1, Math.floor(ny * h)))
  }
}

export function beginPointerDown(deviceId, img, e) {
  if (!isActivelyCapturing(deviceId) || e.button !== 0) return false
  const pt = mapPointToHost(img, e.clientX, e.clientY, { clampToEdge: false })
  if (!pt) return false
  activeDrag = {
    deviceId,
    pointerId: e.pointerId,
    startX: pt.x,
    startY: pt.y,
    clientX: e.clientX,
    clientY: e.clientY,
    dragging: false
  }
  try {
    e.currentTarget.setPointerCapture?.(e.pointerId)
  } catch {}
  return true
}

export function updatePointerMove(deviceId, e) {
  if (!activeDrag || activeDrag.deviceId !== deviceId || activeDrag.pointerId !== e.pointerId) return
  if (!activeDrag.dragging && Math.hypot(e.clientX - activeDrag.clientX, e.clientY - activeDrag.clientY) >= 6) {
    activeDrag.dragging = true
    flushTap()
  }
}

export function finishPointerUp(deviceId, img, e, { doubleClickWindowMs = 200 } = {}) {
  if (!activeDrag || activeDrag.deviceId !== deviceId || activeDrag.pointerId !== e.pointerId) return false
  const gesture = activeDrag
  activeDrag = null
  try {
    if (e.currentTarget.hasPointerCapture?.(e.pointerId)) {
      e.currentTarget.releasePointerCapture(e.pointerId)
    }
  } catch {}
  if (!isActivelyCapturing(deviceId)) return false
  if (gesture.dragging) {
    const endPt = mapPointToHost(img, e.clientX, e.clientY, { clampToEdge: true })
    if (!endPt) return false
    lastGestureSummary.value = 'Drag'
    return enqueueInput(deviceId, {
      kind: 'drag',
      from_x: gesture.startX,
      from_y: gesture.startY,
      to_x: endPt.x,
      to_y: endPt.y
    })
  }
  const pt = mapPointToHost(img, e.clientX, e.clientY, { clampToEdge: false })
  if (!pt) return false
  const now = performance.now()
  if (
    pendingTap &&
    pendingTap.deviceId === deviceId &&
    now - pendingTap.at <= doubleClickWindowMs &&
    Math.hypot(e.clientX - pendingTap.clientX, e.clientY - pendingTap.clientY) <= 12
  ) {
    resetTap()
    lastGestureSummary.value = 'Double-click (' + pt.x + ', ' + pt.y + ')'
    return enqueueInput(deviceId, { kind: 'click', x: pt.x, y: pt.y, right: false, double: true })
  }
  if (!flushTap()) return false
  pendingTap = { deviceId, ...pt, at: now, clientX: e.clientX, clientY: e.clientY }
  clickTimer = setTimeout(flushTap, doubleClickWindowMs)
  return true
}

export function triggerRightClick(deviceId, img, e) {
  if (!isActivelyCapturing(deviceId)) return false
  const pt = mapPointToHost(img, e.clientX, e.clientY, { clampToEdge: false })
  if (!pt) return false
  e.preventDefault()
  e.stopPropagation()
  lastGestureSummary.value = 'Right-click (' + pt.x + ', ' + pt.y + ')'
  return enqueueInput(deviceId, { kind: 'click', x: pt.x, y: pt.y, right: true, double: false })
}

export function triggerWheelScroll(deviceId, img, e, { invertScroll = false } = {}) {
  if (!isActivelyCapturing(deviceId)) return false
  const pt = mapPointToHost(img, e.clientX, e.clientY, { clampToEdge: false })
  if (!pt) return false
  e.preventDefault()
  const mult = invertScroll ? -1 : 1
  const ady = Math.abs(e.deltaY || 0)
  const adx = Math.abs(e.deltaX || 0)
  if (!ady && !adx) return false
  let direction = 'down'
  let mag = ady
  if (ady >= adx) {
    direction = (e.deltaY * mult) > 0 ? 'down' : 'up'
    mag = ady
  } else {
    direction = (e.deltaX * mult) > 0 ? 'right' : 'left'
    mag = adx
  }
  const amount = Math.max(1, Math.min(30, mag >= 100 ? 3 : mag >= 40 ? 2 : 1))
  lastGestureSummary.value = 'Scroll ' + direction
  return enqueueInput(deviceId, { kind: 'scroll', x: pt.x, y: pt.y, direction, amount })
}
