// 画面なしのOIPを、試験からHTTPで操作できるようにする。
//   OIP_MODE    points = 144点を1点ずつ読み書きする（シーンなし）、scene = 設備のシーンを動かす
//   OIP_TARGET  仮想リモートI/OのModbus（既定 192.168.250.1:502）
import { createServer } from 'node:http'

import { openLink } from './link.mjs'
import { loadOip } from './oip.mjs'
import { allPoints, inputPoints } from './points.mjs'

const HTTP_PORT = 8090
const [host, port] = (process.env.OIP_TARGET ?? '192.168.250.1:502').split(':')
const target = { host, port: Number(port) }

async function pointsMode() {
  const link = await openLink(await loadOip(), allPoints(), target)
  return {
    link,
    routes: {
      'GET /state': () => ({ mode: 'points', connected: link.connected(), commands: link.commands() }),
      'POST /inputs': (on) => {
        const names = inputPoints().map((p) => p.name)
        const unknown = Object.keys(on).filter((name) => !names.includes(name))
        if (unknown.length > 0) throw new Error(`入力の番地でない: ${unknown.join(', ')}`)
        link.write(Object.fromEntries(names.map((name) => [name, on[name] === true])))
        return {}
      },
    },
  }
}

const MODES = { points: pointsMode }

async function readJson(request) {
  const chunks = []
  for await (const chunk of request) chunks.push(chunk)
  return chunks.length > 0 ? JSON.parse(Buffer.concat(chunks).toString('utf8')) : {}
}

const mode = MODES[process.env.OIP_MODE]
if (!mode) throw new Error(`OIP_MODE は ${Object.keys(MODES).join(' か ')} にする`)
const { link, routes } = await mode()

const server = createServer(async (request, response) => {
  const url = new URL(request.url, 'http://localhost')
  const route = routes[`${request.method} ${url.pathname}`]
  const reply = (status, body) => {
    response.writeHead(status, { 'content-type': 'application/json' })
    response.end(JSON.stringify(body))
  }
  if (!route) return reply(404, { error: 'not found' })
  try {
    reply(200, route(await readJson(request), url.searchParams))
  } catch (e) {
    reply(400, { error: e.message })
  }
})
server.listen(HTTP_PORT, () => console.log(`oip-headless: http :${HTTP_PORT}, modbus ${host}:${port}`))

process.once('SIGTERM', async () => {
  await link.close()
  process.exit(0)
})
