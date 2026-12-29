// OIPの画面の最初に読み込む。デスクトップ版だけが持つ通信の口（window.oipPlcIo）を、中継につないで用意し、
// 小型設備のプロジェクトと接続先を、操作なしで開く。
;(() => {
  const PAGE_ID = crypto.randomUUID()
  const REVISION_KEY = 'vc/project-revision'
  const PROJECT_DIR = 'project'
  const POLL_MS = 100

  const params = new URLSearchParams(location.search)
  const reset = params.has('reset')
  if (!params.has('hook') || reset) {
    params.delete('reset')
    params.set('hook', '')
    history.replaceState(null, '', `${location.pathname}?${params}`)
  }

  const project = fetch('/vc/project').then((r) => (r.ok ? r.json() : Promise.reject(new Error(`/vc/project: ${r.status}`))))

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

  window.oipPlcIo = plcHost()
  openProject().catch((e) => alert(`小型設備を開けない: ${e.message}`))
})()
