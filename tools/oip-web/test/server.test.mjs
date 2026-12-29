import assert from 'node:assert/strict'
import { mkdir, mkdtemp, rm, writeFile } from 'node:fs/promises'
import { request } from 'node:http'
import { createServer } from 'node:net'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import { after, afterEach, before, beforeEach, test } from 'node:test'

import { WebSocket } from 'ws'

import { startServer } from '../server.mjs'

const WAIT_MS = 2000
const ISOLATION = { 'cross-origin-opener-policy': 'same-origin', 'cross-origin-embedder-policy': 'require-corp' }

let dir
let plc
let web

/** 届いたバイトをそのまま返すTCPサーバー。仮想リモートI/Oの代わり。 */
async function startEcho() {
  const sockets = new Set()
  let opened = 0
  const server = createServer((s) => {
    opened++
    sockets.add(s)
    s.on('error', () => {})
    s.on('close', () => sockets.delete(s))
    s.on('data', (d) => s.write(d))
  })
  await new Promise((r) => server.listen(0, '127.0.0.1', r))
  return { port: server.address().port, sockets, opened: () => opened, close: () => { sockets.forEach((s) => s.destroy()); server.close() } }
}

const until = async (done, what) => {
  const limit = Date.now() + WAIT_MS
  while (!done()) {
    assert.ok(Date.now() < limit, `起きなかった: ${what}`)
    await new Promise((r) => setTimeout(r, 5))
  }
}

const get = (path, headers = {}) =>
  new Promise((resolve, reject) => {
    request({ host: '127.0.0.1', port: web.port, path, headers }, async (res) => {
      const chunks = []
      for await (const c of res) chunks.push(c)
      resolve({ status: res.statusCode, headers: res.headers, body: Buffer.concat(chunks).toString('utf8') })
    }).on('error', reject).end()
  })

/** 中継につなぐ。opened: 相手につながった、closed: 閉じた理由 */
function dial(page = 'a', headers = { origin: `http://127.0.0.1:${web.port}` }) {
  const ws = new WebSocket(`ws://127.0.0.1:${web.port}/vc/plc?page=${page}`, { headers })
  const link = { ws, opened: false, closed: null, bytes: [] }
  ws.on('message', (data, binary) => (binary ? link.bytes.push(...data) : (link.opened = data.toString() === 'open')))
  ws.on('close', (_code, reason) => (link.closed = reason.toString()))
  ws.on('error', (e) => (link.closed ??= e.message))
  return link
}

before(async () => {
  dir = await mkdtemp(join(tmpdir(), 'oip-web-'))
  await mkdir(join(dir, 'dist/app'), { recursive: true })
  await mkdir(join(dir, 'project/parts/p'), { recursive: true })
  await writeFile(join(dir, 'dist/app/index.html'), '<!doctype html><html><head><title>x</title></head><body></body></html>')
  await writeFile(join(dir, 'dist/_headers'), '/app/*\n  Cross-Origin-Opener-Policy: same-origin\n  Cross-Origin-Embedder-Policy: require-corp\n')
  await writeFile(join(dir, 'dist/_redirects'), '/app/*  /app/  200\n')
  await writeFile(join(dir, 'dist/sw.js'), 'worker')
  await writeFile(join(dir, 'project/project.json'), '{}')
  await writeFile(join(dir, 'project/parts/p/a.bin'), Buffer.from([0, 255]))
})
after(() => rm(dir, { recursive: true }))
beforeEach(async () => {
  plc = await startEcho()
  web = await startServer({ dist: join(dir, 'dist'), project: join(dir, 'project'), target: { host: '127.0.0.1', port: plc.port }, port: 0 })
})
afterEach(async () => {
  await web.close()
  plc.close()
})

