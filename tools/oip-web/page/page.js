// OIPの画面の最初に読み込む。デスクトップ版だけが持つ通信の口（window.oipPlcIo）を、中継につないで用意し、
// 小型設備のプロジェクトと接続先を、操作なしで開く。タブが隠れても、計算と通信を続けさせる。
;(() => {
  const PAGE_ID = crypto.randomUUID()
  const REVISION_KEY = 'vc/project-revision'
  const PROJECT_DIR = 'project'
  const POLL_MS = 100
  const PULSE_MS = 5

  const params = new URLSearchParams(location.search)
  const reset = params.has('reset')
  if (!params.has('hook') || reset) {
    params.delete('reset')
    params.set('hook', '')
    history.replaceState(null, '', `${location.pathname}?${params}`)
  }

  const project = fetch('/vc/project').then((r) => (r.ok ? r.json() : Promise.reject(new Error(`/vc/project: ${r.status}`))))

  /** 隠れた画面のタイマーは、Chromeが1秒に1回（5分たつと1分に1回）に遅らせる。センサー値の書き込みが
   * 途切れてPLCとの接続が切れるので、隠れている間は、遅らされないワーカーの合図で、時間の来たものを動かす。 */
  function keepTimers(isHidden) {
    const native = {
      setTimeout: window.setTimeout.bind(window),
      setInterval: window.setInterval.bind(window),
      clear: window.clearTimeout.bind(window),
    }
    const waiting = new Map() // 番号 → { due, every, call }
    let pulsing = false

    const fire = (id) => {
      const timer = waiting.get(id)
      if (!timer) return
      if (timer.every === null) {
        waiting.delete(id)
        native.clear(id)
      } else {
        timer.due = performance.now() + timer.every
      }
      timer.call()
    }
    const wrap = (start, repeats) => (callback, ms, ...args) => {
      if (typeof callback !== 'function') return start(callback, ms, ...args)
      const wait = Math.max(0, Number(ms) || 0)
      // 隠れている間の繰り返しは合図のほうで動かす。両方で動かすと、回数が増える。
      const id = start(() => (repeats && pulsing ? undefined : fire(id)), wait)
      waiting.set(id, { due: performance.now() + wait, every: repeats ? wait : null, call: () => callback(...args) })
      return id
    }
    window.setTimeout = wrap(native.setTimeout, false)
    window.setInterval = wrap(native.setInterval, true)
    window.clearTimeout = window.clearInterval = (id) => {
      waiting.delete(id)
      native.clear(id)
    }

    const pulse = new Worker('/vc/pulse.js')
    pulse.onmessage = () => {
      if (!pulsing) return
      const now = performance.now()
      const due = [...waiting].filter(([, timer]) => timer.due <= now).sort(([, a], [, b]) => a.due - b.due)
      for (const [id] of due) {
        try {
          fire(id)
        } catch (e) {
          reportError(e) // 1つの誤りで、ほかを止めない
        }
      }
    }
    const follow = () => {
      pulsing = isHidden()
      pulse.postMessage(pulsing ? PULSE_MS : 0)
    }
    document.addEventListener('visibilitychange', follow)
    follow()
  }

  /** OIPは、画面が隠れると計算を止める。いつも見えていると答えて、続けさせる。
   * Safariは隠れた画面のワーカーも止めるので、続けられない。見えていると答えると、OIPは計算が故障したと
   * 判断して打ち切るので、Chromeの仲間（userAgentData がある）でだけ使う。 */
  function keepRunning() {
    const state = Object.getOwnPropertyDescriptor(Document.prototype, 'visibilityState').get
    keepTimers(() => state.call(document) === 'hidden')
    Object.defineProperty(document, 'visibilityState', { get: () => 'visible' })
    Object.defineProperty(document, 'hidden', { get: () => false })
  }

  /** OIPの PlcIoHost（parts/oip/src/editor/links/externalPlcStatus.ts）のうち、PLCにつなぎに行く分。 */
  function plcHost() {
    const sockets = new Map()
    const onConnection = new Set()
    const onData = new Set()
    let lastId = 0
    const subscribe = (set) => (cb) => {
      set.add(cb)
      return () => set.delete(cb)
    }

    async function connect({ host, port, link = 0 }) {
      const { target } = await project
      if (host !== target.host || port !== target.port) {
        return { error: `このOIPは ${target.host}:${target.port} にだけつなげる`, id: 0 }
      }
      const id = ++lastId
      const remote = `${host}:${port}`
      const ws = new WebSocket(`ws://${location.host}/vc/plc?page=${PAGE_ID}`)
      ws.binaryType = 'arraybuffer'
      return new Promise((resolve) => {
        ws.onmessage = ({ data }) => {
          if (typeof data !== 'string') return onData.forEach((cb) => cb({ id, link, bytes: new Uint8Array(data) }))
          sockets.set(id, ws)
          resolve({ error: '', id })
        }
        ws.onclose = ({ reason }) => {
          resolve({ error: reason || '中継のプログラムにつながらない', id: 0 })
          if (sockets.delete(id)) onConnection.forEach((cb) => cb({ id, link, remote, open: false }))
        }
      })
    }

    const drop = (id) => {
      const ws = sockets.get(id)
      sockets.delete(id)
      ws?.close()
    }
    return {
      connect,
      drop,
      listen: async () => ({ error: 'ブラウザ版のOIPは、PLCからの接続を受けられない' }),
      close: async () => [...sockets.keys()].forEach(drop),
      write: (id, bytes) => sockets.get(id)?.send(bytes),
      onConnection: subscribe(onConnection),
      onData: subscribe(onData),
    }
  }

  const appReady = async () => {
    while (!window.__oip?.linkFolder) await new Promise((r) => setTimeout(r, POLL_MS))
    return window.__oip
  }

  /** ブラウザの中の作業用フォルダに、プロジェクトのファイルを書く。 */
  async function writeFolder(files) {
    const root = await navigator.storage.getDirectory()
    await root.removeEntry(PROJECT_DIR, { recursive: true }).catch(() => {}) // 最初は無い
    const top = await root.getDirectoryHandle(PROJECT_DIR, { create: true })
    for (const [path, base64] of Object.entries(files)) {
      const names = path.split('/')
      let dir = top
      for (const name of names.slice(0, -1)) dir = await dir.getDirectoryHandle(name, { create: true })
      const file = await (await dir.getFileHandle(names.at(-1), { create: true })).createWritable()
      await file.write(Uint8Array.from(atob(base64), (c) => c.charCodeAt(0)))
      await file.close()
    }
    return top
  }

  /** 中身が前と同じなら開き直さない。開くたびに、OIPの「プロジェクト」に同じものが増えるため。 */
  async function openProject() {
    const { target, files, revision } = await project
    const oip = await appReady()
    if (reset || localStorage.getItem(REVISION_KEY) !== revision) {
      const error = await oip.linkFolder(await writeFolder(files))
      if (error) throw new Error(error)
      oip.unlinkFolder()
      oip.store.setExternalPlc({ enabled: true, mode: 'poll' })
      localStorage.setItem(REVISION_KEY, revision)
    }
    oip.store.setExternalPlc({ plcHost: target.host, plcPort: target.port, inputBase: 0, outputBase: 0 })
    document.documentElement.dataset.vcReady = 'true' // 試験が待つ印
  }

  if (navigator.userAgentData) keepRunning()
  else alert('このブラウザでは、画面が隠れると設備が止まります。Chromeで開いてください。')
  window.oipPlcIo = plcHost()
  openProject().catch((e) => alert(`小型設備を開けない: ${e.message}`))
})()
