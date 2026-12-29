// OIPのブラウザ版を配り、画面と仮想リモートI/Oの間の通信を中継する。
//   OIP_TARGET  仮想リモートI/OのModbus（既定 192.168.250.1:502）
// 画面は、このPCのブラウザから http://127.0.0.1:<ポート>/ で開く。ほかの名前で来た要求は断る。
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import { readdir, readFile } from 'node:fs/promises'
import { createServer } from 'node:http'
import { createRequire } from 'node:module'
import { createConnection } from 'node:net'
import { join, relative } from 'node:path'
import { fileURLToPath } from 'node:url'

import { WebSocketServer } from 'ws'

const { pagesHost } = createRequire(import.meta.url)('../../parts/oip/scripts/lib/pagesHost.cjs')

const SCRIPTS = Object.fromEntries(
  ['page.js', 'pulse.js'].map((name) => [`/vc/${name}`, readFileSync(new URL(`./page/${name}`, import.meta.url))]),
)
const ENTRY = '/app/?hook' // hook: 画面のプログラムが、OIPの操作の口（window.__oip）を使うため
const ENTRIES = { '/': ENTRY, '/reset': `${ENTRY}&reset` } // reset: リポジトリのシーンを開き直す
const LOCAL_NAMES = ['127.0.0.1', 'localhost']
const CONNECT_TIMEOUT_MS = 3000
const CLOSE_REFUSED = 4000
const FORBIDDEN = 403

async function readProject(dir) {
  const names = (await readdir(dir, { recursive: true, withFileTypes: true }))
    .filter((e) => e.isFile())
    .map((e) => relative(dir, join(e.parentPath, e.name)))
    .sort()
  const files = {}
  for (const name of names) files[name] = (await readFile(join(dir, name))).toString('base64')
  return { files, revision: createHash('sha256').update(JSON.stringify(files)).digest('hex') }
}

const isLocal = (host) => LOCAL_NAMES.includes((host ?? '').replace(/:\d+$/, ''))

/** 画面のWebSocket 1本を、仮想リモートI/OへのTCP 1本につなぐ。どちらかが閉じたら、もう片方も閉じる。 */
function relay(ws, target) {
  const tcp = createConnection(target)
  tcp.setNoDelay(true)
  let reason = `${target.host}:${target.port} が通信を閉じた`
  tcp.setTimeout(CONNECT_TIMEOUT_MS, () => tcp.destroy(new Error('時間内に答えがない')))
  tcp.once('connect', () => {
    tcp.setTimeout(0)
    ws.send('open')
  })
  tcp.on('data', (bytes) => ws.send(bytes))
  tcp.on('error', (e) => (reason = `${target.host}:${target.port} につながらない（${e.code ?? e.message}）`))
  tcp.on('close', () => ws.close(CLOSE_REFUSED, reason))
  ws.on('message', (bytes) => tcp.write(bytes))
  ws.on('error', () => tcp.destroy())
  ws.on('close', () => tcp.destroy())
}

/** 画面は1つだけ受ける。2つの画面がセンサー値を書くと、PLCに混ざって届くため。 */
function plcRelay(target) {
  const wss = new WebSocketServer({ noServer: true })
  let current = null
  wss.on('connection', (ws, request) => {
    const page = new URL(request.url, 'http://localhost').searchParams.get('page')
    if (current && current.page !== page) return ws.close(CLOSE_REFUSED, '別の画面が使っている')
    current?.ws.terminate()
    const mine = { page, ws }
    current = mine
    ws.on('close', () => {
      if (current === mine) current = null
    })
    relay(ws, target)
  })
  return wss
}

export async function startServer({ dist, project, target, port, bind = '127.0.0.1' }) {
  const oip = pagesHost(dist)
  const relays = plcRelay(target)

  async function answer(path) {
    const reply = (type, body) => ({ status: 200, headers: { 'Content-Type': type, 'Cache-Control': 'no-store' }, body })
    if (ENTRIES[path]) return { status: 302, headers: { Location: ENTRIES[path] }, body: '' }
    if (SCRIPTS[path]) {
      const { status, headers, body } = reply('text/javascript', SCRIPTS[path])
      return { status, headers: { ...headers, 'Cross-Origin-Embedder-Policy': 'require-corp' }, body } // OIPの画面が、ワーカーに求める
    }
    if (path === '/vc/project') return reply('application/json', JSON.stringify({ target, ...(await readProject(project)) }))
    // OIPのサービスワーカーは画面をブラウザに残すので、版を替えても古い画面が出る。
    if (path === '/sw.js') return { status: 404, headers: {}, body: '' }
    const { status, headers, file, location } = oip.respond(path)
    if (location || !file) return { status, headers, body: '' }
    const body = await readFile(file)
    if (!path.startsWith('/app')) return { status, headers, body }
    return { status, headers, body: body.toString('utf8').replace('<head>', '<head><script src="/vc/page.js"></script>') }
  }

  const server = createServer(async (request, response) => {
    try {
      if (!isLocal(request.headers.host)) return response.writeHead(FORBIDDEN).end()
      const { status, headers, body } = await answer(decodeURIComponent(new URL(request.url, 'http://localhost').pathname))
      response.writeHead(status, headers).end(body)
    } catch (e) {
      response.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' }).end(e.message)
    }
  })
  server.on('upgrade', (request, socket, head) => {
    const { host, origin } = request.headers
    const allowed = isLocal(host) && origin === `http://${host}` && request.url.startsWith('/vc/plc?')
    if (!allowed) return socket.end('HTTP/1.1 403 Forbidden\r\nConnection: close\r\n\r\n')
    relays.handleUpgrade(request, socket, head, (ws) => relays.emit('connection', ws, request))
  })
  await new Promise((resolve, reject) => server.once('error', reject).listen(port, bind, resolve))
  return {
    port: server.address().port,
    close: () =>
      new Promise((resolve) => {
        relays.clients.forEach((ws) => ws.terminate())
        server.close(resolve)
        server.closeAllConnections()
      }),
  }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [host, port] = (process.env.OIP_TARGET ?? '192.168.250.1:502').split(':')
  const web = await startServer({ dist: '/dist', project: '/project', target: { host, port: Number(port) }, port: 8081, bind: '0.0.0.0' })
  console.log(`oip-web: http://127.0.0.1:${web.port}/ 、modbus ${host}:${port}`)
  process.once('SIGTERM', async () => {
    await web.close()
    process.exit(0)
  })
}