test('入口はOIPの画面に送り、画面の最初に中継のプログラムを入れる', async () => {
  const entry = await get('/')
  assert.equal(entry.status, 302)
  assert.equal(entry.headers.location, '/app/?hook')
  assert.equal((await get('/reset')).headers.location, '/app/?hook&reset')
  const page = await get('/app/?hook')
  assert.equal(page.status, 200)
  assert.match(page.body, /<head><script src="\/vc\/page\.js"><\/script>/)
  for (const [k, v] of Object.entries(ISOLATION)) assert.equal(page.headers[k], v)
  const script = await get('/vc/page.js')
  assert.equal(script.status, 200)
  assert.match(script.headers['content-type'], /javascript/)
})

test('古い画面を残すサービスワーカーは配らない', async () => {
  assert.equal((await get('/sw.js')).status, 404)
})

test('プロジェクトのファイルを、接続先と、中身で変わる版と一緒に返す', async () => {
  const first = JSON.parse((await get('/vc/project')).body)
  assert.deepEqual(first.target, { host: '127.0.0.1', port: plc.port })
  assert.equal(first.files['project.json'], Buffer.from('{}').toString('base64'))
  assert.equal(first.files['parts/p/a.bin'], Buffer.from([0, 255]).toString('base64'))
  assert.equal(JSON.parse((await get('/vc/project')).body).revision, first.revision)
  await writeFile(join(dir, 'project/project.json'), '{"a":1}')
  assert.notEqual(JSON.parse((await get('/vc/project')).body).revision, first.revision)
})

test('このPCの名前以外で来た要求は断る', async () => {
  assert.equal((await get('/vc/project', { host: 'evil.example:8081' })).status, 403)
  assert.equal((await get('/vc/project', { host: 'localhost:8081' })).status, 200)
})

test('バイトを両方向に中継する', async () => {
  const link = dial()
  await until(() => link.opened, '接続')
  link.ws.send(Buffer.from([1, 2, 255]))
  await until(() => link.bytes.length === 3, '返事')
  assert.deepEqual(link.bytes, [1, 2, 255])
})

test('画面が閉じたら、仮想リモートI/Oとの通信もすぐ閉じる', async () => {
  const link = dial()
  await until(() => link.opened, '接続')
  link.ws.terminate()
  await until(() => plc.sockets.size === 0, 'TCPの切断')
})

test('仮想リモートI/Oが閉じたら、画面にも伝える', async () => {
  const link = dial()
  await until(() => link.opened, '接続')
  plc.sockets.forEach((s) => s.destroy())
  await until(() => link.closed !== null, '画面への通知')
})

test('仮想リモートI/Oがいなければ、理由を伝えて閉じる', async () => {
  plc.close()
  const link = dial()
  await until(() => link.closed !== null, '失敗の通知')
  assert.equal(link.opened, false)
  assert.match(link.closed, /127\.0\.0\.1/)
})

test('別の画面が使っている間は断り、同じ画面のつなぎ直しは前の通信を閉じて受ける', async () => {
  const first = dial('a')
  await until(() => first.opened, '接続')
  const other = dial('b')
  await until(() => other.closed !== null, '2つ目の画面を断る')
  assert.match(other.closed, /別の/)
  assert.equal(first.closed, null)
  const again = dial('a')
  await until(() => again.opened && first.closed !== null, 'つなぎ直し')
  await until(() => plc.sockets.size === 1, '前の通信の切断')
})

test('よそのサイトからの接続は断る', async () => {
  for (const headers of [{ origin: 'http://evil.example' }, {}]) {
    const link = dial('a', headers)
    await until(() => link.closed !== null, '拒否')
    assert.equal(link.opened, false)
  }
  assert.equal(plc.opened(), 0)
})

test('隠れている間の合図のワーカーを、OIPの画面から起動できるヘッダーで配る', async () => {
  const worker = await get('/vc/pulse.js')
  assert.equal(worker.status, 200)
  assert.match(worker.headers['content-type'], /javascript/)
  assert.equal(worker.headers['cross-origin-embedder-policy'], 'require-corp')
})
